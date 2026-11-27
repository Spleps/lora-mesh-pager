"""Збирає зведений PDF пакета: README + розділи 01–06 → DOCX (python-docx) → PDF (LibreOffice).

Запуск із папки пакета:
    ~/.local/share/nr-report-venv/bin/python tools/build_pdf.py
Результат: «Логіка роботи плати v0.5.pdf» поруч із README. Проміжний DOCX видаляється.
Розуміє: заголовки #/##/###, таблиці |…|, списки «- » і «1. », картинки ![](…), **жирний**, `код`, [посилання](…).
"""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from docx import Document
from docx.enum.section import WD_ORIENT
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

PKG = Path(__file__).resolve().parent.parent
FILES = ["README.md", "01-blok-skhema.md", "02-zhyvlennia.md", "03-radio-sx1262.md",
         "04-mcu-interfeis.md", "05-alhorytm-proshyvky.md", "06-nedoliky-i-idei.md"]
OUT = PKG / "Логіка роботи плати v0.5.pdf"

doc = Document()
doc.core_properties.author = "Батрак Святослав"
doc.core_properties.title = "Логіка роботи плати LoRa-пейджера v0.5"
doc.core_properties.comments = ""
sec = doc.sections[0]
sec.page_height, sec.page_width = Cm(29.7), Cm(21)
for side in ("top_margin", "bottom_margin"):
    setattr(sec, side, Cm(1.8))
sec.left_margin = sec.right_margin = Cm(1.8)
st = doc.styles
st["Normal"].font.name = "Liberation Sans"
st["Normal"].font.size = Pt(10)
st["Normal"].paragraph_format.space_after = Pt(4)
for n, size in (("Title", 24), ("Heading 1", 17), ("Heading 2", 13), ("Heading 3", 11)):
    st[n].font.name = "Liberation Sans"
    st[n].font.size = Pt(size)
    st[n].font.color.rgb = RGBColor.from_string("16324F")
    st[n].paragraph_format.keep_with_next = True
f = sec.footer.paragraphs[0]
f.alignment = WD_ALIGN_PARAGRAPH.CENTER
fld = OxmlElement("w:fldSimple")
fld.set(qn("w:instr"), "PAGE")
f.add_run()._r.append(fld)
h = sec.header.paragraphs[0]
h.text = "LoRa mesh-пейджер • логіка роботи плати v0.5"
h.style = st["Caption"]

INLINE = re.compile(r"(\*\*[^*]+\*\*|`[^`]+`|\[[^\]]+\]\([^)]+\))")


def put(p, s):
    for part in INLINE.split(s):
        if not part:
            continue
        if part.startswith("**"):
            p.add_run(part[2:-2]).bold = True
        elif part.startswith("`"):
            r = p.add_run(part[1:-1])
            r.font.name = "Liberation Mono"
            r.font.size = Pt(9)
        elif part.startswith("["):
            p.add_run(re.match(r"\[([^\]]+)\]", part).group(1))
        else:
            p.add_run(part)
    return p


def shade(cell, color):
    tcpr = cell._tc.get_or_add_tcPr()
    sh = OxmlElement("w:shd")
    sh.set(qn("w:val"), "clear")
    sh.set(qn("w:fill"), color)
    tcpr.append(sh)


def table(rows):
    rows = [r for r in rows if not re.fullmatch(r"\|?[\s:|-]+\|?", r)]
    cells = [[c.strip() for c in r.strip().strip("|").split("|")] for r in rows]
    n = max(len(r) for r in cells)
    t = doc.add_table(rows=len(cells), cols=n)
    t.style = "Table Grid"
    t.autofit = False
    # ширина колонок пропорційна довжині тексту (корінь — щоб довгі не з'їдали все)
    weight = [max(len(r[j]) if j < len(r) else 1 for r in cells) ** 0.6 + 2 for j in range(n)]
    widths = [Cm(17.4 * w / sum(weight)) for w in weight]
    for j, col in enumerate(t.columns):
        col.width = widths[j]          # gridCol — його читає LibreOffice
    for row in t.rows:
        for j, c in enumerate(row.cells):
            c.width = widths[j]
    for i, r in enumerate(cells):
        for j in range(n):
            c = t.cell(i, j)
            c.paragraphs[0].paragraph_format.space_after = Pt(0)
            put(c.paragraphs[0], r[j] if j < len(r) else "")
            for run in c.paragraphs[0].runs:
                run.font.size = Pt(8.5)
                if i == 0:
                    run.bold = True
            if i == 0:
                shade(c, "E6EEF7")
    doc.add_paragraph()


def image(path, base):
    img = (base / path).resolve()
    if img.suffix.lower() == ".png" and img.exists():
        doc.add_picture(str(img), width=Cm(17.4))
        doc.paragraphs[-1].alignment = WD_ALIGN_PARAGRAPH.CENTER


def render(md, first):
    lines = md.read_text(encoding="utf-8").splitlines()
    if not first:
        doc.add_page_break()
    i = 0
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("```"):
            i += 1
            while i < len(lines) and not lines[i].startswith("```"):
                p = doc.add_paragraph()
                r = p.add_run(lines[i])
                r.font.name = "Liberation Mono"
                r.font.size = Pt(8.5)
                p.paragraph_format.space_after = Pt(0)
                i += 1
            i += 1
            continue
        if ln.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                rows.append(lines[i])
                i += 1
            table(rows)
            continue
        m = re.match(r"(#{1,3}) (.*)", ln)
        if m:
            lvl = len(m.group(1))
            doc.add_heading(m.group(2), level=0 if (first and lvl == 1) else lvl)
        elif (m := re.match(r"!\[[^\]]*\]\(([^)]+)\)", ln.strip())):
            image(m.group(1), md.parent)
        elif re.match(r"\s*- ", ln):
            p = put(doc.add_paragraph(style="List Bullet" if not ln.startswith("  ") else "List Bullet 2"),
                    re.sub(r"^\s*- ", "", ln))
            p.paragraph_format.space_after = Pt(1)
        elif (m := re.match(r"(\d+)\. (.*)", ln)):
            p = put(doc.add_paragraph(), f"{m.group(1)}. {m.group(2)}")
            p.paragraph_format.left_indent = Cm(0.6)
            p.paragraph_format.first_line_indent = Cm(-0.5)
            p.paragraph_format.space_after = Pt(1)
        elif ln.startswith("   ") and ln.strip():
            # продовження пункту списку
            put(doc.paragraphs[-1], " " + ln.strip())
        elif ln.strip():
            prev = lines[i - 1] if i else ""
            if prev.strip() and not re.match(r"(#|\||!\[|\s*- |\d+\. |```)", prev):
                put(doc.paragraphs[-1], " " + ln.strip())   # той самий абзац (м'який перенос у Markdown)
            else:
                put(doc.add_paragraph(), ln)
        i += 1


for k, name in enumerate(FILES):
    render(PKG / name, k == 0)

with tempfile.TemporaryDirectory() as tmp:
    docx = Path(tmp) / (OUT.stem + ".docx")
    doc.save(docx)
    subprocess.run(["soffice", "--headless", "--convert-to", "pdf", "--outdir", tmp, str(docx)],
                   check=True, capture_output=True)
    shutil.move(str(Path(tmp) / (OUT.stem + ".pdf")), OUT)
print("ok", OUT)
