#!/usr/bin/env python3
"""
Build a flashable WL82 package (.fwsc) for SUM-1 (M-VAVE FM-1 or SMK-37 Pro/Elite/MKE-P37)
using JieLi's Linux pi32v2 Clang toolchain + hugelton/felucca-bsp (MPL-2.0) + the
3 Apache-2.0 boot/config blobs from JieLi's fw-AC79_AIoT_SDK.

Run inside the SUM-1 WL82 Docker image (docker/Dockerfile.wl82):

  docker run --rm -u $(id -u):$(id -g) -v $PWD:/work -w /work sum1-wl82:local make firmware
  docker run --rm -u $(id -u):$(id -g) -v $PWD:/work -w /work sum1-wl82:local make firmware BOARD=smk37 MODEL=elite
"""
import argparse
import importlib.util
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

APP_XIP = 0x02000120
LOADER_LOAD = 0x01C0A800
LOADER_NAME = b"usb_hid_ota.bin"
PRODUCT_ID = "FM-1_8915"
CHIP_KEY = "0x980F"

SMK37_PRODUCTS = {
    "pro": ("SMK-37 Pro_8915", "-DS1_SMK_MODEL_PRO=1"),
    "elite": ("SMK-37 Elite_8915", "-DS1_SMK_MODEL_ELITE=1"),
    "mke": ("MKE-P37_8915", "-DS1_SMK_MODEL_MKE=1"),
}

C_SRCS = [
    "src/platform/wl82/s1_libc.c",
    "src/mix/s1_stream.c",
    "src/mix/s1_vocoder.c",
    "src/mix/s1_autotune.c",
    "src/mix/s1_choir.c",
    "src/mix/s1_mixer.c",
    "src/midi/s1_midi_ctrl.c",
    "src/midi/s1_midi_in.c",
    "src/midi/s1_ble_ctrl.c",
    "src/store/s1_store.c",
    "src/ui/s1_text.c",
    "src/ui/s1_splash.c",
    "src/ui/s1_qr.c",
    "src/ui/s1_ui.c",
    "src/debug/s1_diag.c",
    "src/debug/s1_rpc.c",
    "src/core/s1_proto.c",
    "src/net/s1_mini_tcp.c",
    "src/net/s1_usb_ncm.c",
    "src/platform/wl82/sum1_wl82.c",
]

COLD_OZ_SRCS = {
    "src/platform/wl82/s1_libc.c",
    "src/midi/s1_midi_ctrl.c",
    "src/midi/s1_midi_in.c",
    "src/midi/s1_ble_ctrl.c",
    "src/store/s1_store.c",
    "src/ui/s1_text.c",
    "src/ui/s1_splash.c",
    "src/ui/s1_qr.c",
    "src/ui/s1_ui.c",
    "src/debug/s1_diag.c",
    "src/debug/s1_rpc.c",
    "src/core/s1_proto.c",
    "src/net/s1_mini_tcp.c",
    "src/net/s1_usb_ncm.c",
    "src/platform/wl82/sum1_wl82.c",
}


def run(cmd, cwd=ROOT):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"CMD FAILED: {' '.join(map(str, cmd))}\n")
        sys.stderr.write(r.stdout + r.stderr)
        sys.exit(r.returncode)
    if r.stderr.strip():
        sys.stderr.write(r.stderr)
    return r.stdout


def find_compiler_rt(tc: Path):
    found = []
    for pat in ("*compiler-rt*.a", "*compiler_rt*.a"):
        for p in tc.rglob(pat):
            rel = str(p.relative_to(tc)).replace("\\", "/")
            if "pi32v2" in rel:
                found.append(p)

    def rank(p: Path):
        rel = str(p.relative_to(tc)).replace("\\", "/").lower()
        is_lto = 1 if ("lto" in rel or "bc" in rel) else 0
        is_hard = 1 if ("hard" in rel or "fpu" in rel) else 0
        if "/r1/" in rel:
            cpu = 0
        elif "/r3/" in rel:
            cpu = 2
        elif re.search(r"/r\d+/", rel):
            cpu = 3
        else:
            cpu = 1
        return (is_lto, is_hard, cpu, len(rel), rel)

    return sorted(set(found), key=rank)


def link_elf(ld, c_flags, app_dir, asm_objs, c_objs, tc, app_elf, ld_name):
    ld_script = str(ROOT / "src" / "platform" / "wl82" / ld_name)
    base = [str(ld), "--gc-sections", "-T", ld_script, *asm_objs, *c_objs]
    last_err = ""
    for rt_lib in find_compiler_rt(tc):
        r = subprocess.run([*base, "--start-group", str(rt_lib), "--end-group", "-o", str(app_elf)],
                           cwd=ROOT, capture_output=True, text=True)
        if r.returncode == 0:
            print(f"      linked compiler-rt: {rt_lib.relative_to(tc)}")
            return
        last_err = r.stdout + r.stderr
    softfp_obj = app_dir / "s1_softfp.o"
    run([*c_flags, "-c", str(ROOT / "src" / "platform" / "wl82" / "s1_softfp.c"), "-o", str(softfp_obj)])
    r = subprocess.run([*base, str(softfp_obj), "-o", str(app_elf)], cwd=ROOT, capture_output=True, text=True)
    if r.returncode == 0:
        print("      linked freestanding soft-float runtime (s1_softfp.c)")
        return
    sys.stderr.write(last_err + r.stdout + r.stderr)
    sys.exit(r.returncode)


def crc16_ccitt_zero(data: bytes) -> int:
    c = 0
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) if (c & 0x8000) else (c << 1)
        c &= 0xFFFF
    return c


def lz4_block_compress(src: bytes) -> bytes:
    """Greedy LZ4 block compressor for the RAM update loader."""
    n = len(src)
    out = bytearray()
    if n == 0:
        return bytes([0])
    table = {}
    anchor = 0
    i = 0
    limit = n - 12

    def emit_ext(v):
        while v >= 255:
            out.append(255)
            v -= 255
        out.append(v)

    while i < limit:
        key = src[i:i + 4]
        cand = table.get(key)
        table[key] = i
        if cand is None or i - cand > 0xFFFF or src[cand:cand + 4] != key:
            i += 1
            continue
        mlen = 4
        while i + mlen < n - 5 and src[cand + mlen] == src[i + mlen]:
            mlen += 1
        lit_len = i - anchor
        token = (min(lit_len, 15) << 4) | min(mlen - 4, 15)
        out.append(token)
        if lit_len >= 15:
            emit_ext(lit_len - 15)
        out.extend(src[anchor:i])
        out.extend(struct.pack("<H", i - cand))
        if mlen - 4 >= 15:
            emit_ext(mlen - 4 - 15)
        i += mlen
        anchor = i

    lit_len = n - anchor
    out.append(min(lit_len, 15) << 4)
    if lit_len >= 15:
        emit_ext(lit_len - 15)
    out.extend(src[anchor:])
    return bytes(out)


def wrap_ota_loader(image: bytes) -> bytes:
    def jlfs_hdr(dcrc, a, b, attr, name):
        body = struct.pack("<HIIBBH16s", dcrc, a, b, attr, 0, 0, name)
        return struct.pack("<H", crc16_ccitt_zero(body)) + body

    blocks = bytearray()
    for off in range(0, len(image), 4096):
        chunk = image[off:off + 4096]
        comp = lz4_block_compress(chunk)
        if len(comp) > 4096:
            raise SystemExit(f"ota loader block {off // 4096} exceeded 4096 B after LZ4")
        blocks += struct.pack("<II", len(comp), len(chunk)) + comp
    inner = jlfs_hdr(crc16_ccitt_zero(image), len(image), LOADER_LOAD, 0, LOADER_NAME)
    body = inner + bytes(blocks)
    return jlfs_hdr(crc16_ccitt_zero(body), 0x20, len(body), 0x41, LOADER_NAME) + body


def detect_version() -> str:
    """Resolve release version (without leading 'v') from env or latest git tag."""
    for env_key in ("SUM1_VERSION", "GITHUB_REF_NAME", "GITEA_REF_NAME"):
        val = os.environ.get(env_key, "").strip()
        if env_key == "SUM1_VERSION" and val:
            val = val[1:] if val.startswith("v") else val
            if re.match(r"^[0-9A-Za-z._-]{1,12}$", val):
                return val
        elif re.match(r"^v[0-9][0-9A-Za-z._-]{0,11}$", val):
            return val[1:]
    try:
        out = subprocess.check_output(
            ["git", "-c", "safe.directory=*", "describe", "--tags", "--abbrev=0"],
            cwd=str(ROOT), stderr=subprocess.DEVNULL, text=True,
        ).strip()
        if out.startswith("v"):
            out = out[1:]
        if re.match(r"^[0-9A-Za-z._-]{1,12}$", out):
            return out
    except Exception:
        pass
    return "0.4.0"


def verify_ota_commit_no_xip(objdump, app_elf: Path, syms: str) -> None:
    m = re.search(r"^([0-9a-f]+)\s+.*\s(\.ram_text)\s+([0-9a-f]+)\s+s1_ota_commit_ram$", syms, re.M)
    if not m:
        raise SystemExit("ERROR: s1_ota_commit_ram missing from .ram_text in sum1.elf")
    start = int(m.group(1), 16)
    size = int(m.group(3), 16)
    if size <= 0:
        raise SystemExit("ERROR: s1_ota_commit_ram has zero size")
    dis = run([str(objdump), "-d", f"--start-address={start:#x}", f"--stop-address={start + size:#x}", str(app_elf)])
    bad = re.findall(r"0x02[0-9a-f]{6}", dis, re.I)
    if bad:
        raise SystemExit(f"ERROR: s1_ota_commit_ram references XIP addresses: {bad}")
    print(f"      .ram_text safety: s1_ota_commit_ram ({size} B) has 0 XIP references")


def pack_smk37_fwsc(bsp: Path, sdk: Path, app_bytes: bytes, ota_bytes: bytes,
                    fwsc_path: Path, product: str, key: int) -> None:
    spec = importlib.util.spec_from_file_location("fm1pkg", str(bsp / "tools" / "fm1pkg.py"))
    pkg = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg)
    pkg.SDK = sdk

    app_slot = 0x97400
    flash_size = 0x9D000
    spl = pkg.sdk_file("uboot.boot")
    cfg_tool = pkg.sdk_file("cfg_tool.bin")
    eq = pkg.sdk_file("cfg/eq_cfg_hw.bin")
    isd = pkg.key_blob(key) + b"[FELUCCA]\r\n"

    f = bytearray(b"\xFF" * flash_size)
    spl_off = 0xA0
    isd_off = spl_off + len(spl)
    assert isd_off + len(isd) <= 0x4000
    f[spl_off:spl_off + len(spl)] = spl
    f[isd_off:isd_off + len(isd)] = isd
    top = (pkg.entry(pkg.crc16(spl), spl_off, len(spl), 0x00, 0x00, 0, "uboot.boot") +
           pkg.entry(pkg.crc16(isd), isd_off, len(isd), 0x02, 0x80, 0, "isd_config.ini") +
           pkg.entry(0xFFFF, 0x4000, 0xFFFFFFFF, 0x81, 0xFF, 0, "app_dir_head") +
           pkg.entry(0xFFFF, 0xFF000, 0x1000, 0x12, 0x01, 0xFFFF, "key_mac"))
    hdr = struct.pack("<H", pkg.crc16(pkg.FLASH_HDR)) + pkg.FLASH_HDR
    head = bytearray(hdr + top)
    for o in range(0, len(head), 32):
        pkg.enc(head, o, 32)
    f[0:len(head)] = head

    if len(app_bytes) > app_slot:
        raise SystemExit(f"app is {len(app_bytes)} B, the SMK-37 slot is {app_slot} B")
    app = app_bytes + b"\xFF" * (app_slot - len(app_bytes))
    blk = 0x120 + app_slot + len(cfg_tool)
    area = bytearray(b"\xFF" * blk)
    area[0x120:0x120 + app_slot] = app
    area[0x120 + app_slot:blk] = cfg_tool
    ents = [
        pkg.entry(pkg.crc16(app), 0x120, app_slot, 0x82, 0xFF, 0, "app.bin"),
        pkg.entry(pkg.crc16(cfg_tool), 0x120 + app_slot, len(cfg_tool), 0x82, 0xFF, 0, "cfg_tool.bin"),
        pkg.entry(0xFFFF, 0x9D000, 0x23000, 0x12, 0x80, 0, bytes.fromhex("564d00ffffffffffffffffff00800000")),
        pkg.entry(0xFFFF, 0, flash_size, 0x92, 0x82, 0, bytes.fromhex("5052435400ffffffffffffff434f4445")),
        pkg.entry(0xFFFF, 0xC0000, 0x1000, 0x92, 0x80, 0, bytes.fromhex("4254494600ffffffffffffff4155544f")),
        pkg.entry(0xFFFF, 0xC1000, 0x1000, 0x92, 0x80, 0, "USRTRIM"),
        pkg.entry(0xFFFF, 0xC2000, 0x29000, 0x92, 0x80, 0, "USRFLASH"),
        pkg.entry(0xFFFF, 0xF4000, 0xA000, 0x92, 0x81, 1, "USR"),
    ]
    ent_blob = b"".join(ents)
    assert len(ent_blob) <= 0x120 - 32
    area[32:32 + len(ent_blob)] = ent_blob
    area[0:32] = pkg.entry(pkg.crc16(area[32:blk]), 0x02000120, blk, 0x83, 0xFF, 0, "app_area_head")
    eq_e = pkg.entry(pkg.crc16(eq), 0x40, len(eq), 0x82, 0xFF, 1, "eq_cfg_hw.bin")
    cfg_body = eq_e + eq
    cfg = pkg.entry(pkg.crc16(cfg_body), 0x20, 0x20 + len(cfg_body), 0x83, 0xFF, 1, "cfg") + cfg_body
    region = bytearray(area + cfg)
    pkg.sfc(region, 0, len(region), 0, key)
    f[0x4000:0x4000 + len(region)] = region
    flash = bytes(f)

    files = [(0, "flash.bin", flash), (100, "ota.bin", ota_bytes)]
    off, uents = 0x400, []
    for i, (typ, name, d) in enumerate(files):
        off = (off + 0xFF) & ~0xFF
        e = bytearray(0x50)
        struct.pack_into("<HHHHIII", e, 0, typ, i, pkg.crc16(d), 0, off, len(d), (len(d) + 31) & ~31)
        e[0x40:0x40 + len(name)] = name.encode()
        uents.append((e, off, d))
        off += len(d)
    total = off
    uhdr = bytearray(0x40)
    struct.pack_into("<IH", uhdr, 4, total, len(files))
    struct.pack_into("<HHH", uhdr, 10, 0x0004, 0x0200, 0)
    uhdr[16:16 + len(pkg.UFW_CHIP)] = pkg.UFW_CHIP
    lst = bytearray()
    for e, _, _ in uents:
        x = bytearray(e)
        pkg.enc(x, 0, 0x50)
        lst += x
    struct.pack_into("<H", uhdr, 2, pkg.crc16(lst))
    struct.pack_into("<H", uhdr, 0, pkg.crc16(uhdr[2:0x40]))
    pkg.enc(uhdr, 0, 0x40)
    logical = bytearray(b"\xFF" * total)
    logical[0:0x40] = uhdr
    logical[0x40:0x40 + len(lst)] = lst
    for _, o, d in uents:
        logical[o:o + len(d)] = d

    blocks = 36
    if len(product) > blocks or any((ord(c) + i + 1) & 0xFF == 0x7D for i, c in enumerate(product)):
        raise SystemExit(f"product {product!r}: invalid marker encoding for {blocks}-block .fwsc")
    raw = bytearray()
    for i in range(blocks):
        ch = product[i] if i < len(product) else None
        m = (ord(ch) + i + 1) & 0xFF if ch else 0x7D
        raw += logical[i * 0x2F:(i + 1) * 0x2F] + bytes([m])
    raw += logical[blocks * 0x2F:]
    fwsc_path.write_bytes(bytes(raw))
    print(f"package {fwsc_path}: {len(raw)} B (36-block), identity {product}, chip key {key:#06x}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Build flashable SUM-1 .fwsc for M-VAVE FM-1 or SMK-37")
    ap.add_argument("--toolchain", default=os.environ.get("JIELI_TOOLCHAIN", "/opt/jieli/toolchain"))
    ap.add_argument("--bsp", default=os.environ.get("FELUCCA_BSP", "/opt/felucca-bsp"))
    ap.add_argument("--sdk", default=os.environ.get("WL82_SDK_DIR", os.environ.get("AC79_SDK", "/opt/wl82_sdk")))
    ap.add_argument("--board", choices=("fm1", "smk37"), default="fm1")
    ap.add_argument("--model", choices=("pro", "elite", "mke"), default="elite")
    ap.add_argument("--product", default=None)
    ap.add_argument("--wifi-ssid", default=os.environ.get("S1_WIFI_SSID", ""))
    ap.add_argument("--wifi-pass", default=os.environ.get("S1_WIFI_PASS", ""))
    args = ap.parse_args()

    if args.board == "fm1":
        product = args.product or PRODUCT_ID
        out_dir = ROOT / "build" / "fm1"
        board_defs = []
        ld_name = "sum1_wl82.ld"
        slot_max = 581564
        fwsc_name = "sum1.fwsc"
    else:
        def_prod, model_def = SMK37_PRODUCTS[args.model]
        product = args.product or def_prod
        out_dir = ROOT / "build" / f"smk37-{args.model}"
        board_defs = [model_def]
        ld_name = "sum1_smk37.ld"
        slot_max = 0x97400
        fwsc_name = f"sum1-smk37-{args.model}.fwsc"

    tc, bsp, sdk = Path(args.toolchain).resolve(), Path(args.bsp).resolve(), Path(args.sdk).resolve()
    clang = tc / "pi32v2" / "bin" / "clang"
    ld = tc / "pi32v2" / "bin" / "ld"
    objcopy = tc / "common" / "bin" / "objcopy"
    objdump = tc / "common" / "bin" / "objdump"
    for p in (clang, ld, objcopy, objdump):
        if not p.exists():
            raise SystemExit(f"ERROR: Missing JieLi toolchain tool: {p}")
    for rel in ("cpu/wl82/tools/uboot.boot", "cpu/wl82/tools/cfg_tool.bin", "cpu/wl82/tools/cfg/eq_cfg_hw.bin"):
        if not (sdk / rel).exists():
            raise SystemExit(f"ERROR: Missing JieLi AC79 SDK file: {sdk / rel}")
    if not (bsp / "tools" / "fm1pkg.py").exists():
        raise SystemExit(f"ERROR: Missing felucca-bsp at {bsp}")

    out_dir.mkdir(parents=True, exist_ok=True)
    ldr_dir, app_dir = out_dir / "loader", out_dir / "app"
    ldr_dir.mkdir(parents=True, exist_ok=True)
    app_dir.mkdir(parents=True, exist_ok=True)

    cc_base = [str(clang), "-target", "pi32v2", "-Os", "-ffunction-sections", "-fdata-sections", "-fno-builtin"]
    board_inc = f"-Isrc/platform/boards/{args.board}"
    bsp_inc = [f"-I{bsp / 'chip'}", f"-I{bsp / 'boards' / 'fm1'}"]

    print(f"[1/3] Building {args.board.upper()} M-UPGRADE OTA loader (ota.bin)...")
    run([str(clang), "-target", "pi32v2", "-c", str(bsp / "loader" / "crt0_ldr.S"), "-o", str(ldr_dir / "crt0_ldr.o")])
    if args.board == "fm1":
        run([*cc_base, "-Wall", "-Wno-unused-function", *bsp_inc,
             "-c", str(bsp / "loader" / "loader.c"), "-o", str(ldr_dir / "loader.o")])
    else:
        run([*cc_base, "-Wall", "-Wno-unused-function", *board_defs,
             board_inc, f"-I{bsp / 'loader'}", "-Isrc", *bsp_inc, "-include", "s1_board_cfg.h",
             "-c", str(ROOT / "src" / "platform" / "boards" / "smk37" / "smk37_loader.c"),
             "-o", str(ldr_dir / "loader.o")])
    ldr_elf = ldr_dir / "loader.elf"
    run([str(ld), "--gc-sections", "-e", "_start", "-T", str(bsp / "loader" / "loader.ld"),
         str(ldr_dir / "crt0_ldr.o"), str(ldr_dir / "loader.o"), "-o", str(ldr_elf)])
    ldr_bin = ldr_dir / "loader.bin"
    run([str(objcopy), "-O", "binary", "-j", ".text", str(ldr_elf), str(ldr_bin)])
    ota_path = out_dir / "ota.bin"
    ota_path.write_bytes(wrap_ota_loader(ldr_bin.read_bytes()))
    print(f"      ota.bin: {ota_path.stat().st_size} bytes")

    version = detect_version()
    print(f"[2/3] Compiling SUM-1 {product} firmware v{version} (sum1.bin)...")
    asm_objs = []
    asm_defs = ["-DFM1_CPU1=1", "-DFM1_CPU1_FALLBACK=1", "-DFM1_CPU1_USTACK_BYTES=3072"]
    for name in ("crt0.S", "fm1_vec.S", "fm1_isr.S", "fm1_cpu1.S"):
        obj = app_dir / f"{Path(name).stem}.o"
        run([str(clang), "-target", "pi32v2", *asm_defs, "-c", str(bsp / "chip" / name), "-o", str(obj)])
        asm_objs.append(str(obj))

    # Provide ble_rf_tables.h expected by felucca-bsp's fm1_ble_rf.h
    rf_tbl_src = bsp / "chip" / "ble_rf_tables_v15.h"
    if rf_tbl_src.exists():
        shutil.copy2(rf_tbl_src, app_dir / "ble_rf_tables.h")

    c_flags = [
        *cc_base, "-std=c11", "-Wall", "-Wno-unused-function",
        "-DFM1_TARGET_FM1_BAREMETAL=1",
        "-DFM1_CPU1=1",
        "-DFM1_CPU1_FALLBACK=1",
        "-DFM1_CPU1_USTACK_BYTES=3072",
        "-DS1_NO_WIFI_OTA=1",
        f'-DS1_VERSION="{version}"',
        f'-DFELUCCA_ID="{product}"',
        *board_defs,
        f"-I{app_dir}",
        board_inc,
        "-Isrc/platform/wl82/freestanding",
        "-Isrc/platform/wl82/wifi",
        "-Isrc/platform/wl82/ble",
        "-Isrc",
        *bsp_inc,
        "-include", "s1_board_cfg.h",
    ]
    if args.wifi_ssid:
        c_flags.append(f'-DS1_WIFI_SSID="{args.wifi_ssid}"')
        c_flags.append(f'-DS1_WIFI_PASS="{args.wifi_pass}"')
    c_objs = []
    for rel in C_SRCS:
        obj = app_dir / (rel.replace("/", "_") + ".o")
        extra = ["-Oz"] if rel in COLD_OZ_SRCS else []
        run([*c_flags, *extra, "-c", str(ROOT / rel), "-o", str(obj)])
        c_objs.append(str(obj))

    app_elf = app_dir / "sum1.elf"
    link_elf(ld, c_flags, app_dir, asm_objs, c_objs, tc, app_elf, ld_name)

    text_bin, data_bin, rt_bin = app_dir / "text.bin", app_dir / "data.bin", app_dir / "rt.bin"
    run([str(objcopy), "-O", "binary", "-j", ".text", str(app_elf), str(text_bin)])
    run([str(objcopy), "-O", "binary", "-j", ".data", str(app_elf), str(data_bin)])
    run([str(objcopy), "-O", "binary", "-j", ".ram_text", str(app_elf), str(rt_bin)])

    syms = run([str(objdump), "-t", str(app_elf)])

    def sym_addr(name):
        m = re.search(rf"^([0-9a-f]+)\s+.*\s{name}$", syms, re.M)
        if not m:
            raise SystemExit(f"ERROR: Symbol {name} missing in sum1.elf")
        return int(m.group(1), 16)

    if sym_addr("_start") != APP_XIP:
        raise SystemExit(f"ERROR: _start != {APP_XIP:#x}")
    bss_end = sym_addr("_bss_end")
    guard0 = sym_addr("_guard0")
    if bss_end > guard0:
        raise SystemExit(f"ERROR: .bss ends at {bss_end:#x}, past _guard0 ({guard0:#x})")
    print(f"      .bss end: {bss_end:#x} (OK < {guard0:#x}, {(guard0 - bss_end) / 1024:.1f} KiB free)")
    rt_size = rt_bin.stat().st_size
    if rt_size > 0x6000:
        raise SystemExit(f"ERROR: .ram_text size {rt_size} B exceeds 24,576 B RAMTEXT limit")
    print(f"      .ram_text: {rt_size} / 24576 bytes")
    if "-DS1_NO_WIFI_OTA=1" not in c_flags:
        verify_ota_commit_no_xip(objdump, app_elf, syms)

    img = bytearray(text_bin.read_bytes())
    for at, part in sorted([(sym_addr("_rt_load"), rt_bin.read_bytes()), (sym_addr("_data_load"), data_bin.read_bytes())]):
        if part:
            off = at - APP_XIP
            if off < len(img):
                raise SystemExit(f"ERROR: Section overlap at {at:#x}")
            img += b"\xff" * (off - len(img)) + part
    img += b"\xff" * (-len(img) % 4)
    if len(img) > slot_max:
        raise SystemExit(f"ERROR: sum1.bin ({len(img)} B) exceeds {args.board} slot max ({slot_max} B)")
    app_bin = out_dir / "sum1.bin"
    app_bin.write_bytes(img)
    print(f"      sum1.bin: {len(img)} bytes (slot max {slot_max:,} B)")
    if args.board == "smk37" and "-DS1_NO_WIFI_OTA=1" not in c_flags:
        ota_max = 65 * 4096 - 0x120
        ota_sec = (len(img) + 0x120 + 4095) // 4096
        print(f"      SMK-37 Wi-Fi OTA: {ota_sec}/65 sectors ({ota_max - len(img):+} B headroom)")

    print(f"[3/3] Packaging flashable {fwsc_name}...")
    fwsc = out_dir / fwsc_name
    if args.board == "fm1":
        print(run([sys.executable, str(bsp / "tools" / "fm1pkg.py"), str(app_bin), str(ota_path), str(fwsc),
                   "--product", product, "--key", CHIP_KEY, "--sdk", str(sdk)]).strip())
    else:
        pack_smk37_fwsc(bsp, sdk, bytes(img), ota_path.read_bytes(), fwsc, product, int(CHIP_KEY, 0))

    for src_f, dst in [
        (bsp / "tools" / "fm1_install.py", "fm1_install.py"),
        (bsp / "LICENSES" / "Apache-2.0.txt", "LICENSE-AC79-SDK-Apache-2.0.txt"),
        (bsp / "LICENSE", "LICENSE-felucca-bsp-MPL-2.0.txt"),
        (bsp / "NOTICE", "NOTICE-felucca-bsp.txt"),
    ]:
        if src_f.exists():
            shutil.copy2(src_f, out_dir / dst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
