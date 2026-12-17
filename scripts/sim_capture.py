#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SUM-1 SIM Video Capture, Local BBS Proxy, and Renderer CLI (stdlib only).

Subcommands:
  capture  Connect to SUM-1 over Wi-Fi WebSocket, log packets to .s1rec,
           and run a local HTTP+WS BBS proxy so Chrome/OBS stays live.
  render   Replay a .s1rec file through native C s1_ui_render -> ffmpeg MP4.
  inspect  Summarize a .s1rec capture and optionally export an editable cue file.
  demo     Generate a synthetic 4-channel demo .s1rec and render it to MP4.
"""

from __future__ import annotations

import argparse
import asyncio
import base64
import hashlib
import json
import math
import mimetypes
import os
import queue
import signal
import struct
import subprocess
import sys
import termios
import time
import tty
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = ROOT / "build"
BBS_DIR = ROOT / "bbs"

REC_MAGIC = b"S1REC001"
REC_KIND_RX = 0x01
REC_KIND_TX = 0x02
REC_KIND_CUE = 0x10

PKT_MAGIC_0 = 0x53
PKT_MAGIC_1 = 0x31
PKT_VERSION = 0x01

PKT_METERS = 0x01
PKT_PARAM_SET = 0x02
PKT_BUS_SNAPSHOT = 0x03
PKT_SYNC_REQ = 0x04
PKT_SYS_DIAG = 0x05
PKT_PING = 0x07
PKT_PONG = 0x08
PKT_MIDI_SNAPSHOT = 0x09
PKT_MIDI_LABEL = 0x0A

PKT_NAMES = {
    PKT_METERS: "METERS",
    PKT_PARAM_SET: "PARAM_SET",
    PKT_BUS_SNAPSHOT: "BUS_SNAPSHOT",
    PKT_SYNC_REQ: "SYNC_REQ",
    PKT_SYS_DIAG: "SYS_DIAG",
    PKT_PING: "PING",
    PKT_PONG: "PONG",
    PKT_MIDI_SNAPSHOT: "MIDI_SNAPSHOT",
    PKT_MIDI_LABEL: "MIDI_LABEL",
}

BOARD_NAMES = {
    0: "FM-1",
    1: "SMK-37 Pro",
    2: "SMK-37 Elite",
    3: "MKE-P37",
}

SIM_C_SRCS = [
    "scripts/sim_video_render.c",
    "src/mix/s1_stream.c",
    "src/mix/s1_vocoder.c",
    "src/mix/s1_autotune.c",
    "src/mix/s1_choir.c",
    "src/mix/s1_mixer.c",
    "src/midi/s1_midi_ctrl.c",
    "src/store/s1_store.c",
    "src/core/s1_proto.c",
    "src/ui/s1_text.c",
    "src/ui/s1_splash.c",
    "src/ui/s1_ui.c",
]

WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def s1_crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def pack_pkt(pkt_type: int, body: bytes = b"") -> bytes:
    raw = bytes([PKT_MAGIC_0, PKT_MAGIC_1, PKT_VERSION, pkt_type]) + body
    return raw + struct.pack("<H", s1_crc16(raw))


def verify_pkt_crc(pkt: bytes) -> bool:
    if len(pkt) < 6:
        return False
    if pkt[0] != PKT_MAGIC_0 or pkt[1] != PKT_MAGIC_1 or pkt[2] != PKT_VERSION:
        return False
    expected = struct.unpack_from("<H", pkt, len(pkt) - 2)[0]
    return s1_crc16(pkt[:-2]) == expected


def fmt_ts_ms(ts_ms: int) -> str:
    if ts_ms < 0:
        ts_ms = 0
    sec_total, ms = divmod(ts_ms, 1000)
    mins, secs = divmod(sec_total, 60)
    hrs, mins = divmod(mins, 60)
    if hrs:
        return f"{hrs:02d}:{mins:02d}:{secs:02d}.{ms:03d}"
    return f"{mins:02d}:{secs:02d}.{ms:03d}"


def get_version_string() -> str:
    env_v = os.environ.get("SUM1_VERSION", "").strip().lstrip("vV")
    if env_v:
        return env_v
    try:
        out = subprocess.check_output(
            ["git", "-c", "safe.directory=*", "describe", "--tags", "--abbrev=0"],
            cwd=ROOT,
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
        if out:
            return out.lstrip("vV")
    except Exception:
        pass
    return "0.10.0"


# ---------------------------------------------------------------------------
# RFC 6455 WebSocket helpers (stdlib asyncio)
# ---------------------------------------------------------------------------

async def ws_read_frame(reader: asyncio.StreamReader, expect_masked: bool) -> Tuple[int, bytes]:
    """Read one (possibly fragmented) RFC 6455 WebSocket message."""
    fragments: List[bytes] = []
    first_opcode = None

    while True:
        hdr = await reader.readexactly(2)
        b0, b1 = hdr[0], hdr[1]
        fin = (b0 & 0x80) != 0
        opcode = b0 & 0x0F
        masked = (b1 & 0x80) != 0
        length = b1 & 0x7F

        if length == 126:
            length = struct.unpack("!H", await reader.readexactly(2))[0]
        elif length == 127:
            length = struct.unpack("!Q", await reader.readexactly(8))[0]

        if length > 16 * 1024 * 1024:
            raise ValueError(f"WebSocket frame too large: {length}")

        mask_key = await reader.readexactly(4) if masked else b""
        payload = await reader.readexactly(length) if length else b""

        if masked:
            payload = bytes(payload[i] ^ mask_key[i & 3] for i in range(len(payload)))
        elif expect_masked:
            raise ValueError("Client WebSocket frame missing mask")

        # Control frames (ping/pong/close) may be interleaved in fragmented streams
        if opcode >= 0x08:
            return opcode, payload

        if first_opcode is None:
            first_opcode = opcode
        fragments.append(payload)
        if fin:
            return first_opcode, b"".join(fragments)


async def ws_write_frame(
    writer: asyncio.StreamWriter,
    opcode: int,
    payload: bytes = b"",
    masked: bool = False,
) -> None:
    length = len(payload)
    b0 = 0x80 | (opcode & 0x0F)
    mask_bit = 0x80 if masked else 0x00

    if length < 126:
        header = bytes([b0, mask_bit | length])
    elif length <= 0xFFFF:
        header = struct.pack("!BBH", b0, mask_bit | 126, length)
    else:
        header = struct.pack("!BBQ", b0, mask_bit | 127, length)

    if masked:
        mask_key = os.urandom(4)
        masked_payload = bytes(payload[i] ^ mask_key[i & 3] for i in range(length))
        writer.write(header + mask_key + masked_payload)
    else:
        writer.write(header + payload)
    await writer.drain()


def ws_accept_key(sec_key: str) -> str:
    digest = hashlib.sha1((sec_key.strip() + WS_GUID).encode("ascii")).digest()
    return base64.b64encode(digest).decode("ascii")


# ---------------------------------------------------------------------------
# .s1rec Recording Writer & Reader
# ---------------------------------------------------------------------------

class S1Recorder:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.fp = open(self.path, "wb")
        self.fp.write(REC_MAGIC)
        self.fp.flush()
        self.t0 = time.monotonic()
        self.rx_count = 0
        self.tx_count = 0
        self.cue_count = 0
        self.last_ts_ms = 0

    def now_ms(self) -> int:
        ms = int((time.monotonic() - self.t0) * 1000.0)
        if ms < self.last_ts_ms:
            ms = self.last_ts_ms
        self.last_ts_ms = ms
        return ms

    def write_record(self, kind: int, payload: bytes, ts_ms: Optional[int] = None) -> int:
        if ts_ms is None:
            ts_ms = self.now_ms()
        if len(payload) > 0xFFFF:
            payload = payload[:0xFFFF]
        hdr = struct.pack("<IBH", ts_ms, kind, len(payload))
        self.fp.write(hdr)
        if payload:
            self.fp.write(payload)
        self.fp.flush()
        if kind == REC_KIND_RX:
            self.rx_count += 1
        elif kind == REC_KIND_TX:
            self.tx_count += 1
        elif kind == REC_KIND_CUE:
            self.cue_count += 1
        return ts_ms

    def close(self) -> None:
        if self.fp:
            self.fp.flush()
            self.fp.close()
            self.fp = None  # type: ignore[assignment]


def iter_s1rec(path: Path):
    with open(path, "rb") as fp:
        magic = fp.read(len(REC_MAGIC))
        if magic != REC_MAGIC:
            raise ValueError(f"{path} is not a valid S1REC001 file")
        while True:
            hdr = fp.read(7)
            if not hdr:
                break
            if len(hdr) < 7:
                break
            ts_ms, kind, length = struct.unpack("<IBH", hdr)
            payload = fp.read(length) if length else b""
            if len(payload) < length:
                break
            yield ts_ms, kind, payload


def detect_board_from_s1rec(path: Path) -> str:
    for _, kind, payload in iter_s1rec(path):
        if kind == REC_KIND_RX and len(payload) >= 24 and payload[3] == PKT_SYS_DIAG:
            if verify_pkt_crc(payload):
                board_id = (payload[23] >> 4) & 0x0F
                return "fm1" if board_id == 0 else "smk37"
    return "smk37"


# ---------------------------------------------------------------------------
# Capture + Local HTTP/WS BBS Proxy
# ---------------------------------------------------------------------------

class CaptureSession:
    def __init__(
        self,
        host: str,
        port: int,
        rec: S1Recorder,
        proxy_host: str,
        proxy_port: int,
        enable_proxy: bool,
    ) -> None:
        self.host = host
        self.port = port
        self.rec = rec
        self.proxy_host = proxy_host
        self.proxy_port = proxy_port
        self.enable_proxy = enable_proxy

        self.stop_event = asyncio.Event()
        self.upstream_writer: Optional[asyncio.StreamWriter] = None
        self.upstream_connected = False
        self.ws_clients: Set[asyncio.StreamWriter] = set()

        self.board_name = "Unknown"
        self.active_ch = 0
        self.bpm = 120
        self.marker_idx = 0
        self.status_dirty = True

    def log_line(self, msg: str) -> None:
        sys.stdout.write("\r\033[K" + msg + "\n")
        sys.stdout.flush()
        self.status_dirty = True

    async def send_upstream_binary(self, payload: bytes, log_tx: bool = False) -> bool:
        w = self.upstream_writer
        if w is None or w.is_closing():
            return False
        try:
            await ws_write_frame(w, 0x02, payload, masked=True)
            if log_tx:
                self.rec.write_record(REC_KIND_TX, payload)
            return True
        except Exception:
            return False

    async def broadcast_bbs(self, payload: bytes) -> None:
        if not self.ws_clients:
            return
        dead: List[asyncio.StreamWriter] = []
        for cw in list(self.ws_clients):
            if cw.is_closing():
                dead.append(cw)
                continue
            try:
                await ws_write_frame(cw, 0x02, payload, masked=False)
            except Exception:
                dead.append(cw)
        for cw in dead:
            self.ws_clients.discard(cw)

    def _inspect_rx_summary(self, pkt: bytes) -> None:
        if len(pkt) < 6 or not verify_pkt_crc(pkt):
            return
        ptype = pkt[3]
        if ptype == PKT_METERS and len(pkt) >= 32:
            amask = pkt[16] & 0x0F
            self.active_ch = bin(amask).count("1")
            self.bpm = struct.unpack_from("<H", pkt, 20)[0]
        elif ptype == PKT_SYS_DIAG and len(pkt) >= 64:
            bid = (pkt[23] >> 4) & 0x0F
            self.board_name = BOARD_NAMES.get(bid, f"Board#{bid}")

    async def upstream_loop(self) -> None:
        while not self.stop_event.is_set():
            reader = None
            writer = None
            try:
                reader, writer = await asyncio.wait_for(
                    asyncio.open_connection(self.host, self.port),
                    timeout=4.0,
                )
                sec_key = base64.b64encode(os.urandom(16)).decode("ascii")
                req = (
                    f"GET /ws HTTP/1.1\r\n"
                    f"Host: {self.host}:{self.port}\r\n"
                    f"Upgrade: websocket\r\n"
                    f"Connection: Upgrade\r\n"
                    f"Sec-WebSocket-Key: {sec_key}\r\n"
                    f"Sec-WebSocket-Version: 13\r\n\r\n"
                )
                writer.write(req.encode("ascii"))
                await writer.drain()

                raw_hdr = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), timeout=4.0)
                hdr_lines = raw_hdr.decode("latin1").split("\r\n")
                if not hdr_lines or "101" not in hdr_lines[0]:
                    raise RuntimeError(f"Unexpected WS handshake: {hdr_lines[0] if hdr_lines else ''}")

                expected_accept = ws_accept_key(sec_key)
                accept_ok = False
                for line in hdr_lines[1:]:
                    if ":" in line:
                        k, v = line.split(":", 1)
                        if k.strip().lower() == "sec-websocket-accept" and v.strip() == expected_accept:
                            accept_ok = True
                if not accept_ok:
                    raise RuntimeError("Invalid Sec-WebSocket-Accept from SUM-1")

                self.upstream_writer = writer
                self.upstream_connected = True
                self.log_line(f"Connected to ws://{self.host}:{self.port}/ws")

                # Ask hardware for a full snapshot bundle right on connect
                await self.send_upstream_binary(pack_pkt(PKT_SYNC_REQ), log_tx=False)

                while not self.stop_event.is_set():
                    try:
                        opcode, payload = await asyncio.wait_for(
                            ws_read_frame(reader, expect_masked=False),
                            timeout=1.0,
                        )
                    except asyncio.TimeoutError:
                        continue

                    if opcode == 0x09:
                        await ws_write_frame(writer, 0x0A, payload, masked=True)
                    elif opcode == 0x08:
                        break
                    elif opcode == 0x02:
                        self.rec.write_record(REC_KIND_RX, payload)
                        self._inspect_rx_summary(payload)
                        await self.broadcast_bbs(payload)

            except (asyncio.CancelledError, KeyboardInterrupt):
                break
            except Exception as exc:
                if not self.stop_event.is_set():
                    self.log_line(f"Upstream {self.host}:{self.port} ({exc}); retrying in 1.5s...")
            finally:
                self.upstream_connected = False
                self.upstream_writer = None
                if writer is not None:
                    try:
                        writer.close()
                        await writer.wait_closed()
                    except Exception:
                        pass

            if not self.stop_event.is_set():
                try:
                    await asyncio.wait_for(self.stop_event.wait(), timeout=1.5)
                except asyncio.TimeoutError:
                    pass

    async def handle_proxy_client(
        self,
        reader: asyncio.StreamReader,
        writer: asyncio.StreamWriter,
    ) -> None:
        is_ws = False
        try:
            raw_hdr = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), timeout=5.0)
            lines = raw_hdr.decode("latin1").split("\r\n")
            if not lines:
                return
            parts = lines[0].split(" ")
            if len(parts) < 2:
                return
            method, target = parts[0].upper(), parts[1].split("?", 1)[0]
            headers: Dict[str, str] = {}
            for ln in lines[1:]:
                if ":" in ln:
                    k, v = ln.split(":", 1)
                    headers[k.strip().lower()] = v.strip()

            if target == "/ws" and headers.get("upgrade", "").lower() == "websocket":
                ws_key = headers.get("sec-websocket-key", "")
                if not ws_key:
                    writer.write(b"HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n")
                    await writer.drain()
                    return
                resp = (
                    "HTTP/1.1 101 Switching Protocols\r\n"
                    "Upgrade: websocket\r\n"
                    "Connection: Upgrade\r\n"
                    f"Sec-WebSocket-Accept: {ws_accept_key(ws_key)}\r\n\r\n"
                )
                writer.write(resp.encode("ascii"))
                await writer.drain()
                is_ws = True
                self.ws_clients.add(writer)
                self.status_dirty = True

                # Trigger fresh snapshots for the newly connected BBS client
                await self.send_upstream_binary(pack_pkt(PKT_SYNC_REQ), log_tx=False)

                while not self.stop_event.is_set():
                    try:
                        opcode, payload = await asyncio.wait_for(
                            ws_read_frame(reader, expect_masked=True),
                            timeout=1.0,
                        )
                    except asyncio.TimeoutError:
                        continue
                    if opcode == 0x09:
                        await ws_write_frame(writer, 0x0A, payload, masked=False)
                    elif opcode == 0x08:
                        try:
                            await ws_write_frame(writer, 0x08, b"", masked=False)
                        except Exception:
                            pass
                        break
                    elif opcode == 0x02:
                        await self.send_upstream_binary(payload, log_tx=True)
                return

            # Static HTTP serving from local bbs/
            if method not in ("GET", "HEAD"):
                writer.write(b"HTTP/1.1 405 Method Not Allowed\r\nConnection: close\r\n\r\n")
                await writer.drain()
                return

            if target == "/api/status":
                body = json.dumps({
                    "proxy": True,
                    "upstream_connected": self.upstream_connected,
                    "host": self.host,
                    "board": self.board_name,
                    "active_ch": self.active_ch,
                    "bpm": self.bpm,
                }).encode("utf-8")
                self._send_http(writer, 200, "application/json", body, method == "HEAD")
                await writer.drain()
                return

            rel = "index.html" if target in ("/", "/index.html") else target.lstrip("/")
            fs_path = (BBS_DIR / rel).resolve()
            bbs_root = BBS_DIR.resolve()
            if bbs_root not in fs_path.parents and fs_path != bbs_root:
                self._send_http(writer, 403, "text/plain", b"Forbidden", method == "HEAD")
                await writer.drain()
                return
            if not fs_path.is_file():
                self._send_http(writer, 404, "text/plain", b"Not Found", method == "HEAD")
                await writer.drain()
                return

            ctype, _ = mimetypes.guess_type(str(fs_path))
            if fs_path.suffix == ".js":
                ctype = "application/javascript; charset=utf-8"
            elif fs_path.suffix == ".html":
                ctype = "text/html; charset=utf-8"
            elif not ctype:
                ctype = "application/octet-stream"

            body = fs_path.read_bytes()
            self._send_http(writer, 200, ctype, body, method == "HEAD")
            await writer.drain()

        except Exception:
            pass
        finally:
            if is_ws:
                self.ws_clients.discard(writer)
                self.status_dirty = True
            try:
                writer.close()
                await writer.wait_closed()
            except Exception:
                pass

    @staticmethod
    def _send_http(
        writer: asyncio.StreamWriter,
        code: int,
        ctype: str,
        body: bytes,
        head_only: bool,
    ) -> None:
        reason = {200: "OK", 403: "Forbidden", 404: "Not Found"}.get(code, "Error")
        hdr = (
            f"HTTP/1.1 {code} {reason}\r\n"
            f"Content-Type: {ctype}\r\n"
            f"Content-Length: {len(body)}\r\n"
            f"Cache-Control: no-store\r\n"
            f"Connection: close\r\n\r\n"
        ).encode("ascii")
        writer.write(hdr)
        if not head_only:
            writer.write(body)

    def handle_key(self, ch: str) -> None:
        ts_ms = self.rec.now_ms()
        cue = None
        if ch == "m":
            cue = "screen=mixer"
        elif ch == "s":
            cue = "screen=midi"
        elif ch == "t":
            cue = "screen=usb_tech"
        elif ch == "g":
            cue = "screen=glo"
        elif ch in ("0", "1", "2"):
            cue = f"edit_page={ch}"
        elif ch == " ":
            self.marker_idx += 1
            cue = f"marker=mark_{self.marker_idx}"
        elif ch in ("q", "Q", "\x03"):
            self.stop_event.set()
            return

        if cue:
            self.rec.write_record(REC_KIND_CUE, cue.encode("utf-8"), ts_ms=ts_ms)
            self.log_line(f"[{fmt_ts_ms(ts_ms)}] CUE: {cue}")

    async def status_loop(self) -> None:
        while not self.stop_event.is_set():
            elapsed_ms = self.rec.now_ms()
            conn = "LIVE" if self.upstream_connected else "WAIT"
            line = (
                f"\r\033[K[{fmt_ts_ms(elapsed_ms)}] {conn} | RX:{self.rec.rx_count} "
                f"| {self.board_name} | {self.active_ch}/4 CH | {self.bpm} BPM "
                f"| BBS:{len(self.ws_clients)} | keys: m/s/t/g 0/1/2 SPACE=mark q=stop"
            )
            sys.stdout.write(line)
            sys.stdout.flush()
            try:
                await asyncio.wait_for(self.stop_event.wait(), timeout=0.25)
            except asyncio.TimeoutError:
                pass

    async def run(self) -> None:
        server = None
        if self.enable_proxy:
            server = await asyncio.start_server(
                self.handle_proxy_client,
                self.proxy_host,
                self.proxy_port,
            )
            print(f"Local BBS proxy listening on http://{self.proxy_host}:{self.proxy_port}/")
        print(f"Recording to {self.rec.path} ...")

        tasks = [
            asyncio.create_task(self.upstream_loop()),
            asyncio.create_task(self.status_loop()),
        ]
        try:
            await self.stop_event.wait()
        finally:
            for t in tasks:
                t.cancel()
            await asyncio.gather(*tasks, return_exceptions=True)
            if server is not None:
                server.close()
                await server.wait_closed()
            sys.stdout.write("\n")
            sys.stdout.flush()


async def run_capture_async(args: argparse.Namespace) -> int:
    rec = S1Recorder(Path(args.output))
    session = CaptureSession(
        host=args.host,
        port=args.port,
        rec=rec,
        proxy_host=args.proxy_host,
        proxy_port=args.proxy_port,
        enable_proxy=not args.no_proxy,
    )

    loop = asyncio.get_running_loop()
    for sig in (signal.SIGINT, signal.SIGTERM):
        try:
            loop.add_signal_handler(sig, session.stop_event.set)
        except NotImplementedError:
            pass

    stdin_fd = None
    old_termios = None
    if sys.stdin.isatty():
        stdin_fd = sys.stdin.fileno()
        old_termios = termios.tcgetattr(stdin_fd)
        tty.setcbreak(stdin_fd)

        def _on_stdin() -> None:
            try:
                data = os.read(stdin_fd, 16)
            except OSError:
                return
            for b in data:
                session.handle_key(chr(b))

        loop.add_reader(stdin_fd, _on_stdin)

    try:
        await session.run()
    finally:
        if stdin_fd is not None:
            try:
                loop.remove_reader(stdin_fd)
            except Exception:
                pass
            if old_termios is not None:
                termios.tcsetattr(stdin_fd, termios.TCSADRAIN, old_termios)
        rec.close()

    print(
        f"Saved {args.output}: RX={rec.rx_count}, TX={rec.tx_count}, Cues={rec.cue_count}, "
        f"Duration={fmt_ts_ms(rec.last_ts_ms)}"
    )
    if args.render_out:
        return run_render_pipeline(
            input_path=Path(args.output),
            output_path=Path(args.render_out),
            board="auto",
            scale=args.scale,
            fps=args.fps,
            cues=None,
            start_sec=None,
            end_sec=None,
            bezel=args.bezel,
            no_auto_screen=False,
        )
    print(f"Render with: python3 scripts/sim_capture.py render {args.output} -o sim.mp4 --bezel")
    return 0


# ---------------------------------------------------------------------------
# Compiler & FFmpeg Render Pipeline
# ---------------------------------------------------------------------------

def ensure_renderer_binary(board: str) -> Path:
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    bin_path = BUILD_DIR / f"sim_video_render_{board}"
    version = get_version_string()

    src_paths = [ROOT / p for p in SIM_C_SRCS]
    extra_hdrs = [
        ROOT / "src/ui/s1_ui.h",
        ROOT / "src/core/s1_proto.h",
        ROOT / "src/mix/s1_mixer.h",
        ROOT / "src/mix/s1_stream.h",
        ROOT / "src/midi/s1_midi_ctrl.h",
    ]
    newest_src = max(p.stat().st_mtime for p in (src_paths + extra_hdrs) if p.exists())
    if bin_path.exists() and bin_path.stat().st_mtime >= newest_src:
        return bin_path

    if board == "fm1":
        board_defs = [
            "-DS1_KNOB_LABEL_BASE=1u",
            "-DS1_CAP_TRS_MIDI_OUT=0u",
            "-DS1_BOARD_ID=0u",
        ]
    else:
        board_defs = [
            "-DS1_KNOB_LABEL_BASE=5u",
            "-DS1_CAP_TRS_MIDI_OUT=1u",
            "-DS1_BOARD_ID=2u",
        ]

    cmd = [
        os.environ.get("CC", "cc"),
        "-std=c11",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-O2",
        "-Isrc",
        f'-DS1_VERSION="{version}"',
        *board_defs,
        *[str(p) for p in src_paths],
        "-o",
        str(bin_path),
    ]
    print(f"Compiling SIM renderer ({board})...", file=sys.stderr)
    subprocess.run(cmd, cwd=ROOT, check=True)
    return bin_path


def run_render_pipeline(
    input_path: Path,
    output_path: Path,
    board: str = "auto",
    scale: int = 3,
    fps: int = 30,
    cues: Optional[Path] = None,
    start_sec: Optional[float] = None,
    end_sec: Optional[float] = None,
    bezel: bool = False,
    no_auto_screen: bool = False,
) -> int:
    if not input_path.is_file():
        print(f"error: input file not found: {input_path}", file=sys.stderr)
        return 1

    eff_board = detect_board_from_s1rec(input_path) if board == "auto" else board
    bin_path = ensure_renderer_binary(eff_board)

    render_cmd = [str(bin_path), str(input_path), "--fps", str(fps)]
    if start_sec is not None:
        render_cmd.extend(["--start", str(int(round(start_sec * 1000.0)))])
    if end_sec is not None:
        render_cmd.extend(["--end", str(int(round(end_sec * 1000.0)))])
    if cues is not None:
        render_cmd.extend(["--cues", str(cues)])
    if no_auto_screen:
        render_cmd.append("--no-auto-screen")
    if board == "fm1":
        render_cmd.extend(["--board-id", "0"])
    elif board == "smk37":
        render_cmd.extend(["--board-id", "2"])

    w = 240 * scale
    h = 240 * scale
    vf_parts = [f"scale={w}:{h}:flags=neighbor"]
    if bezel:
        inner = 2
        outer = max(12, scale * 6)
        if outer & 1:
            outer += 1
        iw = w + inner * 2
        ih = h + inner * 2
        ow = iw + outer * 2
        oh = ih + outer * 2
        vf_parts.append(f"pad={iw}:{ih}:{inner}:{inner}:color=#283e46")
        vf_parts.append(f"pad={ow}:{oh}:{outer}:{outer}:color=#101820")
    vf_parts.append("format=yuv420p")
    vf = ",".join(vf_parts)

    output_path.parent.mkdir(parents=True, exist_ok=True)
    ffmpeg_cmd = [
        "ffmpeg",
        "-y",
        "-loglevel",
        "error",
        "-stats",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb565le",
        "-video_size",
        "240x240",
        "-framerate",
        str(fps),
        "-i",
        "-",
        "-vf",
        vf,
        "-c:v",
        "libx264",
        "-preset",
        "medium",
        "-crf",
        "16",
        "-pix_fmt",
        "yuv420p",
        "-movflags",
        "+faststart",
        str(output_path),
    ]

    print(f"Rendering {input_path} -> {output_path} (board={eff_board}, {fps}fps, scale={scale}x, bezel={bezel})")
    ren_proc = subprocess.Popen(render_cmd, stdout=subprocess.PIPE)
    assert ren_proc.stdout is not None
    ff_proc = subprocess.Popen(ffmpeg_cmd, stdin=ren_proc.stdout)
    ren_proc.stdout.close()

    ff_rc = ff_proc.wait()
    ren_rc = ren_proc.wait()
    if ren_rc != 0:
        print(f"error: sim_video_render exited with {ren_rc}", file=sys.stderr)
        return ren_rc
    if ff_rc != 0:
        print(f"error: ffmpeg exited with {ff_rc}", file=sys.stderr)
        return ff_rc
    print(f"Done: {output_path}")
    return 0


# ---------------------------------------------------------------------------
# Inspect Subcommand
# ---------------------------------------------------------------------------

def cmd_inspect(args: argparse.Namespace) -> int:
    path = Path(args.input)
    if not path.is_file():
        print(f"error: file not found: {path}", file=sys.stderr)
        return 1

    rx_types: Dict[str, int] = {}
    tx_count = 0
    cues: List[Tuple[int, str]] = []
    board_id: Optional[int] = None
    ch_formats: Dict[int, str] = {}
    midi_names: Dict[int, str] = {}
    first_ts: Optional[int] = None
    last_ts = 0

    for ts_ms, kind, payload in iter_s1rec(path):
        if first_ts is None:
            first_ts = ts_ms
        last_ts = ts_ms
        if kind == REC_KIND_RX:
            if len(payload) >= 4:
                pname = PKT_NAMES.get(payload[3], f"0x{payload[3]:02X}")
                rx_types[pname] = rx_types.get(pname, 0) + 1
            if len(payload) >= 24 and payload[3] == PKT_SYS_DIAG and verify_pkt_crc(payload):
                board_id = (payload[23] >> 4) & 0x0F
            elif len(payload) >= 16 and payload[3] == PKT_BUS_SNAPSHOT and payload[4] < 4 and verify_pkt_crc(payload):
                ch = payload[4]
                act = payload[5] & 1
                if act:
                    nch = payload[9] or 2
                    rate = struct.unpack_from("<I", payload, 12)[0] or 44100
                    ch_formats[ch] = f"{rate/1000:.1f}kHz {nch}ch"
            elif len(payload) >= 21 and payload[3] == PKT_MIDI_SNAPSHOT and verify_pkt_crc(payload):
                port = payload[4]
                conn = payload[5] & 1
                if conn:
                    raw_nm = payload[13:21].split(b"\x00", 1)[0]
                    nm = raw_nm.decode("ascii", errors="replace").strip() or "DEV"
                    midi_names[port] = nm
        elif kind == REC_KIND_TX:
            tx_count += 1
        elif kind == REC_KIND_CUE:
            cues.append((ts_ms, payload.decode("utf-8", errors="replace")))

    dur_ms = (last_ts - first_ts) if first_ts is not None else 0
    print(f"File:     {path}")
    print(f"Duration: {fmt_ts_ms(dur_ms)} (0 .. {last_ts} ms)")
    if board_id is not None:
        print(f"Board:    {BOARD_NAMES.get(board_id, f'Board#{board_id}')} (id={board_id})")
    else:
        print("Board:    (no SYS_DIAG packet found)")
    print(f"RX pkts:  {sum(rx_types.values())} {rx_types}")
    print(f"TX pkts:  {tx_count}")
    if ch_formats:
        print("Audio CH: " + ", ".join(f"CH{c+1}={fmt}" for c, fmt in sorted(ch_formats.items())))
    if midi_names:
        print("MIDI Out: " + ", ".join(f"P{p+1}={nm}" for p, nm in sorted(midi_names.items())))
    print(f"Cues:     {len(cues)}")
    for ts_ms, text in cues:
        print(f"  {fmt_ts_ms(ts_ms)}  {text}")

    if args.export_cues:
        cue_path = Path(args.export_cues)
        cue_path.parent.mkdir(parents=True, exist_ok=True)
        lines = [
            f"# SUM-1 SIM cue sheet exported from {path.name}",
            "# Syntax: <MM:SS.mmm> <command>",
            "# Commands: screen=mixer|midi|usb_tech|glo  edit_page=0..2  kmode=levels|fx|edit|voc",
            "#           scope=mst|ch1..ch4  fx=0..15  hud=TEXT  auto_screen=0|1",
            "",
        ]
        for ts_ms, text in cues:
            if text.startswith("marker="):
                lines.append(f"# {fmt_ts_ms(ts_ms)} {text}")
            else:
                lines.append(f"{fmt_ts_ms(ts_ms)} {text}")
        cue_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        print(f"Exported cue sheet to {cue_path}")

    return 0


# ---------------------------------------------------------------------------
# Demo Synthetic .s1rec Generator
# ---------------------------------------------------------------------------

def _demo_ch_snap(
    ch: int,
    active: int,
    channels: int,
    rate: int,
    level: int,
    pan: int = 0,
    echo_snd: int = 0,
    rev_snd: int = 0,
    tune_mix: int = 0,
    afb_amt: int = 0,
) -> bytes:
    buf = bytearray(96)
    buf[0:4] = bytes([PKT_MAGIC_0, PKT_MAGIC_1, PKT_VERSION, PKT_BUS_SNAPSHOT])
    buf[4] = ch
    buf[5] = active & 1
    buf[6] = level & 0xFF
    buf[7] = pan & 0xFF
    buf[9] = channels
    buf[10] = 2
    buf[11] = ch + 1
    struct.pack_into("<I", buf, 12, rate)
    buf[16] = 255  # voc mix
    buf[17] = 2    # voc carrier SUP
    buf[19] = 1    # MAJ
    buf[20] = 3    # TRI
    buf[22] = 1    # formant +1
    buf[23] = 108  # release
    # FX slots: ECHO=8, REVERB=9, TUNE=13, AFB=15
    buf[26 + 8 * 4] = echo_snd
    buf[26 + 8 * 4 + 1] = 64
    buf[26 + 8 * 4 + 2] = 128
    buf[26 + 8 * 4 + 3] = 140
    buf[26 + 9 * 4] = rev_snd
    buf[26 + 13 * 4] = tune_mix
    buf[26 + 15 * 4] = afb_amt
    struct.pack_into("<H", buf, 94, s1_crc16(bytes(buf[:94])))
    return bytes(buf)


def _demo_master_snap(bpm: int = 122, bpm_run: int = 1) -> bytes:
    buf = bytearray(80)
    buf[0:4] = bytes([PKT_MAGIC_0, PKT_MAGIC_1, PKT_VERSION, PKT_BUS_SNAPSHOT])
    buf[4] = 0xFF
    buf[5] = (1 << 1) | ((bpm_run & 1) << 3) | (1 << 4)  # dac_enabled, bpm_running, midi_clk
    buf[6] = 216
    buf[7] = 200
    buf[9] = 64
    buf[10] = 0
    buf[11] = 1
    struct.pack_into("<H", buf, 12, bpm)
    buf[15] = 1  # BULK-EMU
    buf[16] = 2  # WIFI STA
    buf[17] = 1 | (1 << 1)  # BLE on, MIDI CLK MASTER
    buf[22] = 3  # duck src CH3 (Blue Yeti)
    buf[23] = 128
    buf[24] = 80
    buf[25] = 96
    struct.pack_into("<H", buf, 78, s1_crc16(bytes(buf[:78])))
    return bytes(buf)


def _demo_sys_diag(board_id: int, fader_bank: int, txns: int = 4000) -> bytes:
    buf = bytearray(64)
    buf[0:4] = bytes([PKT_MAGIC_0, PKT_MAGIC_1, PKT_VERSION, PKT_SYS_DIAG])
    struct.pack_into("<I", buf, 4, 48)
    struct.pack_into("<I", buf, 8, 0)
    struct.pack_into("<I", buf, 12, 110)
    struct.pack_into("<I", buf, 16, txns)
    buf[20] = 47
    buf[21] = 1 | (4 << 1) | (1 << 5) | (1 << 6)  # hub_found, 4p, run, host
    buf[22] = 1 | ((fader_bank & 3) << 6)
    buf[23] = 4 | ((board_id & 0x0F) << 4)
    for ch in range(4):
        buf[24 + ch * 4] = 100
    ip = b"192.168.1.42"
    ver = get_version_string().encode("ascii")[:6]
    buf[40:40 + len(ip)] = ip
    buf[56:56 + len(ver)] = ver
    struct.pack_into("<H", buf, 62, s1_crc16(bytes(buf[:62])))
    return bytes(buf)


def _demo_midi_snap(port: int, name: str, active_port: int, cutoff: int, connected: int = 1) -> bytes:
    buf = bytearray(96)
    buf[0:4] = bytes([PKT_MAGIC_0, PKT_MAGIC_1, PKT_VERSION, PKT_MIDI_SNAPSHOT])
    buf[4] = port
    armed = 1 if port == active_port else 0
    buf[5] = (connected & 1) | (1 << 2) | (armed << 5)
    buf[6] = active_port & 3
    buf[7] = port & 0x0F
    buf[9] = 100
    nm = name.encode("ascii")[:8]
    buf[13:13 + len(nm)] = nm
    defs = [
        (74, cutoff, b"CUT"),
        (71, 42, b"RES"),
        (73, 18, b"ATK"),
        (72, 60, b"REL"),
        (1, 24, b"MOD"),
        (11, 127, b"EXP"),
        (91, 48, b"REV"),
        (93, 20, b"CHO"),
        (7, 108, b"VOL"),
        (10, 64, b"PAN"),
        (64, 0, b"SUS"),
        (75, 64, b"BRT"),
    ]
    for i, (cc_n, cc_v, lbl) in enumerate(defs):
        buf[21 + i] = cc_n
        buf[33 + i] = cc_v & 0x7F
        buf[45 + i * 4:45 + i * 4 + len(lbl)] = lbl
    struct.pack_into("<H", buf, 94, s1_crc16(bytes(buf[:94])))
    return bytes(buf)


def _demo_meters(
    seq: int,
    peaks: List[int],
    scope: int,
    kmode: int,
    ffx: int,
    voc_ch: int,
    bpm: int,
    beat_phase: int,
    voc_notes: Optional[List[int]] = None,
    tuner: Optional[Tuple[int, int, int, int]] = None,
) -> bytes:
    buf = bytearray(32)
    buf[0:4] = bytes([PKT_MAGIC_0, PKT_MAGIC_1, PKT_VERSION, PKT_METERS])
    struct.pack_into("<H", buf, 4, seq & 0xFFFF)
    for i in range(4):
        pk = max(0, min(255, peaks[i]))
        buf[6 + i] = pk
        buf[10 + i] = max(0, min(255, int(pk * 0.94)))
    m_pk = max(peaks)
    buf[14] = m_pk
    buf[15] = max(0, int(m_pk * 0.95))
    buf[16] = 0x0F | (1 << 5) | (1 << 7)  # 4/4 active, bpm running, dac enabled
    vcode = (voc_ch + 1) if voc_ch >= 0 else 0
    scode = (scope + 1) if scope >= 0 else 0
    buf[18] = ((vcode & 7) << 2) | ((scode & 7) << 5)
    buf[19] = (ffx & 0x0F) | ((kmode & 3) << 4) | (1 << 7)
    struct.pack_into("<H", buf, 20, bpm)
    buf[22] = beat_phase & 0xFF
    buf[23] = 88  # battery
    buf[24] = (2 << 2) | (2 << 4) | (1 << 7)  # STA, CONNECTED, midi_clk
    buf[25] = 0xCC  # -52 dBm
    if tuner is not None:
        buf[26:30] = bytes([tuner[0], tuner[1], tuner[2], tuner[3] & 0xFF])
    elif voc_notes:
        for i in range(min(4, len(voc_notes))):
            buf[26 + i] = voc_notes[i]
    struct.pack_into("<H", buf, 30, s1_crc16(bytes(buf[:30])))
    return bytes(buf)


def cmd_demo(args: argparse.Namespace) -> int:
    board_id = 0 if args.board == "fm1" else 2
    s1rec_path = Path(args.s1rec) if args.s1rec else (BUILD_DIR / f"demo_{args.board}.s1rec")
    rec = S1Recorder(s1rec_path)

    try:
        # Initial snapshots at t=0
        rec.write_record(REC_KIND_RX, _demo_ch_snap(0, 1, 2, 44100, 196, pan=-8, echo_snd=64), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_ch_snap(1, 1, 2, 44100, 184, pan=8, rev_snd=48), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_ch_snap(2, 1, 2, 48000, 200, tune_mix=160, afb_amt=140), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_ch_snap(3, 1, 1, 16000, 168), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_master_snap(122, 1), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_sys_diag(board_id, fader_bank=0), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_midi_snap(0, "SHRUB", 0, 72), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_midi_snap(1, "SLOOP", 0, 96), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_midi_snap(2, "", 0, 64, connected=0), ts_ms=0)
        rec.write_record(REC_KIND_RX, _demo_midi_snap(3, "", 0, 64, connected=0), ts_ms=0)

        duration_ms = 8000
        step_ms = 33
        seq = 0
        for ts in range(0, duration_ms + 1, step_ms):
            seq += 1
            beat = (ts * 122.0) / 60000.0
            phase = int((beat % 1.0) * 255.0)
            kick = max(0.0, 1.0 - (beat % 1.0) * 3.0)
            p1 = int(95 + 85 * abs(math.sin(beat * math.pi)))
            p2 = int(110 + 95 * kick)
            p3 = int(150 * max(0.0, math.sin(ts / 380.0))) if 2800 <= ts <= 5200 else 14
            p4 = int(125 * abs(math.sin(ts / 220.0))) if 3200 <= ts <= 4600 else 10

            scope = -1
            kmode = 0
            ffx = 0
            voc_ch = -1
            voc_notes = None
            tuner = None

            if 1800 <= ts < 3300:
                scope = 0
                kmode = 1
                ffx = 8  # ECHO
            elif 3300 <= ts < 4700:
                scope = 2
                kmode = 1
                ffx = 13  # TUNE
                tuner = (3, 1, 67, 2)
            elif 4700 <= ts < 6100:
                scope = 2
                kmode = 3
                voc_ch = 2
                voc_notes = [60, 64, 67, 0]

            if ts == 1600:
                rec.write_record(REC_KIND_RX, _demo_sys_diag(board_id, fader_bank=2), ts_ms=ts)
            if ts == 6100:
                rec.write_record(REC_KIND_RX, _demo_midi_snap(0, "SHRUB", 0, 88), ts_ms=ts)
            if ts == 6400:
                rec.write_record(REC_KIND_RX, _demo_midi_snap(0, "SHRUB", 0, 112), ts_ms=ts)
            if ts == 6900:
                rec.write_record(REC_KIND_CUE, b"screen=usb_tech", ts_ms=ts)

            rec.write_record(
                REC_KIND_RX,
                _demo_meters(seq, [p1, p2, p3, p4], scope, kmode, ffx, voc_ch, 122, phase, voc_notes, tuner),
                ts_ms=ts,
            )
    finally:
        rec.close()

    return run_render_pipeline(
        input_path=s1rec_path,
        output_path=Path(args.output),
        board=args.board,
        scale=args.scale,
        fps=args.fps,
        bezel=args.bezel,
    )


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="SUM-1 SIM Video Capture & Renderer")
    sub = p.add_subparsers(dest="cmd", required=True)

    pc = sub.add_parser("capture", help="Record live SUM-1 telemetry + run local BBS proxy")
    pc.add_argument("--host", default="sum1.local", help="SUM-1 hostname or IP (default: sum1.local)")
    pc.add_argument("--port", type=int, default=80, help="SUM-1 HTTP/WS port (default: 80)")
    pc.add_argument("-o", "--output", required=True, help="Output .s1rec file")
    pc.add_argument("--proxy-host", default="127.0.0.1", help="Local BBS proxy bind host (default: 127.0.0.1)")
    pc.add_argument("--proxy-port", type=int, default=8080, help="Local BBS proxy port (default: 8080)")
    pc.add_argument("--no-proxy", action="store_true", help="Disable local BBS HTTP/WS proxy")
    pc.add_argument("--render-out", help="Automatically render MP4 after capture stops")
    pc.add_argument("--scale", type=int, default=3, help="Integer pixel scale for --render-out (default: 3)")
    pc.add_argument("--fps", type=int, default=30, help="Output framerate for --render-out (default: 30)")
    pc.add_argument("--bezel", action="store_true", help="Add dark bezel around SIM when rendering")

    pr = sub.add_parser("render", help="Render a .s1rec capture to MP4")
    pr.add_argument("input", help="Input .s1rec file")
    pr.add_argument("-o", "--output", required=True, help="Output MP4 file")
    pr.add_argument("--board", choices=["auto", "smk37", "fm1"], default="auto", help="Hardware UI variant")
    pr.add_argument("--scale", type=int, default=3, help="Nearest-neighbor integer scale (default: 3 -> 720x720)")
    pr.add_argument("--fps", type=int, default=30, help="Output FPS (default: 30)")
    pr.add_argument("--cues", help="Optional text cue sheet (MM:SS.mmm command)")
    pr.add_argument("--start", type=float, help="Trim start in seconds")
    pr.add_argument("--end", type=float, help="Trim end in seconds")
    pr.add_argument("--bezel", action="store_true", help="Add dark outer bezel + 2px frame")
    pr.add_argument("--no-auto-screen", action="store_true", help="Disable automatic MIXER/MIDI screen switching")

    pi = sub.add_parser("inspect", help="Inspect a .s1rec file and export cues")
    pi.add_argument("input", help="Input .s1rec file")
    pi.add_argument("--export-cues", help="Export recorded cues/markers to a text file")

    pd = sub.add_parser("demo", help="Generate and render a synthetic 4-channel demo MP4")
    pd.add_argument("-o", "--output", required=True, help="Output MP4 file")
    pd.add_argument("--s1rec", help="Optional path to save the generated .s1rec")
    pd.add_argument("--board", choices=["smk37", "fm1"], default="smk37", help="Board variant")
    pd.add_argument("--scale", type=int, default=3, help="Nearest-neighbor integer scale (default: 3)")
    pd.add_argument("--fps", type=int, default=30, help="Output FPS (default: 30)")
    pd.add_argument("--bezel", action="store_true", help="Add dark outer bezel + 2px frame")

    return p


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    if args.cmd == "capture":
        return asyncio.run(run_capture_async(args))
    if args.cmd == "render":
        return run_render_pipeline(
            input_path=Path(args.input),
            output_path=Path(args.output),
            board=args.board,
            scale=args.scale,
            fps=args.fps,
            cues=Path(args.cues) if args.cues else None,
            start_sec=args.start,
            end_sec=args.end,
            bezel=args.bezel,
            no_auto_screen=args.no_auto_screen,
        )
    if args.cmd == "inspect":
        return cmd_inspect(args)
    if args.cmd == "demo":
        return cmd_demo(args)
    return 2


if __name__ == "__main__":
    sys.exit(main())
