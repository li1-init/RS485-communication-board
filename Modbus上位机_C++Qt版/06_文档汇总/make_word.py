#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把 06_文档汇总/上位机文档汇总.md 转成便于阅读的 Word 文档。

设计约束（按使用要求）：
  * 纯黑白色：所有文字黑色，无底色/无着色，表格线黑色；
  * 重点只用「黑色加粗」表达（Markdown 的 **粗体**）；
  * 字体统一：全文只用一种字体（默认 Microsoft YaHei / 微软雅黑）；
  * 字号统一：正文（含表格、代码块、提示块）统一 14pt，只有标题按层级放大
    （标题2 16pt / 标题1 20pt / 文档标题 24pt），否则导航层级无法体现；
  * 导航：标题使用 Word「标题 1 / 标题 2」样式（含大纲级别），导航窗格可跳章；
    正文前有可更新的目录域；页脚有页码。

用法：
    python make_word.py                # 由同目录的 .md 生成同名 .docx
    python make_word.py 输入.md 输出.docx

需要 python-docx。
"""
import re
import sys
from pathlib import Path

from docx import Document
from docx.enum.style import WD_STYLE_TYPE
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_LINE_SPACING
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

# ============================ 可调参数 ============================
BASE_FONT = "Microsoft YaHei"   # 全文唯一字体（中英文同族，避免混用两种字体）
TITLE_PT = 24.0                 # 文档大标题
H1_PT = 20.0                    # 一级标题（章）
H2_PT = 16.0                    # 二级标题（节）
H3_PT = 14.0                    # 三级标题（如有，与正文同号但加粗）
BODY_PT = 14.0                  # 正文 / 表格 / 代码块 / 提示块 —— 统一字号
FOOTER_PT = 12.0                # 页脚
LINE_SPACING = 1.45
BLACK = RGBColor(0x00, 0x00, 0x00)
INLINE_CODE_BOLD = True         # 行内 `代码` 是否加粗（重点用加粗表达；想更清爽可改 False）
CODE_BLOCK_BORDER = True        # 代码块是否加左侧黑色细线（便于与正文区分）
# =================================================================

SRC = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).with_name("上位机文档汇总.md")
DST = Path(sys.argv[2]) if len(sys.argv) > 2 else SRC.with_suffix(".docx")


def set_style_font(style, size, bold=None, font=BASE_FONT):
    style.font.size = Pt(size)
    if bold is not None:
        style.font.bold = bold
    style.font.color.rgb = BLACK
    style.font.name = font
    rpr = style.element.get_or_add_rPr()
    rfonts = rpr.find(qn("w:rFonts"))
    if rfonts is None:
        rfonts = OxmlElement("w:rFonts")
        rpr.insert(0, rfonts)
    for attr in ("w:ascii", "w:hAnsi", "w:eastAsia", "w:cs"):
        rfonts.set(qn(attr), font)


def set_outline_level(style, level):
    ppr = style.element.get_or_add_pPr()
    old = ppr.find(qn("w:outlineLvl"))
    if old is not None:
        ppr.remove(old)
    el = OxmlElement("w:outlineLvl")
    el.set(qn("w:val"), str(level - 1))
    ppr.append(el)


def set_left_border(style, size=8):
    ppr = style.element.get_or_add_pPr()
    old = ppr.find(qn("w:pBdr"))
    if old is not None:
        ppr.remove(old)
    pbdr = OxmlElement("w:pBdr")
    left = OxmlElement("w:left")
    left.set(qn("w:val"), "single")
    left.set(qn("w:sz"), str(size))
    left.set(qn("w:space"), "6")
    left.set(qn("w:color"), "000000")
    pbdr.append(left)
    ppr.append(pbdr)


def clear_borders(style):
    ppr = style.element.get_or_add_pPr()
    old = ppr.find(qn("w:pBdr"))
    if old is not None:
        ppr.remove(old)


def set_run(run, size, bold=False):
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.color.rgb = BLACK
    run.font.name = BASE_FONT
    rpr = run._element.get_or_add_rPr()
    rfonts = rpr.find(qn("w:rFonts"))
    if rfonts is None:
        rfonts = OxmlElement("w:rFonts")
        rpr.insert(0, rfonts)
    for attr in ("w:ascii", "w:hAnsi", "w:eastAsia", "w:cs"):
        rfonts.set(qn(attr), BASE_FONT)
    return run


INLINE = re.compile(r"(\*\*.+?\*\*|`[^`]+`)")


def add_inline(paragraph, text, size=BODY_PT, force_bold=False):
    """把 Markdown 行内语法转成纯黑文本：**粗体** -> 加粗；`代码` -> 按开关加粗。"""
    for token in INLINE.split(text):
        if not token:
            continue
        if token.startswith("**") and token.endswith("**") and len(token) > 4:
            set_run(paragraph.add_run(token[2:-2]), size, bold=True)
        elif token.startswith("`") and token.endswith("`") and len(token) > 2:
            set_run(paragraph.add_run(token[1:-1]), size, bold=INLINE_CODE_BOLD)
        else:
            set_run(paragraph.add_run(token), size, bold=force_bold)
    return paragraph


def repeat_header(row):
    trpr = row._tr.get_or_add_trPr()
    el = OxmlElement("w:tblHeader")
    el.set(qn("w:val"), "true")
    trpr.append(el)


def add_toc_field(document):
    label = document.add_paragraph()
    set_run(label.add_run("目录"), H2_PT, bold=True)
    label.paragraph_format.space_before = Pt(6)
    label.paragraph_format.space_after = Pt(4)
    paragraph = document.add_paragraph()
    paragraph.paragraph_format.space_after = Pt(10)
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), r' TOC \o "1-2" \h \z \u ')
    run = OxmlElement("w:r")
    rpr = OxmlElement("w:rPr")
    for tag, val in (("w:sz", str(int(BODY_PT * 2))), ("w:color", "000000")):
        el = OxmlElement(tag)
        el.set(qn("w:val"), val)
        rpr.append(el)
    run.append(rpr)
    text = OxmlElement("w:t")
    text.text = ("（目录域：若未自动生成，请在此处右键选择「更新域」或按 F9；"
                 "也可用「视图 → 导航窗格」按标题直接跳转）")
    run.append(text)
    fld.append(run)
    paragraph._p.append(fld)


def build():
    # 源文件是 UTF-8 带 BOM，必须用 utf-8-sig，否则首行标题会被 BOM 破坏
    lines = SRC.read_text(encoding="utf-8-sig").splitlines()
    document = Document()

    section = document.sections[0]
    section.page_width = Cm(21.0)
    section.page_height = Cm(29.7)
    section.top_margin = Cm(2.0)
    section.bottom_margin = Cm(2.0)
    section.left_margin = Cm(2.2)
    section.right_margin = Cm(2.2)

    normal = document.styles["Normal"]
    set_style_font(normal, BODY_PT)
    normal.paragraph_format.line_spacing_rule = WD_LINE_SPACING.MULTIPLE
    normal.paragraph_format.line_spacing = LINE_SPACING
    normal.paragraph_format.space_after = Pt(6)

    for name, size in (("Heading 1", H1_PT), ("Heading 2", H2_PT), ("Heading 3", H3_PT)):
        style = document.styles[name]
        set_style_font(style, size, bold=True)
        style.paragraph_format.keep_with_next = True
        style.paragraph_format.space_before = Pt(16 if name == "Heading 1" else 12)
        style.paragraph_format.space_after = Pt(8 if name == "Heading 1" else 6)
        style.paragraph_format.line_spacing = 1.2
        set_outline_level(style, int(name[-1]))

    title_style = document.styles["Title"]
    set_style_font(title_style, TITLE_PT, bold=True)
    clear_borders(title_style)

    quote_style = document.styles.add_style("提示块", WD_STYLE_TYPE.PARAGRAPH)
    quote_style.base_style = document.styles["Normal"]
    set_style_font(quote_style, BODY_PT)
    quote_style.paragraph_format.left_indent = Cm(0.5)
    quote_style.paragraph_format.space_after = Pt(6)
    set_left_border(quote_style, size=8)

    code_style = document.styles.add_style("代码块", WD_STYLE_TYPE.PARAGRAPH)
    code_style.base_style = document.styles["Normal"]
    set_style_font(code_style, BODY_PT)
    code_style.paragraph_format.left_indent = Cm(0.5)
    code_style.paragraph_format.line_spacing = 1.2
    code_style.paragraph_format.space_after = Pt(0)
    if CODE_BLOCK_BORDER:
        set_left_border(code_style, size=4)

    # 目录条目 / 超级链接：保持黑色（否则 Word 会把目录渲染成蓝色链接）
    for name, size in (("TOC 1", BODY_PT), ("TOC 2", BODY_PT)):
        try:
            toc_style = document.styles[name]
        except KeyError:
            toc_style = document.styles.add_style(name, WD_STYLE_TYPE.PARAGRAPH)
            toc_style.base_style = document.styles["Normal"]
        set_style_font(toc_style, size)
        toc_style.paragraph_format.space_after = Pt(2)
        toc_style.paragraph_format.line_spacing = 1.2
    for name in ("Hyperlink", "FollowedHyperlink"):
        try:
            link_style = document.styles[name]
        except KeyError:
            link_style = document.styles.add_style(name, WD_STYLE_TYPE.CHARACTER)
        link_style.font.color.rgb = BLACK
        link_style.font.underline = False

    footer_p = section.footer.paragraphs[0]
    footer_p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    set_run(footer_p.add_run("第 "), FOOTER_PT)
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), " PAGE ")
    footer_p._p.append(fld)
    set_run(footer_p.add_run(" 页　|　RS485 / Modbus RTU 上位机 · 文档汇总"), FOOTER_PT)

    def flush_paragraph(buffer):
        if not buffer:
            return
        text = " ".join(x.strip() for x in buffer).strip()
        buffer.clear()
        if text:
            add_inline(document.add_paragraph(), text)

    buffer = []
    table_rows = []
    in_code = False
    first_h1 = True

    def flush_table():
        if not table_rows:
            return
        rows = [r for r in table_rows if not re.fullmatch(r"\|[\s:\-|]+\|", r)]
        cells = [[c.strip() for c in r.strip().strip("|").split("|")] for r in rows]
        table_rows.clear()
        if not cells:
            return
        width = max(len(r) for r in cells)
        table = document.add_table(rows=len(cells), cols=width)
        table.style = "Table Grid"
        table.alignment = WD_TABLE_ALIGNMENT.CENTER
        for i, row in enumerate(cells):
            for j in range(width):
                cell = table.cell(i, j)
                cell.text = ""
                paragraph = cell.paragraphs[0]
                paragraph.paragraph_format.space_after = Pt(2)
                paragraph.paragraph_format.line_spacing = 1.2
                value = row[j] if j < len(row) else ""
                add_inline(paragraph, value, size=BODY_PT, force_bold=(i == 0))
        repeat_header(table.rows[0])
        document.add_paragraph().paragraph_format.space_after = Pt(2)

    for raw in lines:
        line = raw.rstrip()

        if line.strip().startswith("```"):
            flush_paragraph(buffer)
            flush_table()
            in_code = not in_code
            continue
        if in_code:
            paragraph = document.add_paragraph(style="代码块")
            set_run(paragraph.add_run(line if line else " "), BODY_PT)
            continue

        if line.startswith("|"):
            flush_paragraph(buffer)
            table_rows.append(line)
            continue
        flush_table()

        if line.startswith("### "):
            flush_paragraph(buffer)
            add_inline(document.add_heading(level=3), line[4:], size=H3_PT, force_bold=True)
        elif line.startswith("## "):
            flush_paragraph(buffer)
            add_inline(document.add_heading(level=2), line[3:], size=H2_PT, force_bold=True)
        elif line.startswith("# "):
            flush_paragraph(buffer)
            if first_h1:
                first_h1 = False
                title = document.add_heading(level=0)
                add_inline(title, line[2:], size=TITLE_PT, force_bold=True)
                add_toc_field(document)
            else:
                add_inline(document.add_heading(level=1), line[2:], size=H1_PT, force_bold=True)
        elif line.startswith("> "):
            flush_paragraph(buffer)
            add_inline(document.add_paragraph(style="提示块"), line[2:], size=BODY_PT)
        elif line.strip() == ">":
            flush_paragraph(buffer)
            document.add_paragraph(style="提示块")
        elif re.fullmatch(r"-{3,}", line.strip()):
            flush_paragraph(buffer)
        elif re.match(r"^\s*[-*] ", line):
            flush_paragraph(buffer)
            indent = len(line) - len(line.lstrip())
            paragraph = document.add_paragraph(style="List Bullet")
            paragraph.paragraph_format.left_indent = Cm(0.75 + (0.6 if indent >= 2 else 0))
            add_inline(paragraph, re.sub(r"^\s*[-*] ", "", line))
        elif re.match(r"^\s*\d+[.)] ", line):
            flush_paragraph(buffer)
            paragraph = document.add_paragraph()
            paragraph.paragraph_format.left_indent = Cm(1.1)
            paragraph.paragraph_format.first_line_indent = Cm(-0.55)
            add_inline(paragraph, line.strip())
        elif not line.strip():
            flush_paragraph(buffer)
        else:
            buffer.append(line)

    flush_paragraph(buffer)
    flush_table()

    settings = document.settings.element
    el = OxmlElement("w:updateFields")
    el.set(qn("w:val"), "true")
    settings.append(el)

    document.core_properties.title = "RS485 / Modbus RTU 上位机 · 文档汇总"
    document.core_properties.comments = "由 上位机文档汇总.md 生成（纯黑白、统一字体字号）"
    DST.parent.mkdir(parents=True, exist_ok=True)
    document.save(str(DST))
    print(f"saved: {DST}")


if __name__ == "__main__":
    build()
