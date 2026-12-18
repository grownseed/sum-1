#!/usr/bin/env python3
"""
Packs the SUM-1 Browser-Based "Sister" (BBS) web app + end-user guide (docs/USER_GUIDE.md)
into a single self-contained gzipped HTML file (build/bbs.html.gz) and generates a
C byte-array header (src/net/bbs_assets.h) for FM-1 XIP SPI flash HTTP serving.
"""
import argparse
import gzip
import hashlib
import html as html_lib
import json
import os
import re
import shutil
import subprocess
import sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BBS_DIR = os.path.join(ROOT, "bbs")
SRC_DIR = os.path.join(BBS_DIR, "src")
DOCS_MD = os.path.join(ROOT, "docs", "USER_GUIDE.md")
SITE_DIR = os.path.join(ROOT, "site")
OUT_GZ = os.path.join(ROOT, "build", "bbs.html.gz")
OUT_HTML = os.path.join(ROOT, "build", "bbs.html")
OUT_H = os.path.join(ROOT, "src", "net", "bbs_assets.h")

MODULES = [
    "protocol.js",
    "io.js",
    "lcd.js",
    "app.js",
]


def render_inline_md(text: str) -> str:
    s = html_lib.escape(text, quote=False)
    s = re.sub(r"`([^`]+)`", r"<code>\1</code>", s)
    s = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", s)
    s = re.sub(r"\*([^*]+)\*", r"<em>\1</em>", s)
    return s


def markdown_to_sections_html(md: str) -> str:
    """Convert docs/USER_GUIDE.md into searchable <section> HTML blocks."""
    lines = md.splitlines()
    out = ["<section>"]
    in_ul = False
    in_ol = False
    in_table = False

    def close_blocks():
        nonlocal in_ul, in_ol, in_table
        if in_ul:
            out.append("</ul>")
            in_ul = False
        if in_ol:
            out.append("</ol>")
            in_ol = False
        if in_table:
            out.append("</tbody></table>")
            in_table = False

    i = 0
    while i < len(lines):
        s = lines[i].strip()
        if not s:
            close_blocks()
            i += 1
            continue
        if s == "---":
            close_blocks()
            out.append("<hr>")
            i += 1
            continue
        if s.startswith("## "):
            close_blocks()
            out.append("</section><section>")
            out.append(f"<h2>{render_inline_md(s[3:])}</h2>")
            i += 1
            continue
        if s.startswith("# "):
            close_blocks()
            out.append(f"<h1>{render_inline_md(s[2:])}</h1>")
            i += 1
            continue
        if s.startswith("### "):
            close_blocks()
            out.append(f"<h3>{render_inline_md(s[4:])}</h3>")
            i += 1
            continue
        if s.startswith("|") and s.endswith("|"):
            cells = [c.strip() for c in s.strip("|").split("|")]
            if not in_table:
                close_blocks()
                out.append(
                    "<table><thead><tr>"
                    + "".join(f"<th>{render_inline_md(c)}</th>" for c in cells)
                    + "</tr></thead><tbody>"
                )
                in_table = True
                if i + 1 < len(lines) and re.match(r"^\|\s*:?-+", lines[i + 1].strip()):
                    i += 1
            else:
                out.append("<tr>" + "".join(f"<td>{render_inline_md(c)}</td>" for c in cells) + "</tr>")
            i += 1
            continue
        m_ol = re.match(r"^\d+\.\s+(.*)$", s)
        if m_ol:
            if in_ul or in_table:
                close_blocks()
            if not in_ol:
                out.append("<ol>")
                in_ol = True
            out.append(f"<li>{render_inline_md(m_ol.group(1))}</li>")
            i += 1
            continue
        if s.startswith("* ") or s.startswith("- "):
            if in_ol or in_table:
                close_blocks()
            if not in_ul:
                out.append("<ul>")
                in_ul = True
            out.append(f"<li>{render_inline_md(s[2:])}</li>")
            i += 1
            continue

        close_blocks()
        out.append(f"<p>{render_inline_md(s)}</p>")
        i += 1

    close_blocks()
    out.append("</section>")
    return "".join(out)


def strip_module_syntax(src: str) -> str:
    lines = []
    for line in src.splitlines():
        if line.strip().startswith("//"):
            continue
        lines.append(line)
    src = "\n".join(lines)
    src = re.sub(r"^\s*import\s+[\s\S]*?from\s+['\"][^'\"]+['\"];?\s*$", "", src, flags=re.MULTILINE)
    src = re.sub(r"^\s*export\s+", "", src, flags=re.MULTILINE)
    return src


def strip_inline_js_comments(line: str) -> str:
    """Safely strip trailing // comments without touching strings or regex/URLs."""
    in_q = None
    esc = False
    i = 0
    n = len(line)
    while i < n:
        ch = line[i]
        if esc:
            esc = False
            i += 1
            continue
        if in_q:
            if ch == "\\":
                esc = True
            elif ch == in_q:
                in_q = None
            i += 1
            continue
        if ch in ("'", '"', "`"):
            in_q = ch
            i += 1
            continue
        if ch == "/" and i + 1 < n and line[i + 1] == "/":
            if i == 0 or line[i - 1] in " \t;})],":
                return line[:i].rstrip()
        i += 1
    return line


def minify_js_line(line: str) -> str:
    if re.search(r"[=(,\[!?:&|]\s*/[^/*]", line):
        return line
    out = []
    in_q = None
    esc = False
    i = 0
    n = len(line)
    while i < n:
        ch = line[i]
        if in_q:
            out.append(ch)
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == in_q:
                in_q = None
            i += 1
            continue
        if ch in ("'", '"', "`"):
            in_q = ch
            out.append(ch)
            i += 1
            continue
        if ch in (" ", "\t"):
            while i < n and line[i] in (" ", "\t"):
                i += 1
            prev = out[-1] if out else ""
            nxt = line[i] if i < n else ""
            if prev and nxt and (prev.isalnum() or prev in "_$") and (nxt.isalnum() or nxt in "_$"):
                out.append(" ")
            elif prev in ("+", "-") and nxt == prev:
                out.append(" ")
            elif prev == "/" or nxt == "/":
                out.append(" ")
            continue
        if ch == "0" and i + 2 < n and line[i + 1] == "." and line[i + 2].isdigit():
            prev = out[-1] if out else ""
            if not (prev.isalnum() or prev in "_$."):
                i += 1
                continue
        out.append(ch)
        i += 1
    return "".join(out)


def minify_js(src: str) -> str:
    out = []
    buf = ""
    in_tmpl = False
    for raw_line in src.splitlines():
        if in_tmpl:
            out.append(raw_line)
            esc = False
            for ch in raw_line:
                if esc:
                    esc = False
                elif ch == "\\":
                    esc = True
                elif ch == "`":
                    in_tmpl = not in_tmpl
            continue
        s = strip_inline_js_comments(raw_line.strip()).strip()
        if not s:
            continue
        opens_tmpl = False
        q = None
        esc = False
        for ch in s:
            if q:
                if esc:
                    esc = False
                elif ch == "\\":
                    esc = True
                elif ch == q:
                    q = None
            elif ch in ("'", '"', "`"):
                q = ch
        if q == "`":
            opens_tmpl = True
        if opens_tmpl:
            if buf:
                out.append(buf)
                buf = ""
            out.append(s)
            in_tmpl = True
        else:
            ml = minify_js_line(s)
            if buf and buf[-1] in ";{},([" and "`" not in buf and "`" not in ml and not ml.startswith(("//", "/*")):
                buf += ml
            else:
                if buf:
                    out.append(buf)
                buf = ml
    if buf:
        out.append(buf)
    return "\n".join(out)


def mangle_bundle_js(js: str) -> str:
    """Zero-dependency scope-safe identifier mangler for the IIFE bundle."""
    decls = set(re.findall(r"\b(?:function|class|const|let|var)\s+([A-Za-z_][A-Za-z0-9_]{3,})\b", js))
    prop_names = set(re.findall(r"\.\s*([A-Za-z_][A-Za-z0-9_]*)", js))
    key_names = set(re.findall(r"(?<![A-Za-z0-9_$])([A-Za-z_][A-Za-z0-9_]*)\s*:(?!:)", js))
    short_obj = set(re.findall(r"[{,]\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?=[,}=])", js))
    str_words = set()
    for m in re.finditer(r"(['\"`])(?:\\.|(?!\1).)*\1", js):
        str_words.update(re.findall(r"\b[A-Za-z_][A-Za-z0-9_]{3,}\b", m.group(0)))

    keep = {
        "Math", "Date", "JSON", "Array", "Object", "Number", "String", "Boolean",
        "Uint8Array", "Uint16Array", "Uint32Array", "Int8Array", "Int16Array", "Float32Array",
        "DataView", "ArrayBuffer", "Promise", "Map", "Set", "RegExp", "Error", "URL",
        "WebSocket", "Blob", "TextEncoder", "TextDecoder",
        "window", "document", "navigator", "location", "performance",
        "console", "requestAnimationFrame", "setTimeout", "clearTimeout",
        "true", "false", "null", "undefined",
    }
    safe_vars = {
        d for d in decls
        if d not in keep and d not in prop_names and d not in key_names
        and d not in short_obj and d not in str_words
    }

    counts = Counter(re.findall(r"\b[A-Za-z_][A-Za-z0-9_]+\b", js))
    cands = sorted(safe_vars, key=lambda k: (-counts[k] * len(k), k))
    used = set(counts.keys())
    alnum = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"

    def gen_names():
        for p in ("_", "$"):
            for ch in alnum:
                nm = p + ch
                if nm not in used:
                    yield nm
        for p in ("_", "$"):
            for a1 in alnum[:52]:
                for a2 in alnum:
                    nm = p + a1 + a2
                    if nm not in used:
                        yield nm

    g = gen_names()
    mp = {k: next(g) for k in cands}

    out = []
    i = 0
    n = len(js)
    q = None
    esc = False
    tmpl_stack = []
    while i < n:
        ch = js[i]
        if q:
            out.append(ch)
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif q == "`" and ch == "$" and i + 1 < n and js[i + 1] == "{":
                out.append("{")
                i += 2
                q = None
                tmpl_stack.append(1)
                continue
            elif ch == q:
                q = None
            i += 1
            continue
        if tmpl_stack:
            if ch == "{":
                tmpl_stack[-1] += 1
                out.append(ch)
                i += 1
                continue
            if ch == "}":
                tmpl_stack[-1] -= 1
                out.append(ch)
                i += 1
                if tmpl_stack[-1] == 0:
                    tmpl_stack.pop()
                    q = "`"
                continue
        if ch in ("'", '"', "`"):
            q = ch
            out.append(ch)
            i += 1
            continue
        if ch == "/" and i + 1 < n and js[i + 1] not in "/*":
            prev_ns = ""
            for k in range(len(out) - 1, -1, -1):
                s2 = out[k].rstrip()
                if s2:
                    prev_ns = s2[-1]
                    break
            if prev_ns in "=(,[!&|?:;{}\n":
                out.append(ch)
                i += 1
                in_cc = False
                while i < n:
                    rc = js[i]
                    out.append(rc)
                    i += 1
                    if rc == "\\" and i < n:
                        out.append(js[i])
                        i += 1
                        continue
                    if rc == "[":
                        in_cc = True
                    elif rc == "]":
                        in_cc = False
                    elif rc == "/" and not in_cc:
                        break
                continue
        if ch.isalpha() or ch in "_$":
            j = i + 1
            while j < n and (js[j].isalnum() or js[j] in "_$"):
                j += 1
            tok = js[i:j]
            out.append(mp.get(tok, tok))
            i = j
            continue
        out.append(ch)
        i += 1

    return "".join(out)


def optimize_bundle_js(js: str) -> tuple[str, str]:
    esbuild = shutil.which("esbuild")
    if esbuild:
        p = subprocess.run(
            [esbuild, "--loader=js", "--minify", "--target=es2020"],
            input=js.encode("utf-8"),
            capture_output=True,
        )
        if p.returncode == 0 and p.stdout:
            return p.stdout.decode("utf-8").strip(), "esbuild"
    return mangle_bundle_js(js), "builtin"


def minify_html_chrome(html: str) -> str:
    html = re.sub(r"<!--(?!BBS_USER_GUIDE_HTML)[\s\S]*?-->", "", html)

    def min_css(m):
        c = re.sub(r"/\*[\s\S]*?\*/", "", m.group(1))
        c = re.sub(r"\s*([{}:;,>+~])\s*", r"\1", c)
        c = re.sub(r"\s+", " ", c)
        return "<style>" + c.strip() + "</style>"

    html = re.sub(r"<style>([\s\S]*?)</style>", min_css, html)
    html = "\n".join(line.strip() for line in html.splitlines() if line.strip())
    html = re.sub(r">\s+<", "><", html)
    return html


def detect_version(override: str = "") -> str:
    if override:
        val = override.strip().lstrip("v")
        if re.match(r"^[0-9A-Za-z._-]{1,12}$", val):
            return val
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
            cwd=ROOT, stderr=subprocess.DEVNULL, text=True,
        ).strip()
        if out.startswith("v"):
            out = out[1:]
        if re.match(r"^[0-9A-Za-z._-]{1,12}$", out):
            return out
    except Exception:
        pass
    latest_json = os.path.join(SITE_DIR, "firmware", "latest.json")
    if os.path.isfile(latest_json):
        try:
            with open(latest_json, "r", encoding="utf-8") as f:
                ver = str(json.load(f).get("version", "")).strip().lstrip("v")
            if re.match(r"^[0-9A-Za-z._-]{1,12}$", ver):
                return ver
        except Exception:
            pass
    return "0.4.0"


HOSTED_HEAD_TAGS = (
    '<link rel="canonical" href="https://sum-1.io/bbs/">'
    '<link rel="manifest" href="./manifest.webmanifest">'
    '<meta name="theme-color" content="#060a0e">'
    '<meta name="apple-mobile-web-app-capable" content="yes">'
    '<meta name="apple-mobile-web-app-title" content="SUM-1 BBS">'
    '<link rel="apple-touch-icon" href="./icon-192.png">'
)

HOSTED_SW_SCRIPT = (
    "<script>if('serviceWorker'in navigator&&location.protocol==='https:')"
    "navigator.serviceWorker.register('./sw.js').catch(()=>{});</script>"
)

COMPACT_GUIDE_MD = """# SUM-1 Quick Reference

Full manual: `https://sum-1.io/docs.html` · Hosted BBS (BLE / USB WebMIDI): `https://sum-1.io/bbs/`

## Scopes & Controls
- **Scopes (`MST` / `CH1–CH4`):** Hold FM-1 black keys 1–4 (or SMK-37 blue pads 9–12) to peek, tap to lock, tap again or press **HOME** (`PATCH`) for **Master**.
- **FM-1 Keys & Knobs:** Black 5–8 = direct `CH1–CH4` mutes; Black 9–10 = Quick Mix Scenes 1–2 (hold save, tap recall, `REC`+tap clear); White 1–16 = FX focus (re-tap unselects, hold resets). **K1–K4** = Levels (`ENV`), FX (`FX`), setup (`EDIT`), or Vocoder (`LFO`). `SELECT` = channel/Master vol, `ALGORITHM` = pan/balance, `MASTER` = 3.5 mm output, `PRESETS` = BPM, `ARP` = tap tempo / hold clock play-stop, `OCT-` = FX bypass, `OCT+` = Master fade, `GLO` = Settings → USB Tech → Home, `SAVE` = save to flash.
- **SMK-37:** `K1` = Master, `K2` = `SELECT`, `K3` = `ALGORITHM`, `K4` = `PRESETS`, `K5–K8` = `K1–K4`; `FADER BANK` cycles `LVL`/`PAN`/`ECH`/`RVB`; Top pads 1–8 = FX (`<`/`>` pages), 9–12 = `CH1–4` (`PATCH`+9/10 = Scenes 1–2), 13–16 = `CH1–4` mute; 37 velocity keys play `SEQ` MIDI on `MIXER`/`SEQ`; Pitch/Mod wheels scrub FX or send Pitch/Mod; Pedal = CC#64 / Vocoder Hold.

## 16 Effects (White Keys F3–G5)
| Key | Tag | Effect | K1..K4 | Notes |
| --- | --- | --- | --- | --- |
| F3 | **LP** | LPF | `AMT RES DRV MIX` | Low-pass filter |
| G3 | **HP** | HPF | `AMT SLP AIR MIX` | High-pass filter |
| A3 | **CR** | CRUSH | `AMT BIT DEC TON` | Bit/rate crush |
| B3 | **DR** | DRIVE | `AMT TON ASY MIX` | Overdrive |
| C4 | **GT** | GATE | `AMT DIV DTY SMH` | Tempo gate |
| D4 | **TR** | TREM | `AMT DIV PAN SHP` | Tremolo / auto-pan |
| E4 | **MN** | MONO | `AMT BAS BAL SID` | Stereo width |
| F4 | **KL** | KILL | `AMT MOD FRQ MIX` | Band kill |
| G4 | **EC** | ECHO | `SND DIV FBK TON` | Tempo dub echo |
| A4 | **RV** | REVERB | `SND DEC DMP PRE` | Stereo reverb |
| B4 | **CP** | COMP | `AMT THR PMP MUP` | Compressor / pump |
| C5 | **PH** | PHASER | `AMT RAT FBK CLR` | 4-stage phaser |
| D5 | **ST** | STUT | `AMT DIV PIT DEC` | Beat stutter |
| E5 | **TN** | TUNE | `MIX SPD HUM FLX` | CH only; 0% = chromatic tuner |
| F5 | **CH** | CHOIR | `MIX VOI SPR MOD` | CH only; 4-voice harmony |
| G5 | **FB** | ANTI-FB | `AMT GAT SHF HPF` | CH only; Anti-Feedback |

## EDIT, Vocoder (`LFO`) & USB-MIDI (`SEQ`)
- **EQ (`F♯5` / `KNOB BANK`):** Direct 3-band EQ (`LO`/`MD`/`FQ`/`HI`) for active scope (`MST`/`CH1–4`). Re-tap exits; hold resets flat.
- **EDIT:** Master = `1/2 KEY` (`RT`/`SC`/`LIM`/`OUT`), `2/2 DUCK`; Channel = `1/2 KEY` (`LNK`/`RT`/`SC`/`RNG`), `2/2 IN` (`PRE`/`IN`/`PHS`/`LC`). Hold resets page.
- **Vocoder (`LFO`):** 12-band polyphonic vocoder (`CAR`/`FMT`/`REL`/`CH`, `OCT-/+`, `SELECT` mix, Hold = rightmost black key or pedal).
- **SEQ (USB-MIDI):** 4 hub targets (`P1–P4`), `SEL` cycle / hold Layer All, `PLAY` Hold, `FX` banks (`1–3` CC + `4/4 MULTI`), `REC` Panic, `EDIT` (`1/2 ROUT` CH/Vel/Map/Clk, `2/2 MAP` CC#).

## BLE/USB-Device MIDI & 3-Way MIDI CLK
- **MIDI Out:** `SEQ` notes, CCs, wheels, CC#64, PC, and clock mirror to BLE-MIDI (`SUM-1 XXXX`) and USB-Device MIDI (BBS SysEx auto-mutes unless BBS connects).
- **Ch 1–15 In:** Bridges to matching hub port(s) (`P1–P4`) + TRS Out, or plays Vocoder if no hub synth matches.
- **Ch 16 In (Remote):** Notes + CC#64 = Vocoder; `PC 0/1` = Scenes 1–2; `CC 20–23` = CH1–4 Vol, `24–27` = Pan, `28–31` = Mute, `102–105` = Solo, `106–109` = FX Bypass; `CC 7/10/11/12/14/15` = Master Vol/Pan/Trim/Bypass/Mute/Fade; `CC 9` = Tap Tempo.
- **GLO → MIDI CLK:** `MASTER (TX)` (default 24 PPQN out), `EXT SYNC` (lock to BLE/USB-Device clock), or `OFF`.

## Connectivity & GLO
- **Direct HTTP (WS):** SoftAP `SUM-1` / `SUM1DEBUG` (`http://192.168.4.1`), STA (`http://sum1.local`), or USB-C NCM (`http://192.168.8.1`).
- **BLE-MIDI & USB WebMIDI:** Use HTTPS PWA at `https://sum-1.io/bbs/` (install once for offline use).
- **Views (`L`):** Switch **BBS** / **Both** / **LCD** (live hardware screen mirror with `AUTO` following, `Full`, `Clean`, or `?view=lcd&clean=1&bg=0`).
- **GLO:** `USB ROLE` (`AUTO`/`HOST`/`DEVICE`), `USB POLL` (`BULK-EMU`/`ISO`), `USB RESCAN`, `WIFI`, `BLE MIDI` (saved), `DAC OUT`, `MIDI CLK`.
"""


def build_packed_html(version: str, hosted: bool = False) -> tuple[str, str]:
    with open(os.path.join(BBS_DIR, "index.html"), "r", encoding="utf-8") as f:
        html = minify_html_chrome(f.read())
    html = re.sub(r"((?:SUM-1 Browser-Based Sister|BBS)\s*·\s*)v[0-9A-Za-z._-]+", rf"\1v{version}", html, count=1)

    if hosted and os.path.exists(DOCS_MD):
        with open(DOCS_MD, "r", encoding="utf-8") as f:
            docs_html = markdown_to_sections_html(f.read())
    else:
        docs_html = markdown_to_sections_html(COMPACT_GUIDE_MD)
    html = html.replace("<!--BBS_USER_GUIDE_HTML-->", docs_html)

    bundled_parts = ["(function(){'use strict';"]
    for mod in MODULES:
        with open(os.path.join(SRC_DIR, mod), "r", encoding="utf-8") as f:
            raw = f.read()
        bundled_parts.append(minify_js(strip_module_syntax(raw)))
    bundled_parts.append("})();")
    bundle_js, minifier_used = optimize_bundle_js("\n".join(bundled_parts))

    tag = '<script type="module" src="./src/app.js"></script>'
    if tag not in html:
        raise RuntimeError("Could not find app.js script tag in bbs/index.html")
    packed_html = html.replace(tag, f"<script>\n{bundle_js}\n</script>")

    if hosted:
        packed_html = packed_html.replace("</head>", f"{HOSTED_HEAD_TAGS}</head>", 1)
        packed_html = packed_html.replace("</body>", f"{HOSTED_SW_SCRIPT}</body>", 1)

    return packed_html, minifier_used


def _render_pwa_icons(bbs_site_dir: str) -> None:
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        return

    base_size = 2048
    s = base_size / 120.0
    img = Image.new("RGBA", (base_size, base_size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    draw.rounded_rectangle((0, 0, base_size - 1, base_size - 1), radius=round(22 * s), fill=(8, 12, 16, 255))

    def to_px(x: float, y: float) -> tuple[float, float]:
        gx = 60.0 + (x - 1628.01) * 0.2876
        gy = 60.0 + (y - 982.585) * 0.2876
        return (gx * s, gy * s)

    # #7a02fc horizontal bar
    bar_tl = to_px(1475.01, 964.0)
    bar_br = to_px(1781.01, 1009.26)
    draw.rectangle((bar_tl[0], bar_tl[1], bar_br[0], bar_br[1]), fill=(122, 2, 252, 255))

    # Halo cutout around the '1' glyph
    halo_pad = 11.0 * 0.2876 * s
    one_pts = [
        (1580.75, 1135.36),
        (1676.77, 1135.36),
        (1676.77, 829.81),
        (1504.72, 829.81),
        (1504.72, 908.743),
        (1580.75, 908.743),
    ]
    halo_top = to_px(1504.72, 829.81)
    halo_mid = to_px(1580.75, 908.743)
    halo_bot = to_px(1676.77, 1135.36)
    draw.rounded_rectangle(
        (halo_top[0] - halo_pad, halo_top[1] - halo_pad, halo_bot[0] + halo_pad, halo_mid[1] + halo_pad),
        radius=halo_pad * 0.6,
        fill=(8, 12, 16, 255),
    )
    draw.rounded_rectangle(
        (halo_mid[0] - halo_pad, halo_top[1] - halo_pad, halo_bot[0] + halo_pad, halo_bot[1] + halo_pad),
        radius=halo_pad * 0.6,
        fill=(8, 12, 16, 255),
    )

    # Vertical gradient fill (#ffb400 -> #7800ff) masked to the '1' polygon
    grad = Image.new("RGBA", (base_size, base_size), (0, 0, 0, 0))
    gdraw = ImageDraw.Draw(grad)
    y0 = to_px(1580.75, 829.81)[1]
    y1 = to_px(1580.75, 1135.36)[1]
    span = max(1.0, y1 - y0)
    for py in range(int(y0), int(y1) + 1):
        t = max(0.0, min(1.0, (py - y0) / span))
        r = round(255 + (120 - 255) * t)
        g = round(180 + (0 - 180) * t)
        b = round(0 + (255 - 0) * t)
        gdraw.line((0, py, base_size, py), fill=(r, g, b, 255))

    mask = Image.new("L", (base_size, base_size), 0)
    ImageDraw.Draw(mask).polygon([to_px(x, y) for x, y in one_pts], fill=255)
    img.paste(grad, (0, 0), mask)

    for sz in (192, 512):
        resized = img.resize((sz, sz), Image.Resampling.LANCZOS)
        resized.save(os.path.join(bbs_site_dir, f"icon-{sz}.png"), "PNG", optimize=True)


def write_site_bbs(version: str, site_dir: str | None = None) -> dict:
    target_site = site_dir or SITE_DIR
    bbs_site_dir = os.path.join(target_site, "bbs")
    os.makedirs(bbs_site_dir, exist_ok=True)

    packed_html, minifier_used = build_packed_html(version, hosted=True)
    html_bytes = packed_html.encode("utf-8")
    with open(os.path.join(bbs_site_dir, "index.html"), "wb") as f:
        f.write(html_bytes)

    src_icon = os.path.join(ROOT, "docs", "assets", "sum1-icon.svg")
    if os.path.isfile(src_icon):
        shutil.copyfile(src_icon, os.path.join(bbs_site_dir, "icon.svg"))
    _render_pwa_icons(bbs_site_dir)

    manifest = {
        "name": "SUM-1 Browser-Based Sister (BBS)",
        "short_name": "SUM-1 BBS",
        "description": "4-channel USB audio mixer & MIDI controller companion for M-VAVE FM-1 and SMK-37 (BLE-MIDI & USB WebMIDI).",
        "start_url": "./",
        "scope": "./",
        "display": "standalone",
        "background_color": "#060a0e",
        "theme_color": "#060a0e",
        "icons": [
            {"src": "./icon.svg", "sizes": "any", "type": "image/svg+xml"},
            {"src": "./icon-192.png", "sizes": "192x192", "type": "image/png", "purpose": "any maskable"},
            {"src": "./icon-512.png", "sizes": "512x512", "type": "image/png", "purpose": "any maskable"},
        ],
    }
    with open(os.path.join(bbs_site_dir, "manifest.webmanifest"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")

    hash8 = hashlib.sha256(html_bytes).hexdigest()[:8]
    cache_name = f"sum1-bbs-v{version}-{hash8}"
    sw_js = (
        f"const CACHE_NAME = '{cache_name}';\n"
        "const ASSETS = ['./', './index.html', './manifest.webmanifest', './icon.svg', './icon-192.png', './icon-512.png'];\n\n"
        "self.addEventListener('install', (event) => {\n"
        "  event.waitUntil(caches.open(CACHE_NAME).then((cache) => cache.addAll(ASSETS)).then(() => self.skipWaiting()));\n"
        "});\n\n"
        "self.addEventListener('activate', (event) => {\n"
        "  event.waitUntil(\n"
        "    caches.keys().then((keys) => Promise.all(\n"
        "      keys.filter((k) => k.startsWith('sum1-bbs-') && k !== CACHE_NAME).map((k) => caches.delete(k))\n"
        "    )).then(() => self.clients.claim())\n"
        "  );\n"
        "});\n\n"
        "self.addEventListener('fetch', (event) => {\n"
        "  const req = event.request;\n"
        "  if (req.method !== 'GET') return;\n"
        "  const url = new URL(req.url);\n"
        "  if (url.origin !== self.location.origin || !url.href.startsWith(self.registration.scope)) return;\n"
        "  event.respondWith(\n"
        "    fetch(req).then((res) => {\n"
        "      if (res && res.ok) {\n"
        "        const copy = res.clone();\n"
        "        caches.open(CACHE_NAME).then((cache) => cache.put(req, copy));\n"
        "      }\n"
        "      return res;\n"
        "    }).catch(async () => {\n"
        "      const cached = await caches.match(req, { ignoreSearch: true });\n"
        "      if (cached) return cached;\n"
        "      if (req.mode === 'navigate') return caches.match('./index.html');\n"
        "      throw new Error('Offline and not cached');\n"
        "    })\n"
        "  );\n"
        "});\n"
    )
    with open(os.path.join(bbs_site_dir, "sw.js"), "w", encoding="utf-8") as f:
        f.write(sw_js)

    print(f"Wrote hosted BBS PWA ({minifier_used}): {os.path.relpath(bbs_site_dir, ROOT)}/index.html ({len(html_bytes)} B, cache={cache_name})")
    return {"bytes": len(html_bytes), "cache": cache_name, "minifier": minifier_used}


def write_firmware_bbs(version: str) -> int:
    packed_html, minifier_used = build_packed_html(version, hosted=False)

    os.makedirs(os.path.dirname(OUT_GZ), exist_ok=True)
    os.makedirs(os.path.dirname(OUT_H), exist_ok=True)

    raw_bytes = packed_html.encode("utf-8")
    with open(OUT_HTML, "wb") as f:
        f.write(raw_bytes)

    gz_bytes = gzip.compress(raw_bytes, compresslevel=9, mtime=0)
    gz_bytes = gz_bytes[:9] + b"\xff" + gz_bytes[10:]
    with open(OUT_GZ, "wb") as f:
        f.write(gz_bytes)

    hex_lines = []
    for i in range(0, len(gz_bytes), 16):
        chunk = gz_bytes[i:i+16]
        hex_lines.append("    " + ", ".join(f"0x{b:02X}u" for b in chunk) + ",")

    header = (
        "#ifndef SUM1_BBS_ASSETS_H\n"
        "#define SUM1_BBS_ASSETS_H\n\n"
        "#include <stdint.h>\n"
        "#include <stddef.h>\n\n"
        f"/* Auto-generated from bbs/ + docs/USER_GUIDE.md ({len(raw_bytes)} B raw -> {len(gz_bytes)} B gzip) */\n"
        f"static const size_t g_bbs_html_gz_len = {len(gz_bytes)}u;\n"
        "static const uint8_t g_bbs_html_gz[] = {\n"
        + "\n".join(hex_lines)
        + "\n};\n\n"
        "#endif /* SUM1_BBS_ASSETS_H */\n"
    )
    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write(header)

    print(f"Packed BBS (+User Guide, {minifier_used}): {len(raw_bytes)} B raw -> {len(gz_bytes)} B gzipped ({len(gz_bytes)/1024:.1f} kB)")
    if len(gz_bytes) > 64 * 1024:
        print("ERROR: Gzipped BBS exceeds 64 kB target!", file=sys.stderr)
        return 1
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Pack SUM-1 BBS for firmware flash and/or hosted site PWA")
    ap.add_argument("--site-only", action="store_true", help="Only emit site/bbs/ hosted PWA files")
    ap.add_argument("--firmware-only", action="store_true", help="Only emit build/bbs.html* and src/net/bbs_assets.h")
    ap.add_argument("--version", default="", help="Override version string")
    args = ap.parse_args()

    version = detect_version(args.version)
    if not args.site_only:
        rc = write_firmware_bbs(version)
        if rc != 0:
            return rc
    if not args.firmware_only:
        write_site_bbs(version)
    return 0


if __name__ == "__main__":
    sys.exit(main())
