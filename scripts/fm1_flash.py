#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Zero-dependency Linux ALSA RawMIDI wrapper around fm1_install.py for FM-1 & SMK-37.

Uses /dev/snd/midiC*D* directly (discovered via `amidi -l`) so flashing works
without installing mido or python-rtmidi. Supports 20-block (FM-1) and 36-block
(SMK-37) .fwsc containers with strict family cross-flash protection.

Usage:
  scripts/fm1_flash.py --info
  scripts/fm1_flash.py build/fm1/sum1.fwsc --yes
  scripts/fm1_flash.py build/smk37-elite/sum1-smk37-elite.fwsc --yes
"""
import binascii
import errno
import importlib.util
import os
import queue
import re
import select
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INSTALLER_CANDIDATES = [
    ROOT / "build" / "fm1" / "fm1_install.py",
    ROOT / "build" / "smk37-elite" / "fm1_install.py",
    ROOT / "build" / "smk37-pro" / "fm1_install.py",
    ROOT / "build" / "smk37-mke" / "fm1_install.py",
    ROOT / "fm1_install.py",
]


def _crc16(data: bytes) -> int:
    return binascii.crc_hqx(data, 0) & 0xFFFF


def _enc_crypt(buf: bytearray, off: int, size: int, key: int = 0xFFFF) -> None:
    for i in range(size):
        buf[off + i] ^= key & 0xFF
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF


def _deinterleave(raw: bytes, blocks: int) -> bytes | None:
    if len(raw) < blocks * 0x30:
        return None
    out = bytearray()
    for i in range(blocks):
        out += raw[i * 0x30:i * 0x30 + 0x2F]
    out += raw[blocks * 0x30:]
    return bytes(out)


def _decode_ufw_ok(logical: bytes) -> bool:
    if len(logical) < 0x40 + 2 * 0x50:
        return False
    hdr = bytearray(logical[:0x40])
    _enc_crypt(hdr, 0, 0x40)
    hdr_crc, lst_crc, total, nfiles = struct.unpack_from("<HHIH", hdr, 0)
    if _crc16(bytes(hdr[2:0x40])) != hdr_crc:
        return False
    if nfiles < 2 or nfiles > 32 or total > len(logical) or 0x40 + nfiles * 0x50 > len(logical):
        return False
    lst = logical[0x40:0x40 + nfiles * 0x50]
    if _crc16(lst) != lst_crc:
        return False
    has_flash = False
    has_ota = False
    for i in range(nfiles):
        e = bytearray(lst[i * 0x50:(i + 1) * 0x50])
        _enc_crypt(e, 0, 0x50)
        fcrc = struct.unpack_from("<H", e, 4)[0]
        off, flen = struct.unpack_from("<II", e, 8)
        name = bytes(e[0x40:0x50]).split(b"\x00", 1)[0].split(b"\xFF", 1)[0].decode("ascii", "ignore")
        if name in ("flash.bin", "ota.bin"):
            if off + flen > len(logical) or _crc16(logical[off:off + flen]) != fcrc:
                return False
            if name == "flash.bin":
                has_flash = True
            else:
                has_ota = True
    return has_flash and has_ota


def detect_blocks(raw: bytes) -> int:
    for blocks in (36, 20):
        log = _deinterleave(raw, blocks)
        if log is not None and _decode_ufw_ok(log):
            return blocks
    if len(raw) >= 36 * 0x30 and any(raw[i * 0x30 + 0x2F] != 0x7D for i in range(20, 36)):
        return 36
    return 20


def family_of(text: str) -> str | None:
    m = str(text).split("_", 1)[0].lower()
    if m.startswith("ota-"):
        m = m[4:]
    if m.startswith("fm-1"):
        return "fm1"
    if m.startswith("smk-37") or m.startswith("mke-p37") or m.startswith("smk"):
        return "smk37"
    return None


def _patch_installer(mod) -> None:
    mod.PORT_RE = re.compile(r"fm-?1|smk-?37|mke-?p37|felucca|ota|composite|sinco|m-?vave|sum-?1|usb-midi", re.I)

    def product_of(raw):
        blocks = detect_blocks(raw)
        if len(raw) < blocks * 0x30:
            raise mod.InstallError("badpkg", "the file is too short to be a WL82 package")
        return "".join(
            chr((raw[i * 0x30 + 0x2F] - i - 1) & 0xFF)
            for i in range(blocks)
            if raw[i * 0x30 + 0x2F] != 0x7D
        )

    def logical_image(raw):
        blocks = detect_blocks(raw)
        out = _deinterleave(raw, blocks)
        if out is None:
            raise mod.InstallError("badpkg", "the file is too short to be a WL82 package")
        return out

    orig_install = mod.Updater.install

    def safe_install(self, dev, image, product, step=lambda *a: None, classic=False):
        dev_fam = family_of(dev.id.text)
        pkg_fam = family_of(product)
        if not dev_fam or not pkg_fam or dev_fam != pkg_fam:
            dev.link.close()
            raise mod.InstallError(
                "model",
                f"the device is {dev.id.text} ({dev_fam}), refusing cross-flash with {product} ({pkg_fam})",
            )
        return orig_install(self, dev, image, product, step=step, classic=classic)

    mod.product_of = product_of
    mod.logical_image = logical_image
    mod.Updater.install = safe_install


def _load_installer():
    inst_path = next((p for p in INSTALLER_CANDIDATES if p.exists()), None)
    if inst_path is None:
        sys.exit(f"ERROR: fm1_install.py not found (run `make firmware` first)")
    spec = importlib.util.spec_from_file_location("fm1_install", inst_path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    _patch_installer(mod)
    return mod


def _list_alsa_ports() -> dict[str, str]:
    """Return {display_name: '/dev/snd/midiC<c>D<d>'} from `amidi -l`."""
    r = subprocess.run(["amidi", "-l"], capture_output=True, text=True, check=False)
    ports: dict[str, str] = {}
    for line in r.stdout.splitlines():
        m = re.match(r"^\s*([IO]+)\s+hw:(\d+),(\d+)(?:,\d+)?\s+(.+?)\s*$", line)
        if not m:
            continue
        direction, card, dev, name = m.group(1), m.group(2), m.group(3), m.group(4)
        if "I" in direction and "O" in direction:
            ports[f"{name} [hw:{card},{dev}]"] = f"/dev/snd/midiC{card}D{dev}"
    return ports


class AlsaRawMidiLink:
    def __init__(self, backend, name: str, dev_path: str):
        self.backend = backend
        self.name = name
        self.dev_path = dev_path
        self.fd = os.open(dev_path, os.O_RDWR | os.O_NONBLOCK)
        self.q: queue.Queue[bytes] = queue.Queue()
        self._closed = False
        self._err = False
        self._thread = threading.Thread(target=self._rx_loop, daemon=True)
        self._thread.start()
        time.sleep(0.15)

    def _rx_loop(self) -> None:
        in_sysex = False
        buf = bytearray()
        while not self._closed:
            try:
                rlist, _, _ = select.select([self.fd], [], [], 0.1)
            except (OSError, ValueError):
                self._err = True
                break
            if not rlist:
                continue
            try:
                chunk = os.read(self.fd, 4096)
            except BlockingIOError:
                continue
            except OSError:
                self._err = True
                break
            if not chunk:
                self._err = True
                break
            for b in chunk:
                if b == 0xF0:
                    buf = bytearray([0xF0])
                    in_sysex = True
                elif in_sysex:
                    if b == 0xF7:
                        buf.append(0xF7)
                        self.q.put(bytes(buf))
                        buf.clear()
                        in_sysex = False
                    elif b >= 0xF8:
                        # Real-time MIDI byte (clock/active sense): ignore inside SysEx
                        continue
                    elif b & 0x80:
                        # Unexpected status aborts current SysEx
                        buf.clear()
                        in_sysex = False
                    else:
                        buf.append(b)

    @property
    def lost(self) -> bool:
        if self._err or self._closed:
            return True
        return self.name not in self.backend.input_names()

    def send(self, pkt: bytes) -> bool:
        if self._closed or self._err:
            return False
        mv = memoryview(pkt)
        sent = 0
        deadline = time.monotonic() + 5.0
        while sent < len(pkt):
            rem = deadline - time.monotonic()
            if rem <= 0:
                return False
            try:
                _, wlist, _ = select.select([], [self.fd], [], min(rem, 0.25))
            except (OSError, ValueError):
                self._err = True
                return False
            if not wlist:
                continue
            try:
                n = os.write(self.fd, mv[sent:])
                if n <= 0:
                    self._err = True
                    return False
                sent += n
            except BlockingIOError:
                continue
            except OSError as e:
                if e.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                    continue
                self._err = True
                return False
        return True

    def read(self, timeout: float):
        try:
            return self.q.get(timeout=max(timeout, 0.0))
        except queue.Empty:
            return None

    def drain(self) -> None:
        while not self.q.empty():
            try:
                self.q.get_nowait()
            except queue.Empty:
                break

    def close(self) -> None:
        if not self._closed:
            self._closed = True
            try:
                os.close(self.fd)
            except OSError:
                pass


class AlsaRawMidiBackend:
    def _ports(self) -> dict[str, str]:
        return _list_alsa_ports()

    def input_names(self) -> list[str]:
        return list(self._ports().keys())

    def output_names(self) -> list[str]:
        return list(self._ports().keys())

    def open(self, in_name: str, out_name: str) -> AlsaRawMidiLink:
        del out_name
        ports = self._ports()
        if in_name not in ports:
            raise OSError(f"MIDI port disappeared: {in_name}")
        return AlsaRawMidiLink(self, in_name, ports[in_name])


def main() -> int:
    mod = _load_installer()
    return mod.main(argv=sys.argv[1:], backend=AlsaRawMidiBackend())


if __name__ == "__main__":
    sys.exit(main())
