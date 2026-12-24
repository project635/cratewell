#!/usr/bin/env python3
"""Builds the .txt and .pdf versions of every documentation .md file.

Usage:  python3 tools/build_docs.py
Needs:  pandoc and wkhtmltopdf on PATH.

PDF style (LowKei house style): black body text (#111), dark code blocks
(#1a1d27) with white text, dark navy table headers.
"""

import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
DOCS = [ROOT / "README.md"]

CSS = """
body { font-family: 'Segoe UI', 'Helvetica Neue', Arial, sans-serif; color: #111; font-size: 11pt;
       line-height: 1.45; margin: 0 6px; }
h1 { font-size: 22pt; border-bottom: 3px solid #9a5200; padding-bottom: 4px; margin-top: 0; }
h2 { font-size: 15pt; margin-top: 22px; border-bottom: 1px solid #c9cfd5; padding-bottom: 2px; }
h3 { font-size: 12.5pt; }
a { color: #0b4f8a; }
code { font-family: Consolas, 'Courier New', monospace; background: #eef1f3; color: #111;
       padding: 1px 4px; border-radius: 3px; font-size: 9.5pt; }
pre { background: #1a1d27; color: #ffffff; padding: 10px 12px; border-radius: 5px;
      font-size: 9pt; line-height: 1.35; white-space: pre-wrap; }
pre code { background: transparent; color: #ffffff; padding: 0; }
table { border-collapse: collapse; width: 100%; margin: 10px 0; font-size: 9.8pt; page-break-inside: auto; }
tr { page-break-inside: avoid; }
th { background: #14213d; color: #ffffff; text-align: left; padding: 6px 8px; }
td { border-bottom: 1px solid #d5dbe0; padding: 5px 8px; vertical-align: top; }
blockquote { border-left: 4px solid #9a5200; margin: 10px 0; padding: 4px 12px; background: #fdf3e4; }
img { max-width: 100%; border: 1px solid #c9cfd5; border-radius: 4px; }
hr { border: none; border-top: 1px solid #c9cfd5; margin: 18px 0; }
"""


def build(md: pathlib.Path) -> None:
    txt = md.with_suffix(".txt")
    pdf = md.with_suffix(".pdf")
    subprocess.run(["pandoc", str(md), "-f", "gfm", "-t", "plain", "--wrap=auto", "--columns=100", "-o", str(txt)],
                   check=True)

    with tempfile.TemporaryDirectory() as tmp:
        css = pathlib.Path(tmp) / "style.css"
        css.write_text(CSS, encoding="utf-8")
        html = pathlib.Path(tmp) / "doc.html"
        subprocess.run(["pandoc", str(md), "-f", "gfm", "-t", "html5", "--standalone", "--embed-resources",
                        "--css", str(css), "--metadata", "pagetitle=" + md.stem, "-o", str(html)], check=True)
        subprocess.run(["wkhtmltopdf", "--quiet", "--enable-local-file-access", "--page-size", "Letter",
                        "--margin-top", "16mm", "--margin-bottom", "16mm", "--margin-left", "15mm",
                        "--margin-right", "15mm",
                        str(html), str(pdf)], check=True)
    print(f"built {txt.relative_to(ROOT)} and {pdf.relative_to(ROOT)}")


if __name__ == "__main__":
    for doc in DOCS:
        build(doc)
