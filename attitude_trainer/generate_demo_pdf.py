#!/usr/bin/env python3

from pathlib import Path

from reportlab.lib.enums import TA_CENTER
from reportlab.lib.pagesizes import letter
from reportlab.lib.styles import ParagraphStyle, getSampleStyleSheet
from reportlab.lib.units import inch
from reportlab.platypus import (
    PageBreak,
    Paragraph,
    SimpleDocTemplate,
    Spacer,
)


def make_pdf(markdown_path: Path, pdf_path: Path) -> None:
    document = SimpleDocTemplate(
        str(pdf_path),
        pagesize=letter,
        rightMargin=0.65 * inch,
        leftMargin=0.65 * inch,
        topMargin=0.55 * inch,
        bottomMargin=0.55 * inch,
        title="Aircraft Attitude Trainer - Partial Demo Guide",
    )

    styles = getSampleStyleSheet()
    title_style = ParagraphStyle(
        "DemoTitle",
        parent=styles["Title"],
        alignment=TA_CENTER,
        fontSize=20,
        leading=23,
        spaceAfter=10,
    )
    heading_style = ParagraphStyle(
        "DemoHeading",
        parent=styles["Heading2"],
        fontSize=12,
        leading=14,
        textColor="#1F4E79",
        spaceBefore=8,
        spaceAfter=4,
    )
    body_style = ParagraphStyle(
        "DemoBody",
        parent=styles["BodyText"],
        fontSize=9,
        leading=11,
        spaceAfter=4,
    )
    code_style = ParagraphStyle(
        "DemoCode",
        parent=styles["Code"],
        fontName="Courier",
        fontSize=8,
        leading=9,
        leftIndent=12,
        rightIndent=12,
        borderPadding=5,
        borderColor="#B7C9DD",
        borderWidth=0.5,
        backColor="#F4F7FA",
    )

    story = []
    lines = markdown_path.read_text(encoding="utf-8").splitlines()

    for line in lines:
        if not line:
            continue
        if line.startswith("# "):
            story.append(Paragraph(line[2:], title_style))
        elif line.startswith("## "):
            story.append(Paragraph(line[3:], heading_style))
        elif line.startswith("```"):
            continue
        elif line.startswith("|"):
            continue
        elif line.startswith("- ") or line.startswith("1. "):
            story.append(Paragraph(line, body_style))
        elif line.startswith("---"):
            story.append(Spacer(1, 6))
        else:
            story.append(Paragraph(line, body_style))

    document.build(story)


if __name__ == "__main__":
    source = Path(__file__).with_name("partial_demo_guide.md")
    destination = source.with_suffix(".pdf")
    make_pdf(source, destination)
    print(destination)
