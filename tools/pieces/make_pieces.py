#!/usr/bin/env python3
"""Draws the chess pieces of "toto" and writes them to cli/piece_images.hpp.

    pip install cairosvg pillow
    python3 tools/pieces/make_pieces.py

Every dot is one byte: brightness in the high half, opacity in the low half.
Equal dots in a row are stored as (count, dot).
"""

import io
from pathlib import Path

import cairosvg
from PIL import Image

SIZE = 128
OUTPUT = Path(__file__).resolve().parent.parent.parent / "cli" / "piece_images.hpp"

BASE = '<path class="body" d="M25 89H75a4 4 0 0 0 4-4v-2a7 7 0 0 0-7-7H28a7 7 0 0 0-7 7v2a4 4 0 0 0 4 4z"/>'
# class "body" is filled and outlined, "line" is a thin inner line, "eye" a dot
SHAPES = {
    "p": """<path class="body" d="M43 46C43 60 37 68 30 76H70C63 68 57 60 57 46z"/>
            <circle class="body" cx="50" cy="31" r="13.5"/>
            <path class="body" d="M39 44.5h22a3 3 0 0 1 0 6H39a3 3 0 0 1 0-6z"/>""",
    "r": """<path class="body" d="M37 42H63L67 76H33z"/>
            <path class="body" d="M28 17h11v7h6v-7h10v7h6v-7h11v18l-8 8H36l-8-8z"/>
            <path class="line" d="M37 43H63"/>""",
    "b": """<path class="body" d="M42 58C42 67 36 72 30 76H70C64 72 58 67 58 58z"/>
            <circle class="body" cx="50" cy="15" r="5"/>
            <path class="body" d="M50 19.5C67 31 71 46 62 56H38C29 46 33 31 50 19.5z"/>
            <path class="line" d="M57 31L50 42"/>
            <path class="body" d="M37 54.5h26a3 3 0 0 1 0 6H37a3 3 0 0 1 0-6z"/>""",
    "n": """<path class="body" d="M31 76C31 62 47 57 48 45C42 50 36 49 31.5 54.5C28 59 19 57 19 50C19 44 27 38 29.5 30
                                 C31 24 36 20.5 41 19L42 10L51 17C69 19 78 40 74 76z"/>
            <circle class="eye" cx="39" cy="31" r="2.6"/>
            <path class="line" d="M56 25C65 31 69 46 67.5 68"/>""",
    "q": """<path class="body" d="M26 60L18 31L33 47L34 23L45 45L50 19L55 45L66 23L67 47L82 31L74 60C72 66 71 70 72 76H28C29 70 28 66 26 60z"/>
            <circle class="body" cx="18" cy="28" r="4.5"/><circle class="body" cx="34" cy="20" r="4.5"/>
            <circle class="body" cx="50" cy="15.5" r="4.5"/><circle class="body" cx="66" cy="20" r="4.5"/>
            <circle class="body" cx="82" cy="28" r="4.5"/>
            <path class="line" d="M29 63C42 59 58 59 71 63"/>""",
    "k": """<path class="cross" d="M50 8V24M43 14.5H57"/>CROSS
            <path class="body" d="M50 22C58 28 57 36 50 46C43 36 42 28 50 22z"/>
            <path class="body" d="M50 45C54 27 85 25 83 46C82 57 73 62 72 76H28C27 62 18 57 17 46C15 25 46 27 50 45z"/>
            <path class="line" d="M50 46V60M30 65C42 60 58 60 70 65"/>""",
}


def svg(piece):
    white = piece.isupper()
    fill, outline, line = ("#fbfbfb", "#242424", "#242424") if white else ("#303030", "#080808", "#cccccc")
    # a white cross needs an outline as well
    cross = f'<path d="M50 9V23M44 14.5H56" stroke="{fill}" stroke-width="2.6"/>' if white else ""
    return f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="3 1 94 94" width="{SIZE}" height="{SIZE}"
        stroke-linejoin="round" stroke-linecap="round"><style>
        .body {{ fill: {fill}; stroke: {outline}; stroke-width: 3.2 }}
        .line {{ fill: none; stroke: {line}; stroke-width: 2.4 }}
        .eye {{ fill: {line} }}
        .cross {{ fill: none; stroke: {outline}; stroke-width: {6.5 if white else 5} }}
        </style>{SHAPES[piece.lower()].replace("CROSS", cross)}{BASE}</svg>"""


def runs(piece):
    picture = Image.open(io.BytesIO(cairosvg.svg2png(svg(piece).encode()))).convert("RGBA")
    result = []
    data = picture.tobytes()
    for red, opacity in zip(data[0::4], data[3::4]):
        alpha = round(opacity / 17)
        dot = round(red / 17) << 4 | alpha if alpha else 0
        if result and result[-1][1] == dot and result[-1][0] < 255:
            result[-1][0] += 1
        else:
            result.append([1, dot])
    return [value for run in result for value in run]


def main():
    text = "// Made by tools/pieces/make_pieces.py, which explains the format. Don't edit by hand.\n#pragma once\n\n"
    text += f"constexpr int piece_image_size = {SIZE};\n\n"
    names = []
    for piece in "PRNBQKprnbqk":
        name = ("white_" if piece.isupper() else "black_") + piece.lower()
        names.append((piece, name))
        values = runs(piece)
        lines, line = [], "   "
        for value in values:
            if len(line) + len(str(value)) + 2 > 118:
                lines.append(line)
                line = "   "
            line += f" {value},"
        text += f"constexpr unsigned char {name}[] = {{\n" + "\n".join(lines + [line]) + "\n};\n\n"
    text += "struct PieceImage\n{\n    char piece;\n    const unsigned char *runs;\n    int length;\n};\n\n"
    text += "constexpr PieceImage piece_images[] = {\n"
    text += "".join(f"    {{'{piece}', {name}, sizeof({name})}},\n" for piece, name in names) + "};\n"
    OUTPUT.write_text(text)


if __name__ == "__main__":
    main()
