#!/usr/bin/env python3
"""Generate FM-1 and SMK-37 HTML cheatsheets and 1-page Letter Landscape PDFs
from the single source of truth in `scripts/cheatsheet_spec.py`.

Zero external dependencies (Python 3 standard library only).
"""
import argparse
import html
import os
import re
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import cheatsheet_spec as spec_mod  # noqa: E402
import pack_bbs  # noqa: E402

SITE_DIR = os.path.join(ROOT, "site")
DOCS_DIR = os.path.join(ROOT, "docs")

# US Letter Landscape (11 x 8.5 in) with generous Y margins (26 pt) so centered
# 100%-scale printing on A4 Landscape (595.28 pt tall) still keeps ~17.6 pt
# (6.2 mm) top/bottom margins with zero clipping.
PAGE_W = 792.0
PAGE_H = 612.0
MARGIN_X = 24.0
MARGIN_Y = 26.0
CONTENT_W = PAGE_W - 2.0 * MARGIN_X  # 744.0 pt
MAX_Y = PAGE_H - MARGIN_Y            # 586.0 pt

# ---------------------------------------------------------------------------
# Standard PDF Type 1 Helvetica & Helvetica-Bold widths (1/1000 em, ASCII 32..126)
# ---------------------------------------------------------------------------
HELV_WIDTHS = {
    32: 278, 33: 278, 34: 355, 35: 556, 36: 556, 37: 889, 38: 667, 39: 191,
    40: 333, 41: 333, 42: 389, 43: 584, 44: 278, 45: 333, 46: 278, 47: 278,
    48: 556, 49: 556, 50: 556, 51: 556, 52: 556, 53: 556, 54: 556, 55: 556,
    56: 556, 57: 556, 58: 278, 59: 278, 60: 584, 61: 584, 62: 584, 63: 556,
    64: 1015, 65: 667, 66: 667, 67: 722, 68: 722, 69: 667, 70: 611, 71: 778,
    72: 722, 73: 278, 74: 500, 75: 667, 76: 556, 77: 833, 78: 722, 79: 778,
    80: 667, 81: 778, 82: 722, 83: 667, 84: 611, 85: 722, 86: 667, 87: 944,
    88: 667, 89: 667, 90: 611, 91: 278, 92: 278, 93: 278, 94: 469, 95: 556,
    96: 333, 97: 556, 98: 556, 99: 500, 100: 556, 101: 556, 102: 278, 103: 556,
    104: 556, 105: 222, 106: 222, 107: 500, 108: 222, 109: 833, 110: 556,
    111: 556, 112: 556, 113: 556, 114: 333, 115: 500, 116: 278, 117: 556,
    118: 500, 119: 722, 120: 500, 121: 500, 122: 500, 123: 334, 124: 260,
    125: 334, 126: 584, 183: 278, 215: 584,
}

HELV_BOLD_WIDTHS = {
    32: 278, 33: 333, 34: 474, 35: 556, 36: 556, 37: 889, 38: 722, 39: 238,
    40: 333, 41: 333, 42: 389, 43: 584, 44: 278, 45: 333, 46: 278, 47: 278,
    48: 556, 49: 556, 50: 556, 51: 556, 52: 556, 53: 556, 54: 556, 55: 556,
    56: 556, 57: 556, 58: 333, 59: 333, 60: 584, 61: 584, 62: 584, 63: 611,
    64: 975, 65: 722, 66: 722, 67: 722, 68: 722, 69: 667, 70: 611, 71: 778,
    72: 722, 73: 278, 74: 556, 75: 722, 76: 611, 77: 833, 78: 722, 79: 778,
    80: 667, 81: 778, 82: 722, 83: 667, 84: 611, 85: 722, 86: 667, 87: 944,
    88: 667, 89: 667, 90: 611, 91: 333, 92: 278, 93: 333, 94: 584, 95: 556,
    96: 333, 97: 556, 98: 611, 99: 556, 100: 611, 101: 556, 102: 333, 103: 611,
    104: 611, 105: 278, 106: 278, 107: 556, 108: 278, 109: 889, 110: 611,
    111: 611, 112: 611, 113: 611, 114: 389, 115: 556, 116: 333, 117: 611,
    118: 556, 119: 778, 120: 556, 121: 556, 122: 500, 123: 389, 124: 280,
    125: 389, 126: 584, 183: 278, 215: 584,
}

# Token parser for inline spec markup: [K:...], `...`, **...**
TOKEN_RE = re.compile(r"(\[K:[^\]]+\]|`[^`]+`|\*\*[^*]+\*\*)")

PDF_UNICODE_MAP = str.maketrans({
    "→": "->",
    "↔": "<->",
    "←": "<-",
    "−": "-",
    "–": "-",
    "—": "--",
    "♯": "#",
    "≥": ">=",
    "½": "1/2",
    "“": '"',
    "”": '"',
    "’": "'",
})


def pdf_sanitize(text: str) -> str:
    return text.translate(PDF_UNICODE_MAP)


def parse_runs(markup: str, for_pdf: bool = False) -> list[tuple[str, str]]:
    """Return list of (kind, text) where kind is 'text'|'kbd'|'code'|'bold'."""
    runs: list[tuple[str, str]] = []
    pos = 0
    for m in TOKEN_RE.finditer(markup):
        if m.start() > pos:
            t = markup[pos:m.start()]
            runs.append(("text", pdf_sanitize(t) if for_pdf else t))
        tok = m.group(0)
        if tok.startswith("[K:"):
            inner = tok[3:-1]
            runs.append(("kbd", pdf_sanitize(inner) if for_pdf else inner))
        elif tok.startswith("`"):
            inner = tok[1:-1]
            runs.append(("code", pdf_sanitize(inner) if for_pdf else inner))
        else:
            inner = tok[2:-2]
            runs.append(("bold", pdf_sanitize(inner) if for_pdf else inner))
        pos = m.end()
    if pos < len(markup):
        t = markup[pos:]
        runs.append(("text", pdf_sanitize(t) if for_pdf else t))
    return runs


# ---------------------------------------------------------------------------
# HTML Rendering
# ---------------------------------------------------------------------------
def _html_escape_with_entities(text: str) -> str:
    s = html.escape(text, quote=False)
    for src, dst in (
        ("→", "&rarr;"),
        ("←", "&larr;"),
        ("↔", "&harr;"),
        ("−", "&minus;"),
        ("–", "&ndash;"),
        ("—", "&mdash;"),
        ("♯", "&#9839;"),
        ("≥", "&ge;"),
        ("½", "&frac12;"),
        ("·", "&middot;"),
        ("×", "&times;"),
    ):
        s = s.replace(src, dst)
    return s


def render_inline_html(markup: str) -> str:
    out: list[str] = []
    for kind, txt in parse_runs(markup, for_pdf=False):
        esc = _html_escape_with_entities(txt)
        if kind == "kbd":
            out.append(f"<kbd>{esc}</kbd>")
        elif kind == "code":
            out.append(f"<code>{esc}</code>")
        elif kind == "bold":
            out.append(f"<strong>{esc}</strong>")
        else:
            out.append(esc)
    return "".join(out)


SVG_GEOM = {
    "nodes": {
        "mixer": (20, 18, 210, 58, True),
        "seq": (530, 18, 210, 58, False),
        "glo": (20, 152, 210, 58, False),
        "tech": (530, 152, 210, 58, False),
    },
    # Each edge: (x1, y1, x2, y2, pill_cx, pill_cy, pill_w)
    "edges": {
        "mixer_seq": (230, 36, 526, 36, 380, 36, 54),
        "seq_mixer": (530, 60, 234, 60, 380, 60, 98),
        "mixer_glo": (82, 76, 82, 148, 82, 114, 60),
        "glo_mixer": (168, 152, 168, 80, 168, 114, 60),
        "glo_tech": (230, 181, 526, 181, 380, 181, 88),
        "tech_seq": (655, 152, 655, 80, 655, 114, 50),
        "tech_mixer": (530, 156, 234, 74, 308, 94, 116),
        "seq_glo": (530, 74, 234, 156, 456, 94, 60),
    },
}


def render_svg_flow(flow: dict) -> str:
    pfx = flow["marker_prefix"]
    lines = [
        f'        <div class="cs-flow" aria-label="{html.escape(flow["aria"])}">',
        '          <svg class="cs-flow-svg" viewBox="0 0 760 228" role="img"',
        f'            aria-label="{html.escape(flow["svg_aria"])}">',
        "            <defs>",
        f'              <marker id="{pfx}-arr" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">',
        '                <path class="cs-svg-arrow" d="M 0 1.5 L 9 5 L 0 8.5 z" />',
        "              </marker>",
        f'              <marker id="{pfx}-arr-dim" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">',
        '                <path class="cs-svg-arrow-dim" d="M 0 1.5 L 9 5 L 0 8.5 z" />',
        "              </marker>",
        "            </defs>",
        "",
        "            <!-- Screen nodes -->",
    ]
    for nid, (x, y, w, h, is_home) in SVG_GEOM["nodes"].items():
        node = flow["nodes"][nid]
        cls = "cs-svg-box cs-svg-box-home" if is_home else "cs-svg-box"
        cx = x + w // 2
        lines.append(f'            <rect class="{cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="10" />')
        lines.append(f'            <text class="cs-svg-label" x="{cx}" y="{y + 26}">{html.escape(node["title"], quote=False)}</text>')
        lines.append(f'            <text class="cs-svg-sub" x="{cx}" y="{y + 44}">{html.escape(node["sub"], quote=False)}</text>')

    lines.append("")
    lines.append("            <!-- Navigation transitions -->")
    for edge in flow["edges"]:
        eid = edge["id"]
        x1, y1, x2, y2, pcx, pcy, base_pw = SVG_GEOM["edges"][eid]
        lbl = edge["label"]
        pw = max(50, min(base_pw, len(lbl) * 8 + 18))
        if len(lbl) > 8:
            pw = max(pw, len(lbl) * 7 + 20)
        e_cls = "cs-svg-edge" if edge["primary"] else "cs-svg-edge-dim"
        mk = f"url(#{pfx}-arr)" if edge["primary"] else f"url(#{pfx}-arr-dim)"
        px = pcx - pw // 2
        py = pcy - 10
        lines.append(f'            <line class="{e_cls}" x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" marker-end="{mk}" />')
        lines.append(f'            <rect class="cs-svg-pill" x="{px}" y="{py}" width="{pw}" height="20" rx="5" />')
        lines.append(f'            <text class="cs-svg-pill-txt" x="{pcx}" y="{pcy + 4}">{html.escape(lbl, quote=False)}</text>')

    lines.append("          </svg>")
    lines.append("        </div>")
    return "\n".join(lines)


def render_html(spec: dict, version: str) -> str:
    tag = version if version.startswith("v") else f"v{version}"
    is_fm1 = spec["id"] == "fm1"
    fm1_active = ' active" aria-current="page' if is_fm1 else ""
    smk_active = ' active" aria-current="page' if not is_fm1 else ""

    always_rows = "\n".join(
        f"              <tr><td>{render_inline_html(ctrl)}</td><td>{render_inline_html(desc)}</td></tr>"
        for ctrl, desc in spec["always_on"]["rows"]
    )

    sm = spec["screen_matrix"]
    sm_head = "\n".join(f"                <th>{render_inline_html(h)}</th>" for h in sm["headers"])
    sm_rows = []
    for row in sm["rows"]:
        cells = "\n".join(f"                <td>{render_inline_html(c)}</td>" for c in row)
        sm_rows.append(f"              <tr>\n{cells}\n              </tr>")
    sm_rows_html = "\n".join(sm_rows)

    if is_fm1:
        kmap_rows = "\n".join(
            f"              <tr><td>{render_inline_html(g)}</td><td>{render_inline_html(n)}</td>"
            f"<td>{render_inline_html(a)}</td><td>{render_inline_html(l)}</td></tr>"
            for g, n, a, l in spec["key_map"]
        )
        fx = spec["effects"]
        fx_rows = []
        for i in range(8):
            k1, t1, s1, p1 = fx[i]
            k2, t2, s2, p2 = fx[i + 8]
            fx_rows.append(
                f"              <tr><td><code>{k1}</code></td><td><code>{t1}</code></td><td>{s1}</td><td><code>{p1}</code></td>"
                f"<td><code>{k2}</code></td><td><code>{t2}</code></td><td>{s2}</td><td><code>{p2}</code></td></tr>"
            )
        fx_rows_html = "\n".join(fx_rows)
        sec3_html = f"""      <section class="cs-sec">
        <h2>3. 27-Key Map, All 16 Effects &amp; LED Indicators</h2>
        <div class="table-wrap" style="margin-bottom:14px;">
          <table>
            <thead>
              <tr><th>Key Group</th><th>Notes</th><th><code>MIXER</code> Action</th><th>LED States</th></tr>
            </thead>
            <tbody>
{kmap_rows}
            </tbody>
          </table>
        </div>

        <div class="table-wrap">
          <table>
            <thead>
              <tr><th>Key</th><th>Tag</th><th>Scope</th><th>K1..K4</th><th>Key</th><th>Tag</th><th>Scope</th><th>K1..K4</th></tr>
            </thead>
            <tbody>
{fx_rows_html}
            </tbody>
          </table>
        </div>
        <p class="cs-note">{render_inline_html(spec["footnote"])}</p>
      </section>"""
    else:
        pad_rows_html = []
        for row_spec in spec["mixer_pads_rows"]:
            cards = "\n".join(
                f'          <div class="cs-pad pad-{color}"><strong>{_html_escape_with_entities(t)}</strong><span>{_html_escape_with_entities(sub)}</span></div>'
                for t, sub, color in row_spec["pads"]
            )
            pad_rows_html.append(
                f'        <div class="cs-pad-grid" aria-label="{html.escape(row_spec["aria"])}">\n{cards}\n        </div>'
            )
        seq_cards = "\n".join(
            f'          <div class="cs-pad pad-{color}"><strong>{_html_escape_with_entities(t)}</strong><span>{_html_escape_with_entities(sub)}</span></div>'
            for t, sub, color in spec["seq_pads"]
        )
        sec3_html = f"""      <section class="cs-sec">
        <h2>3. 16 RGB Pad Layouts (2 &times; 8)</h2>

        <h3>On <code>MIXER</code> &mdash; FX Page 1 (<kbd>&lt;</kbd> Green) &amp; Page 2 (<kbd>&gt;</kbd> Teal)</h3>
{chr(10).join(pad_rows_html)}
        <p class="cs-note">{render_inline_html(spec["mixer_pads_note"])}</p>

        <h3>On <code>SEQ</code> (USB-MIDI Controller)</h3>
        <div class="cs-pad-grid" aria-label="SEQ 16 RGB Pads">
{seq_cards}
        </div>
        <p class="cs-note">{render_inline_html(spec["seq_pads_note"])}</p>
      </section>"""

    pdf_file = spec["pdf_file"]
    return f"""<!doctype html>
<!-- Generated by scripts/gen_cheatsheets.py from scripts/cheatsheet_spec.py -->
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>{_html_escape_with_entities(spec["page_title"])}</title>
  <meta name="description" content="{html.escape(spec["meta_description"])}">
  <link rel="canonical" href="https://sum-1.io/{spec["html_file"]}">
  <link rel="icon" type="image/svg+xml" href="assets/sum1-icon.svg">
  <link rel="stylesheet" href="styles.css">
</head>
<body id="top">

  <header class="site-header">
    <div class="container header-inner">
      <a class="brand-link" href="index.html" aria-label="SUM-1 Home">
        <img class="brand-logo" src="assets/sum1-logo.svg" alt="SUM-1">
      </a>

      <button id="nav-toggle" class="nav-toggle" type="button" aria-expanded="false" aria-controls="nav-links">Menu</button>

      <nav id="nav-links" class="nav-links" aria-label="Main navigation">
        <a href="index.html#features">Features</a>
        <a href="index.html#screenshots">Screenshots</a>
        <a href="index.html#quick-start">Quick Start</a>
        <a href="index.html#specs">Specs</a>
        <a href="bbs/">BBS</a>
        <a class="nav-active" href="docs.html">Docs</a>
        <a class="nav-cta" href="index.html#flash">Flash &amp; Download</a>
      </nav>
    </div>
  </header>

  <main class="cs-main">
    <div class="container">
      <div class="cs-toolbar">
        <div class="cs-switcher" role="navigation" aria-label="Cheatsheet selector">
          <a class="cs-tab{fm1_active}" href="cheatsheet-fm1.html">FM-1 Cheatsheet</a>
          <a class="cs-tab{smk_active}" href="cheatsheet-smk37.html">SMK-37 Cheatsheet</a>
          <a class="cs-tab" href="docs.html">&larr; Full Docs</a>
        </div>
        <a class="btn btn-primary" href="assets/{pdf_file}" download="{pdf_file}">Download 1-Page PDF</a>
      </div>

      <header class="docs-hero" style="margin-bottom:18px;">
        <div class="eyebrow">Hardware Cheatsheet &middot; {_html_escape_with_entities(spec["eyebrow_hw"])} &middot; <span data-site-tag>{html.escape(tag)}</span></div>
        <h1>{_html_escape_with_entities(spec["title"])}</h1>
        <p>{_html_escape_with_entities(spec["subtitle"])}</p>
      </header>

      <section class="cs-sec">
        <h2>1. Screen Flow &amp; Always-On Controls</h2>
{render_svg_flow(spec["flow"])}

        <div class="table-wrap">
          <table>
            <thead>
              <tr><th>{_html_escape_with_entities(spec["always_on"]["col_label"])}</th><th>Global Behavior Across Screens</th></tr>
            </thead>
            <tbody>
{always_rows}
            </tbody>
          </table>
        </div>
      </section>

      <section class="cs-sec">
        <h2>2. How Controls Differ by Screen &amp; Mode</h2>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
{sm_head}
              </tr>
            </thead>
            <tbody>
{sm_rows_html}
            </tbody>
          </table>
        </div>
      </section>

{sec3_html}
    </div>
  </main>

  <footer class="site-footer">
    <div class="container footer-inner">
      <div class="footer-brand">
        <img src="assets/sum1-icon.svg" alt="" width="24" height="24">
        <span>SUM-1 &middot; <span data-site-tag>{html.escape(tag)}</span> &middot; MPL-2.0</span>
      </div>
      <div class="footer-links">
        <a href="index.html">Home</a>
        <a href="docs.html">Docs</a>
        <a href="{spec["other_html"]}">{_html_escape_with_entities(spec["other_label"])}</a>
        <a href="assets/{pdf_file}" download="{pdf_file}">Download PDF</a>
        <a href="index.html#flash">Flash &amp; Download</a>
        <a href="https://github.com/grownseed/sum-1" target="_blank" rel="noopener">GitHub</a>
      </div>
    </div>
  </footer>

  <script src="app.js"></script>
</body>
</html>
"""


# ---------------------------------------------------------------------------
# Pure-Python PDF 1.4 Vector Renderer (Zero External Dependencies)
# ---------------------------------------------------------------------------
FONT_MAP = {
    "text": "F1",  # Helvetica
    "bold": "F2",  # Helvetica-Bold
    "kbd": "F2",   # Helvetica-Bold
    "code": "F3",  # Courier
}


def char_width_em(kind: str, ch: str) -> int:
    if kind in ("code", "F3", "F4"):
        return 600
    code = ord(ch)
    if kind in ("bold", "kbd", "F2"):
        return HELV_BOLD_WIDTHS.get(code, 556)
    return HELV_WIDTHS.get(code, 556)


def measure_text(text: str, kind: str, size: float) -> float:
    return sum(char_width_em(kind, c) for c in text) * (size / 1000.0)


def measure_runs(runs: list[tuple[str, str]], size: float) -> float:
    return sum(measure_text(t, k, size) for k, t in runs)


def wrap_runs(runs: list[tuple[str, str]], max_w: float, size: float) -> list[list[tuple[str, str]]]:
    """Word-wrap inline styled runs into lines fitting within max_w points.

    Adjacent non-whitespace fragments (e.g. `[K:OCT-/+].` or `` (`KEY`) ``) stay grouped
    so punctuation never wraps onto an orphan line by itself.
    """
    groups: list[tuple[bool, list[tuple[str, str]]]] = []
    cur_nonspace: list[tuple[str, str]] = []
    for kind, txt in runs:
        for part in re.split(r"(\s+)", txt):
            if not part:
                continue
            if part.isspace():
                if cur_nonspace:
                    groups.append((False, cur_nonspace))
                    cur_nonspace = []
                groups.append((True, [("text", " ")]))
            else:
                cur_nonspace.append((kind, part))
    if cur_nonspace:
        groups.append((False, cur_nonspace))

    lines: list[list[tuple[str, str]]] = []
    cur: list[tuple[str, str]] = []
    cur_w = 0.0

    for is_space, segs in groups:
        if is_space:
            if not cur:
                continue
            sp_w = measure_text(" ", "text", size)
            if cur_w + sp_w <= max_w:
                cur.append(("text", " "))
                cur_w += sp_w
            else:
                lines.append(cur)
                cur = []
                cur_w = 0.0
            continue

        w = measure_runs(segs, size)
        if cur and cur_w + w > max_w:
            while cur and cur[-1][1].isspace():
                _, sp = cur.pop()
                cur_w -= measure_text(sp, "text", size)
            if cur:
                lines.append(cur)
            cur = list(segs)
            cur_w = w
        else:
            cur.extend(segs)
            cur_w += w

    while cur and cur[-1][1].isspace():
        cur.pop()
    if cur:
        lines.append(cur)
    return lines or [[("text", "")]]


def pdf_escape(text: str) -> bytes:
    b = text.encode("cp1252", errors="replace")
    out = bytearray()
    for byte in b:
        if byte in (40, 41, 92):  # (, ), \
            out.append(92)
        out.append(byte)
    return bytes(out)


class PdfCanvas:
    def __init__(self, width: float = PAGE_W, height: float = PAGE_H):
        self.w = width
        self.h = height
        self.ops: list[bytes] = []

    def _y(self, y: float) -> float:
        return self.h - y

    def _emit(self, s: str) -> None:
        self.ops.append(s.encode("ascii"))

    def _emit_bytes(self, b: bytes) -> None:
        self.ops.append(b)

    @staticmethod
    def _rgb(c: tuple[float, float, float]) -> str:
        return f"{c[0]:.3f} {c[1]:.3f} {c[2]:.3f}"

    def rect(
        self,
        x: float,
        y: float,
        w: float,
        h: float,
        fill: tuple[float, float, float] | None = None,
        stroke: tuple[float, float, float] | None = None,
        lw: float = 0.6,
    ) -> None:
        py = self._y(y + h)
        parts = []
        if fill is not None:
            parts.append(f"{self._rgb(fill)} rg")
        if stroke is not None:
            parts.append(f"{lw:.2f} w {self._rgb(stroke)} RG")
        parts.append(f"{x:.2f} {py:.2f} {w:.2f} {h:.2f} re")
        if fill is not None and stroke is not None:
            parts.append("B")
        elif fill is not None:
            parts.append("f")
        else:
            parts.append("S")
        self._emit(" ".join(parts))

    def rounded_rect(
        self,
        x: float,
        y: float,
        w: float,
        h: float,
        r: float,
        fill: tuple[float, float, float] | None = None,
        stroke: tuple[float, float, float] | None = None,
        lw: float = 0.7,
    ) -> None:
        r = min(r, w * 0.5, h * 0.5)
        k = 0.55228475 * r
        x0, x1 = x, x + w
        y0 = self._y(y + h)
        y1 = self._y(y)
        cmds = []
        if fill is not None:
            cmds.append(f"{self._rgb(fill)} rg")
        if stroke is not None:
            cmds.append(f"{lw:.2f} w {self._rgb(stroke)} RG")
        cmds.extend([
            f"{x0 + r:.2f} {y0:.2f} m",
            f"{x1 - r:.2f} {y0:.2f} l",
            f"{x1 - r + k:.2f} {y0:.2f} {x1:.2f} {y0 + r - k:.2f} {x1:.2f} {y0 + r:.2f} c",
            f"{x1:.2f} {y1 - r:.2f} l",
            f"{x1:.2f} {y1 - r + k:.2f} {x1 - r + k:.2f} {y1:.2f} {x1 - r:.2f} {y1:.2f} c",
            f"{x0 + r:.2f} {y1:.2f} l",
            f"{x0 + r - k:.2f} {y1:.2f} {x0:.2f} {y1 - r + k:.2f} {x0:.2f} {y1 - r:.2f} c",
            f"{x0:.2f} {y0 + r:.2f} l",
            f"{x0:.2f} {y0 + r - k:.2f} {x0 + r - k:.2f} {y0:.2f} {x0 + r:.2f} {y0:.2f} c",
            "h",
        ])
        if fill is not None and stroke is not None:
            cmds.append("B")
        elif fill is not None:
            cmds.append("f")
        else:
            cmds.append("S")
        self._emit(" ".join(cmds))

    def line(
        self,
        x1: float,
        y1: float,
        x2: float,
        y2: float,
        color: tuple[float, float, float],
        lw: float = 0.7,
        dash: tuple[float, float] | None = None,
    ) -> None:
        d = f"[{dash[0]:.1f} {dash[1]:.1f}] 0 d" if dash else "[] 0 d"
        self._emit(
            f"q {lw:.2f} w {d} {self._rgb(color)} RG "
            f"{x1:.2f} {self._y(y1):.2f} m {x2:.2f} {self._y(y2):.2f} l S Q"
        )

    def arrow(
        self,
        x1: float,
        y1: float,
        x2: float,
        y2: float,
        color: tuple[float, float, float],
        lw: float = 1.0,
        dash: tuple[float, float] | None = None,
        head_len: float = 4.2,
        head_w: float = 2.4,
    ) -> None:
        import math
        dx = x2 - x1
        dy = y2 - y1
        dist = math.hypot(dx, dy)
        if dist < 1e-3:
            return
        ux, uy = dx / dist, dy / dist
        # Stop line slightly inside tip so line cap doesn't poke past point
        lx2 = x2 - ux * (head_len * 0.7)
        ly2 = y2 - uy * (head_len * 0.7)
        self.line(x1, y1, lx2, ly2, color, lw=lw, dash=dash)

        # Filled triangular arrowhead
        bx = x2 - ux * head_len
        by = y2 - uy * head_len
        px, py = -uy * head_w, ux * head_w
        self._emit(
            f"{self._rgb(color)} rg "
            f"{x2:.2f} {self._y(y2):.2f} m "
            f"{bx + px:.2f} {self._y(by + py):.2f} l "
            f"{bx - px:.2f} {self._y(by - py):.2f} l h f"
        )

    def text(
        self,
        x: float,
        baseline_y: float,
        txt: str,
        font: str = "F1",
        size: float = 7.0,
        color: tuple[float, float, float] = (0.08, 0.13, 0.16),
        align: str = "left",
    ) -> None:
        sanitized = pdf_sanitize(txt)
        if align != "left":
            tw = measure_text(sanitized, font, size)
            if align == "center":
                x -= tw * 0.5
            elif align == "right":
                x -= tw
        self._emit_bytes(
            b"BT /" + font.encode("ascii") + f" {size:.2f} Tf {self._rgb(color)} rg "
            f"{x:.2f} {self._y(baseline_y):.2f} Td (".encode("ascii")
            + pdf_escape(sanitized)
            + b") Tj ET"
        )

    def rich_line(
        self,
        x: float,
        baseline_y: float,
        runs: list[tuple[str, str]],
        size: float,
        color: tuple[float, float, float] = (0.10, 0.15, 0.18),
        kbd_color: tuple[float, float, float] = (0.05, 0.25, 0.23),
        code_color: tuple[float, float, float] = (0.07, 0.24, 0.34),
    ) -> None:
        cx = x
        for kind, txt in runs:
            font = FONT_MAP.get(kind, "F1")
            col = kbd_color if kind == "kbd" else (code_color if kind == "code" else color)
            self._emit_bytes(
                b"BT /" + font.encode("ascii") + f" {size:.2f} Tf {self._rgb(col)} rg "
                f"{cx:.2f} {self._y(baseline_y):.2f} Td (".encode("ascii")
                + pdf_escape(txt)
                + b") Tj ET"
            )
            cx += measure_text(txt, kind, size)

    def build_pdf(self, title: str, author: str = "SUM-1") -> bytes:
        stream = b"\n".join(self.ops)
        compressed = zlib.compress(stream, level=9)

        objects: list[bytes] = []
        # 1: Catalog
        objects.append(b"<< /Type /Catalog /Pages 2 0 R >>")
        # 2: Pages
        objects.append(b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
        # 3: Page
        objects.append(
            f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {self.w:.0f} {self.h:.0f}] "
            f"/Resources << /Font << /F1 4 0 R /F2 5 0 R /F3 6 0 R /F4 7 0 R >> >> "
            f"/Contents 8 0 R >>".encode("ascii")
        )
        # 4..7: Type 1 standard fonts with WinAnsiEncoding
        for fname in ("Helvetica", "Helvetica-Bold", "Courier", "Courier-Bold"):
            objects.append(
                f"<< /Type /Font /Subtype /Type1 /BaseFont /{fname} /Encoding /WinAnsiEncoding >>".encode("ascii")
            )
        # 8: Content stream
        objects.append(
            f"<< /Length {len(compressed)} /Filter /FlateDecode >>\nstream\n".encode("ascii")
            + compressed
            + b"\nendstream"
        )
        # 9: Info
        objects.append(
            b"<< /Title (" + pdf_escape(pdf_sanitize(title))
            + b") /Producer (SUM-1 gen_cheatsheets.py) /Author ("
            + pdf_escape(pdf_sanitize(author)) + b") >>"
        )

        out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
        offsets = [0]
        for idx, obj in enumerate(objects, start=1):
            offsets.append(len(out))
            out.extend(f"{idx} 0 obj\n".encode("ascii"))
            out.extend(obj)
            out.extend(b"\nendobj\n")

        xref_pos = len(out)
        out.extend(f"xref\n0 {len(objects) + 1}\n".encode("ascii"))
        out.extend(b"0000000000 65535 f \n")
        for off in offsets[1:]:
            out.extend(f"{off:010d} 00000 n \n".encode("ascii"))
        out.extend(
            f"trailer\n<< /Size {len(objects) + 1} /Root 1 0 R /Info 9 0 R >>\n"
            f"startxref\n{xref_pos}\n%%EOF\n".encode("ascii")
        )
        return bytes(out)


# ---------------------------------------------------------------------------
# Color Palette (Crisp Print Light Theme)
# ---------------------------------------------------------------------------
C_TEAL_DARK = (0.043, 0.357, 0.325)    # #0B5B53
C_TEAL_MID = (0.055, 0.486, 0.435)     # #0E7C6F
C_TEAL_BG = (0.914, 0.969, 0.961)      # #E9F7F5
C_BLUE_DASH = (0.118, 0.471, 0.725)    # #1E78B9
C_AMBER_BG = (0.996, 0.957, 0.875)     # #FEF4DF
C_AMBER_BD = (0.710, 0.420, 0.060)     # #B56B0F
C_AMBER_TXT = (0.480, 0.250, 0.020)    # #7A4005
C_TEXT = (0.082, 0.125, 0.157)         # #152028
C_MUTED = (0.310, 0.388, 0.435)        # #4F636F
C_ZEBRA = (0.955, 0.973, 0.978)        # #F4F8F9
C_WHITE = (1.0, 1.0, 1.0)
C_GRID = (0.790, 0.840, 0.860)         # #C9D6DB
C_BOX_BG = (0.965, 0.980, 0.984)       # #F6FAFB
C_BOX_BD = (0.580, 0.675, 0.710)

PAD_COLORS = {
    "green":  ((0.906, 0.973, 0.929), (0.125, 0.565, 0.310), (0.055, 0.340, 0.165)),
    "teal":   ((0.898, 0.969, 0.965), (0.075, 0.545, 0.515), (0.045, 0.340, 0.320)),
    "blue":   ((0.906, 0.957, 0.996), (0.145, 0.490, 0.765), (0.075, 0.285, 0.490)),
    "orange": ((0.996, 0.941, 0.890), (0.815, 0.420, 0.115), (0.545, 0.245, 0.040)),
    "cyan":   ((0.894, 0.973, 0.988), (0.070, 0.560, 0.670), (0.040, 0.330, 0.420)),
    "violet": ((0.957, 0.925, 0.992), (0.515, 0.280, 0.760), (0.330, 0.155, 0.520)),
    "red":    ((0.996, 0.922, 0.929), (0.785, 0.220, 0.265), (0.540, 0.115, 0.155)),
}


def draw_section_heading(c: PdfCanvas, x: float, y: float, title: str, w: float) -> float:
    c.rect(x, y + 1.5, 2.5, 7.5, fill=C_TEAL_MID)
    c.text(x + 6.0, y + 8.0, title, font="F2", size=7.2, color=C_TEAL_DARK)
    c.line(x + 6.0 + measure_text(title, "F2", 7.2) + 5.0, y + 5.2, x + w, y + 5.2, C_GRID, lw=0.5)
    return y + 11.0


def draw_table(
    c: PdfCanvas,
    x: float,
    y: float,
    col_widths: list[float],
    headers: list[str],
    rows: list[list[str]],
    font_size: float = 5.6,
    head_size: float = 5.7,
    leading: float = 6.7,
    pad_x: float = 3.2,
    pad_y: float = 1.6,
) -> float:
    total_w = sum(col_widths)
    # Header row
    head_h = head_size + 4.2
    c.rect(x, y, total_w, head_h, fill=C_TEAL_DARK)
    cx = x
    for i, htxt in enumerate(headers):
        runs = parse_runs(htxt, for_pdf=True)
        # Render header plain bold white
        plain = "".join(t for _, t in runs)
        c.text(cx + pad_x, y + head_h - 3.0, plain, font="F2", size=head_size, color=C_WHITE)
        cx += col_widths[i]

    cur_y = y + head_h
    for r_idx, row in enumerate(rows):
        wrapped_cells = []
        max_lines = 1
        for col_i, cell_markup in enumerate(row):
            runs = parse_runs(cell_markup, for_pdf=True)
            lines = wrap_runs(runs, col_widths[col_i] - 2.0 * pad_x, font_size)
            wrapped_cells.append(lines)
            if len(lines) > max_lines:
                max_lines = len(lines)

        row_h = max_lines * leading + 2.0 * pad_y
        bg = C_ZEBRA if (r_idx % 2 == 1) else C_WHITE
        c.rect(x, cur_y, total_w, row_h, fill=bg)
        c.line(x, cur_y + row_h, x + total_w, cur_y + row_h, C_GRID, lw=0.4)

        cx = x
        for col_i, lines in enumerate(wrapped_cells):
            for li, line_runs in enumerate(lines):
                by = cur_y + pad_y + font_size + li * leading - 0.6
                c.rich_line(cx + pad_x, by, line_runs, size=font_size)
            if col_i > 0:
                c.line(cx, cur_y, cx, cur_y + row_h, C_GRID, lw=0.35)
            cx += col_widths[col_i]
        cur_y += row_h

    # Outer table border
    c.rect(x, y, total_w, cur_y - y, stroke=C_BOX_BD, lw=0.6)
    return cur_y


def draw_flow_diagram_pdf(c: PdfCanvas, x: float, y: float, w: float, h: float, flow: dict) -> float:
    c.rounded_rect(x, y, w, h, 5.0, fill=C_BOX_BG, stroke=C_BOX_BD, lw=0.6)
    sx = w / 760.0
    sy = h / 228.0

    def tx(vx: float) -> float:
        return x + vx * sx

    def ty(vy: float) -> float:
        return y + vy * sy

    # Nodes
    for nid, (nx, ny, nw, nh, is_home) in SVG_GEOM["nodes"].items():
        node = flow["nodes"][nid]
        rx, ry, rw, rh = tx(nx), ty(ny), nw * sx, nh * sy
        fill = C_TEAL_BG if is_home else C_WHITE
        stroke = C_TEAL_DARK if is_home else C_BOX_BD
        c.rounded_rect(rx, ry, rw, rh, 3.5, fill=fill, stroke=stroke, lw=(1.1 if is_home else 0.7))
        c.text(rx + rw * 0.5, ry + rh * 0.45, node["title"], font="F2", size=6.2, color=C_TEAL_DARK if is_home else C_TEXT, align="center")
        c.text(rx + rw * 0.5, ry + rh * 0.79, node["sub"], font="F1", size=4.8, color=C_MUTED, align="center")

    # Edges + label pills
    for edge in flow["edges"]:
        eid = edge["id"]
        x1, y1, x2, y2, pcx, pcy, _ = SVG_GEOM["edges"][eid]
        col = C_TEAL_MID if edge["primary"] else C_BLUE_DASH
        dash = None if edge["primary"] else (2.4, 1.8)
        c.arrow(tx(x1), ty(y1), tx(x2), ty(y2), color=col, lw=0.9, dash=dash, head_len=3.8, head_w=2.1)

        lbl = pdf_sanitize(edge["label"])
        pill_w = measure_text(lbl, "F2", 4.9) + 6.5
        pill_h = 8.4
        px = tx(pcx) - pill_w * 0.5
        py = ty(pcy) - pill_h * 0.5
        c.rounded_rect(px, py, pill_w, pill_h, 2.2, fill=C_AMBER_BG, stroke=C_AMBER_BD, lw=0.5)
        c.text(tx(pcx), ty(pcy) + 1.7, lbl, font="F2", size=4.9, color=C_AMBER_TXT, align="center")

    return y + h


def draw_pad_row_pdf(c: PdfCanvas, x: float, y: float, total_w: float, pads: list[tuple[str, str, str]], pad_h: float = 22.0) -> float:
    gap = 3.0
    pw = (total_w - gap * 7.0) / 8.0
    max_txt_w = pw - 5.0
    for i, (title, sub, cname) in enumerate(pads):
        px = x + i * (pw + gap)
        bg, bd, fg = PAD_COLORS[cname]
        c.rounded_rect(px, y, pw, pad_h, 3.0, fill=bg, stroke=bd, lw=0.75)

        t_clean = pdf_sanitize(title)
        t_sz = 5.4
        tw = measure_text(t_clean, "F2", t_sz)
        if tw > max_txt_w and tw > 0:
            t_sz = max(4.2, t_sz * (max_txt_w / tw))
        c.text(px + 2.6, y + 8.8, t_clean, font="F2", size=t_sz, color=fg)

        s_clean = pdf_sanitize(sub)
        s_sz = 4.95
        sw = measure_text(s_clean, "F1", s_sz)
        if sw > max_txt_w and sw > 0:
            s_sz = max(4.0, s_sz * (max_txt_w / sw))
        c.text(px + 2.6, y + 17.2, s_clean, font="F1", size=s_sz, color=C_TEXT)
    return y + pad_h


def draw_note_box(c: PdfCanvas, x: float, y: float, w: float, markup: str, font_size: float = 5.4, leading: float = 6.5) -> float:
    runs = parse_runs(markup, for_pdf=True)
    lines = wrap_runs(runs, w - 8.0, font_size)
    bh = len(lines) * leading + 6.0
    c.rounded_rect(x, y, w, bh, 3.0, fill=C_BOX_BG, stroke=C_GRID, lw=0.5)
    for li, line_runs in enumerate(lines):
        c.rich_line(x + 4.0, y + 3.2 + font_size + li * leading - 0.5, line_runs, size=font_size)
    return y + bh


def render_pdf(spec: dict, version: str) -> bytes:
    tag = version if version.startswith("v") else f"v{version}"
    c = PdfCanvas(PAGE_W, PAGE_H)

    # Top accent bar + Header
    y = MARGIN_Y
    c.rect(MARGIN_X, y, CONTENT_W, 2.2, fill=C_TEAL_DARK)
    y += 5.0

    # SUM-1 brand pill
    c.rounded_rect(MARGIN_X, y, 42.0, 17.5, 3.0, fill=C_TEAL_DARK)
    c.text(MARGIN_X + 21.0, y + 12.2, "SUM-1", font="F2", size=9.5, color=C_WHITE, align="center")

    c.text(MARGIN_X + 49.0, y + 9.2, spec["title"], font="F2", size=11.0, color=C_TEXT)
    c.text(MARGIN_X + 49.0, y + 17.2, spec["subtitle"], font="F1", size=6.0, color=C_MUTED)

    meta = f"{tag}  |  sum-1.io  |  1-Page Reference"
    meta_w = measure_text(meta, "F2", 6.1) + 10.0
    c.rounded_rect(PAGE_W - MARGIN_X - meta_w, y + 1.0, meta_w, 13.5, 3.0, fill=C_TEAL_BG, stroke=C_TEAL_MID, lw=0.55)
    c.text(PAGE_W - MARGIN_X - 5.0, y + 9.7, meta, font="F2", size=6.1, color=C_TEAL_DARK, align="right")

    y += 22.0
    c.line(MARGIN_X, y, PAGE_W - MARGIN_X, y, C_GRID, lw=0.6)
    y += 5.0

    # Band 1: 2-Column Top (Screen Flow | Always-On Controls)
    left_w = 316.0
    right_x = MARGIN_X + left_w + 10.0
    right_w = CONTENT_W - left_w - 10.0

    y1_l = draw_section_heading(c, MARGIN_X, y, "1. SCREEN FLOW", left_w)
    y1_r = draw_section_heading(c, right_x, y, "2. ALWAYS-ON CONTROLS", right_w)

    # Draw table first to get exact height, then match flow diagram height cleanly
    end_r = draw_table(
        c,
        right_x,
        y1_r,
        col_widths=[90.0, right_w - 90.0],
        headers=[spec["always_on"]["col_label"], "Global Behavior Across Screens"],
        rows=[[ctrl, desc] for ctrl, desc in spec["always_on"]["rows"]],
        font_size=5.45,
        head_size=5.55,
        leading=6.4,
        pad_x=3.0,
        pad_y=1.45,
    )
    flow_h = max(92.0, end_r - y1_l)
    end_l = draw_flow_diagram_pdf(c, MARGIN_X, y1_l, left_w, flow_h, spec["flow"])
    y = max(end_l, end_r) + 6.0

    # Band 2: Full-width Screen & Mode Matrix
    y = draw_section_heading(c, MARGIN_X, y, "3. HOW CONTROLS DIFFER BY SCREEN & MODE", CONTENT_W)
    col_widths_matrix = [92.0, 170.0, 112.0, 118.0, 152.0, 100.0]
    y = draw_table(
        c,
        MARGIN_X,
        y,
        col_widths=col_widths_matrix,
        headers=spec["screen_matrix"]["headers"],
        rows=spec["screen_matrix"]["rows"],
        font_size=5.55,
        head_size=5.65,
        leading=6.55,
        pad_x=2.8,
        pad_y=1.55,
    )
    y += 7.0

    # Band 3: Bottom Hardware-Specific Section
    if spec["id"] == "fm1":
        bw_l = 368.0
        bx_r = MARGIN_X + bw_l + 10.0
        bw_r = CONTENT_W - bw_l - 10.0

        yl = draw_section_heading(c, MARGIN_X, y, "4. 27-KEY MAP & LED INDICATORS", bw_l)
        yr = draw_section_heading(c, bx_r, y, "5. ALL 16 EFFECTS (WHITE KEYS F3-G5)", bw_r)

        yl = draw_table(
            c,
            MARGIN_X,
            yl,
            col_widths=[62.0, 44.0, 128.0, bw_l - 234.0],
            headers=["Key Group", "Notes", "MIXER Action", "LED States"],
            rows=[list(r) for r in spec["key_map"]],
            font_size=5.3,
            head_size=5.4,
            leading=6.25,
            pad_x=2.5,
            pad_y=1.45,
        )
        yl += 3.5
        yl = draw_note_box(c, MARGIN_X, yl, bw_l, spec["footnote"], font_size=5.35, leading=6.3)

        fx = spec["effects"]
        fx_rows = []
        for i in range(8):
            k1, t1, s1, p1 = fx[i]
            k2, t2, s2, p2 = fx[i + 8]
            fx_rows.append([f"`{k1}`", f"`{t1}`", s1, f"`{p1}`", f"`{k2}`", f"`{t2}`", s2, f"`{p2}`"])
        yr = draw_table(
            c,
            bx_r,
            yr,
            col_widths=[22.0, 22.0, 26.0, 113.0, 22.0, 22.0, 26.0, bw_r - 253.0],
            headers=["Key", "Tag", "Scp", "K1..K4", "Key", "Tag", "Scp", "K1..K4"],
            rows=fx_rows,
            font_size=5.3,
            head_size=5.4,
            leading=6.25,
            pad_x=2.4,
            pad_y=1.7,
        )
        y = max(yl, yr)
    else:
        bw_l = 404.0
        bx_r = MARGIN_X + bw_l + 10.0
        bw_r = CONTENT_W - bw_l - 10.0

        yl = draw_section_heading(c, MARGIN_X, y, "4. MIXER: 16 RGB PADS (TOP = < GREEN 1-8 / > TEAL 9-16)", bw_l)
        yr = draw_section_heading(c, bx_r, y, "5. SEQ (USB-MIDI): 16 RGB PADS (2x8)", bw_r)

        for r_idx, row_spec in enumerate(spec["mixer_pads_rows"]):
            yl = draw_pad_row_pdf(c, MARGIN_X, yl, bw_l, row_spec["pads"], pad_h=22.0)
            if r_idx < len(spec["mixer_pads_rows"]) - 1:
                yl += 2.8
        yl += 3.5
        yl = draw_note_box(c, MARGIN_X, yl, bw_l, spec["mixer_pads_note"], font_size=5.3, leading=6.25)

        yr = draw_pad_row_pdf(c, bx_r, yr, bw_r, spec["seq_pads"][:8], pad_h=23.0)
        yr += 3.2
        yr = draw_pad_row_pdf(c, bx_r, yr, bw_r, spec["seq_pads"][8:], pad_h=23.0)
        yr += 4.5
        yr = draw_note_box(c, bx_r, yr, bw_r, spec["seq_pads_note"], font_size=5.4, leading=6.4)
        y = max(yl, yr)

    # Overflow guard before footer
    footer_y = PAGE_H - MARGIN_Y - 7.0  # 579.0
    if y > footer_y - 3.0:
        raise RuntimeError(
            f"Layout overflow on {spec['id']} PDF: content bottom {y:.1f} pt > limit {footer_y - 3.0:.1f} pt"
        )

    c.line(MARGIN_X, footer_y, PAGE_W - MARGIN_X, footer_y, C_GRID, lw=0.5)
    c.text(
        MARGIN_X,
        footer_y + 7.5,
        f"SUM-1 {tag} · {spec['eyebrow_hw']} · MPL-2.0",
        font="F1",
        size=5.4,
        color=C_MUTED,
    )
    c.text(
        PAGE_W - MARGIN_X,
        footer_y + 7.5,
        "Docs & Online BBS (BLE/USB MIDI): https://sum-1.io/docs.html · https://sum-1.io/bbs/",
        font="F1",
        size=5.4,
        color=C_MUTED,
        align="right",
    )

    return c.build_pdf(spec["title"])


# ---------------------------------------------------------------------------
# Markdown Rendering
# ---------------------------------------------------------------------------
def render_inline_md(markup: str) -> str:
    out: list[str] = []
    for kind, txt in parse_runs(markup, for_pdf=False):
        if kind == "kbd":
            out.append(f"**{txt}**")
        elif kind == "code":
            out.append(f"`{txt}`")
        elif kind == "bold":
            out.append(f"**{txt}**")
        else:
            out.append(txt)
    return "".join(out)


def _md_cell(markup: str) -> str:
    return render_inline_md(markup).replace("|", "\\|").replace("\n", " ")


def render_markdown(spec: dict, version: str) -> str:
    tag = version if version.startswith("v") else f"v{version}"
    is_fm1 = spec["id"] == "fm1"
    lines: list[str] = [
        "<!-- Generated by scripts/gen_cheatsheets.py from scripts/cheatsheet_spec.py -->",
        f"# SUM-1 Hardware Cheatsheet — {spec['eyebrow_hw']} ({tag})",
        "",
        spec["md_intro"],
        "",
        "---",
        "",
        "## 1. Screen Flow & Always-On Controls",
        "",
        "```",
        spec["md_ascii_flow"],
        "```",
        "",
        f"| {spec['always_on']['col_label']} | Always / Global Behavior |",
        "| --- | --- |",
    ]
    for ctrl, desc in spec["always_on"]["rows"]:
        lines.append(f"| {_md_cell(ctrl)} | {_md_cell(desc)} |")

    lines.extend(["", "---", "", "## 2. How Controls Differ by Screen & Mode", ""])
    sm = spec["screen_matrix"]
    lines.append("| " + " | ".join(_md_cell(h) for h in sm["headers"]) + " |")
    lines.append("| " + " | ".join("---" for _ in sm["headers"]) + " |")
    for row in sm["rows"]:
        lines.append("| " + " | ".join(_md_cell(c) for c in row) + " |")

    lines.extend(["", "---", ""])
    if is_fm1:
        lines.extend([
            "## 3. 27-Key Map & All 16 Effects",
            "",
            "| Key Group | Notes | `MIXER` Action | LED States |",
            "| --- | --- | --- | --- |",
        ])
        for g, n, a, l in spec["key_map"]:
            lines.append(f"| {_md_cell(g)} | {_md_cell(n)} | {_md_cell(a)} | {_md_cell(l)} |")
        lines.extend([
            "",
            "| Key | Tag | Scope | K1..K4 | Key | Tag | Scope | K1..K4 |",
            "| --- | --- | --- | --- | --- | --- | --- | --- |",
        ])
        fx = spec["effects"]
        for i in range(8):
            k1, t1, s1, p1 = fx[i]
            k2, t2, s2, p2 = fx[i + 8]
            lines.append(f"| `{k1}` | `{t1}` | {s1} | `{p1}` | `{k2}` | `{t2}` | {s2} | `{p2}` |")
        lines.extend(["", f"*({render_inline_md(spec['footnote'])})*"])
    else:
        lines.extend(["## 3. 16 RGB Pad Layouts (2 × 8)", "", "### On `MIXER` (Home)"])
        lines.append("| Row | Pad 1 | Pad 2 | Pad 3 | Pad 4 | Pad 5 | Pad 6 | Pad 7 | Pad 8 |")
        lines.append("| --- | --- | --- | --- | --- | --- | --- | --- | --- |")
        row_labels = ["**Top (`<` Green)**", "**Top (`>` Teal)**", "**Bottom (Blue/Orange)**"]
        for r_idx, row_spec in enumerate(spec["mixer_pads_rows"]):
            cells = [f"**{t}** ({sub})" for t, sub, _ in row_spec["pads"]]
            lines.append(f"| {row_labels[r_idx]} | " + " | ".join(cells) + " |")
        lines.extend(["", render_inline_md(spec["mixer_pads_note"]), "", "### On `SEQ` (USB-MIDI Controller)"])
        lines.append("| Row | Pad 1 | Pad 2 | Pad 3 | Pad 4 | Pad 5 | Pad 6 | Pad 7 | Pad 8 |")
        lines.append("| --- | --- | --- | --- | --- | --- | --- | --- | --- |")
        r1 = [f"**{t}** ({sub})" for t, sub, _ in spec["seq_pads"][:8]]
        r2 = [f"**{t}** ({sub})" for t, sub, _ in spec["seq_pads"][8:]]
        lines.append("| **Top (`P1–4` / Ctrl)** | " + " | ".join(r1) + " |")
        lines.append("| **Bottom (`Bank` / Audio)** | " + " | ".join(r2) + " |")
        lines.extend(["", render_inline_md(spec["seq_pads_note"])])

    lines.extend(["", "---", "", spec["md_extra"], ""])
    return "\n".join(lines)


def generate_all(version: str, site_dir: str = SITE_DIR, docs_dir: str | None = DOCS_DIR) -> list[str]:
    assets_dir = os.path.join(site_dir, "assets")
    os.makedirs(site_dir, exist_ok=True)
    os.makedirs(assets_dir, exist_ok=True)
    if docs_dir:
        os.makedirs(docs_dir, exist_ok=True)

    written: list[str] = []
    for key in ("fm1", "smk37"):
        spec = spec_mod.SPECS[key]
        html_out = os.path.join(site_dir, spec["html_file"])
        with open(html_out, "w", encoding="utf-8") as f:
            f.write(render_html(spec, version))
        written.append(html_out)

        pdf_out = os.path.join(assets_dir, spec["pdf_file"])
        with open(pdf_out, "wb") as f:
            f.write(render_pdf(spec, version))
        written.append(pdf_out)

        if docs_dir:
            md_out = os.path.join(docs_dir, spec["md_file"])
            with open(md_out, "w", encoding="utf-8") as f:
                f.write(render_markdown(spec, version))
            written.append(md_out)
    return written


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate FM-1 and SMK-37 HTML, 1-page PDF & Markdown cheatsheets")
    ap.add_argument("--version", default="", help="Version string (defaults to pack_bbs.detect_version())")
    ap.add_argument("--out-site", default=SITE_DIR, help="Output site directory (default: site/)")
    ap.add_argument("--out-docs", default=DOCS_DIR, help="Output docs directory (default: docs/; empty to skip)")
    args = ap.parse_args()

    version = args.version or pack_bbs.detect_version()
    written = generate_all(version, site_dir=args.out_site, docs_dir=(args.out_docs or None))
    for path in written:
        rel = os.path.relpath(path, ROOT)
        sz = os.path.getsize(path)
        print(f"Wrote {rel} ({sz} B)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
