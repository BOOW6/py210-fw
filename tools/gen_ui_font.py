#!/usr/bin/env python3
"""Generate the single unified C210 UI font table.

ASCII (0x20..0x7E) comes from the u8g2 6x10 font (u8g2_font_6x10_tr.c) and
covers/replaces the Fusion Pixel ASCII glyphs. Non-ASCII characters found in
the UI strings source come from the Fusion Pixel BDF (10px monospaced zh_hans).

Inputs:
  --bdf      Fusion Pixel BDF file
  --u8g2     C file containing the u8g2_font_6x10_tr byte array
  --strings  C source containing the UI string literals (UTF-8)
  --out      generated C file
"""

import argparse
import os
import re
import sys


def c_unescape(text):
    out = bytearray()
    i = 0
    while i < len(text):
        ch = text[i]
        if ch != "\\":
            out.extend(ch.encode("utf-8"))
            i += 1
            continue
        i += 1
        if i >= len(text):
            break
        ch = text[i]
        if ch in "01234567":
            j = i
            val = 0
            while j < len(text) and j < i + 3 and text[j] in "01234567":
                val = val * 8 + int(text[j], 8)
                j += 1
            out.append(val & 0xFF)
            i = j
        elif ch == "x":
            j = i + 1
            val = 0
            while j < len(text) and text[j] in "0123456789abcdefABCDEF":
                val = val * 16 + int(text[j], 16)
                j += 1
            out.append(val & 0xFF)
            i = j
        else:
            mapping = {"n": 10, "r": 13, "t": 9, "\\": 92, '"': 34, "'": 39, "0": 0}
            out.append(mapping.get(ch, ord(ch)))
            i += 1
    return bytes(out)


# ---------------------------------------------------------------------------
# u8g2 6x10 font decoding
# ---------------------------------------------------------------------------
def parse_u8g2_font(path):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        src = f.read()
    src = re.sub(r'U8G2_FONT_SECTION\("[^"]*"\)', "", src)
    body = src[src.index("=") + 1:]
    lits = re.findall(r'"((?:[^"\\]|\\.)*)"', body, re.S)
    data = b"".join(c_unescape(x) for x in lits)

    hdr = [data[i] for i in range(17)]
    (glyph_cnt, _bbx_mode, bits_per_0, bits_per_1, bcw, bch, bcx, bcy, bdx,
     _max_w, _max_h, _xoff, _yoff, ascent_A, _descent_g, _ascent_para,
     _descent_para) = hdr
    start_upper = (data[17] << 8) | data[18]
    start_lower = (data[19] << 8) | data[20]

    def glyph_ptr(enc):
        off = 23
        if enc >= ord("a"):
            off += start_lower
        elif enc >= ord("A"):
            off += start_upper
        while True:
            size = data[off + 1]
            if size == 0:
                return None
            if data[off] == enc:
                return off + 2
            off += size

    def decode(enc):
        pos = glyph_ptr(enc)
        if pos is None:
            return None
        bit = 0

        def get_unsigned(cnt):
            nonlocal pos, bit
            val = data[pos] >> bit
            nxt = bit + cnt
            if nxt >= 8:
                shift = 8 - bit
                pos += 1
                val |= (data[pos] << shift) & 0xFF
                nxt -= 8
            val &= (1 << cnt) - 1
            bit = nxt
            return val

        def get_signed(cnt):
            v = get_unsigned(cnt)
            return v - (1 << (cnt - 1))

        w = get_unsigned(bcw)
        h = get_unsigned(bch)
        xoff = get_signed(bcx)
        yoff = get_signed(bcy)
        adv = get_signed(bdx)

        pixels = [[0] * w for _ in range(h)]
        lx = 0
        ly = 0

        def decode_len(length, is_fg):
            nonlocal lx, ly
            cnt = length
            while cnt > 0:
                rem = w - lx
                cur = cnt if cnt < rem else rem
                if is_fg and cur > 0 and ly < h:
                    for i in range(cur):
                        if lx + i < w:
                            pixels[ly][lx + i] = 1
                cnt -= cur
                if cur == rem:
                    lx = 0
                    ly += 1
                else:
                    lx += cur

        if w > 0:
            while True:
                a = get_unsigned(bits_per_0)
                b = get_unsigned(bits_per_1)
                while True:
                    decode_len(a, 0)
                    decode_len(b, 1)
                    if get_unsigned(1) == 0:
                        break
                if ly >= h:
                    break
        return w, h, xoff, yoff, adv, pixels

    # u8g2 FontPosTop reference: font_ref_ascent + 1 (height mode TEXT)
    vref_top = ascent_A + 1
    result = {}
    for cp in range(0x20, 0x7F):
        dec = decode(cp)
        if dec is None:
            continue
        w, h, xoff, yoff, adv, pixels = dec
        top = vref_top - (h + yoff)
        # Bake horizontal offset into the bitmap.
        if w > 0 and xoff != 0:
            new_w = w + xoff if xoff > 0 else w + xoff
            if new_w <= 0:
                pixels = []
                w = 0
            else:
                shifted = [[0] * new_w for _ in range(h)]
                for r in range(h):
                    for c in range(w):
                        nc = c + xoff
                        if 0 <= nc < new_w:
                            shifted[r][nc] = pixels[r][c]
                pixels = shifted
                w = new_w
        result[cp] = (adv, top, w, h, pixels)
    return result


# ---------------------------------------------------------------------------
# BDF parsing (Fusion Pixel)
# ---------------------------------------------------------------------------
def parse_bdf(path):
    ascent = descent = None
    glyphs = {}
    cur = False
    enc = None
    dwidth = None
    bbx = None
    rows = []
    in_bitmap = False
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\n")
            if line.startswith("FONT_ASCENT "):
                ascent = int(line.split()[1])
            elif line.startswith("FONT_DESCENT "):
                descent = int(line.split()[1])
            elif line.startswith("STARTCHAR"):
                cur = True
                enc = None
                dwidth = None
                bbx = None
                rows = []
                in_bitmap = False
            elif cur and line.startswith("ENCODING "):
                enc = int(line.split()[1])
            elif cur and line.startswith("DWIDTH "):
                dwidth = int(line.split()[1])
            elif cur and line.startswith("BBX "):
                bbx = tuple(int(x) for x in line.split()[1:5])
            elif cur and line.strip() == "BITMAP":
                in_bitmap = True
            elif cur and line.strip() == "ENDCHAR":
                if enc is not None and bbx is not None and dwidth is not None:
                    glyphs[enc] = (dwidth, bbx, rows)
                cur = False
                in_bitmap = False
            elif cur and in_bitmap:
                rows.append(line.strip())
    if ascent is None or descent is None:
        raise SystemExit(f"missing FONT_ASCENT/DESCENT in {path}")
    return ascent, descent, glyphs


def bdf_pixels(width, rows, height):
    pixels = []
    for r in range(height):
        row = [0] * width
        if r < len(rows) and rows[r]:
            val = int(rows[r], 16)
            nbits = len(rows[r]) * 4
            for col in range(width):
                if col < nbits and ((val >> (nbits - 1 - col)) & 1):
                    row[col] = 1
        pixels.append(row)
    return pixels


def collect_chars(strings_path):
    """Collect characters from C string literals in the strings file plus the
    characters listed in its "ui-generated-chars:" comment."""
    with open(strings_path, "rb") as f:
        text = f.read().decode("utf-8")
    chars = set()
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', text):
        lit = m.group(1)
        i = 0
        while i < len(lit):
            ch = lit[i]
            if ch == "\\" and i + 1 < len(lit):
                i += 2
                continue
            chars.add(ord(ch))
            i += 1
    m = re.search(r"ui-generated-chars:\s*([^\n]*?)\s*\*/", text)
    if m:
        for ch in m.group(1).strip():
            chars.add(ord(ch))
    return chars


def pack_pixels(width, height, pixels):
    nbytes = (width + 7) // 8
    out = bytearray()
    for r in range(height):
        packed = bytearray(nbytes)
        for col in range(width):
            if pixels[r][col]:
                packed[col // 8] |= 0x80 >> (col % 8)
        out.extend(packed)
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bdf", required=True)
    ap.add_argument("--u8g2", required=True)
    ap.add_argument("--strings", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    u8g2_glyphs = parse_u8g2_font(args.u8g2)
    ascent, descent, bdf_glyphs = parse_bdf(args.bdf)
    line_height = max(ascent + descent, 10)

    glyph_data = {}  # cp -> (advance, top, width, height, byte_rows)

    needed = sorted(collect_chars(args.strings))
    ascii_cps = [cp for cp in needed if 0x20 <= cp <= 0x7E]
    non_ascii_cps = [cp for cp in needed if cp >= 0x80]

    # ASCII from u8g2 6x10 font (overrides Fusion ASCII).
    for cp in ascii_cps:
        if cp not in u8g2_glyphs:
            print(f"warning: u8g2 glyph missing for U+{cp:04X}", file=sys.stderr)
            continue
        adv, top, w, h, pixels = u8g2_glyphs[cp]
        if top < 0:
            print(f"warning: u8g2 glyph U+{cp:04X} top={top}, clamped", file=sys.stderr)
            top = 0
        if top + h > line_height:
            print(f"warning: u8g2 glyph U+{cp:04X} exceeds line height", file=sys.stderr)
        glyph_data[cp] = (adv, top, w, h, pack_pixels(w, h, pixels) if w > 0 and h > 0 else b"")

    # Non-ASCII from Fusion Pixel BDF.
    for cp in non_ascii_cps:
        if cp not in bdf_glyphs:
            print(f"warning: BDF glyph missing for U+{cp:04X}", file=sys.stderr)
            continue
        dwidth, (w, h, xoff, yoff), rows = bdf_glyphs[cp]
        top = ascent - (yoff + h)
        if top < 0:
            top = 0
        pixels = bdf_pixels(w, rows, h)
        glyph_data[cp] = (dwidth, top, w, h, pack_pixels(w, h, pixels))

    blob = bytearray()
    table = []
    for cp in sorted(glyph_data):
        adv, top, w, h, data = glyph_data[cp]
        offset = len(blob)
        blob.extend(data)
        table.append((cp, offset, adv, top, w, h))

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    out = []
    out.append("/* Generated by tools/gen_ui_font.py. Do not edit. */")
    out.append(f"/* ASCII: u8g2_font_6x10_tr ({os.path.basename(args.u8g2)}) */")
    out.append(f"/* Non-ASCII: {os.path.basename(args.bdf)} (ascent={ascent} descent={descent}) */")
    out.append(f"/* Glyphs: {len(table)}, bitmap bytes: {len(blob)} */")
    out.append('#include "ui_font.h"')
    out.append("")
    out.append(f"const uint16_t ui_font_line_height = {line_height}u;")
    out.append(f"const uint16_t ui_font_glyph_count = {len(table)}u;")
    out.append("const ui_font_glyph_t ui_font_glyphs[] = {")
    for cp, offset, adv, top, w, h in table:
        out.append(f"    {{0x{cp:04X}u, {offset}u, {adv}u, {top}u, {w}u, {h}u}},")
    out.append("};")
    out.append("")
    out.append("const uint8_t ui_font_bitmap[] = {")
    for i in range(0, len(blob), 16):
        chunk = blob[i:i + 16]
        out.append("    " + ", ".join(f"0x{b:02X}u" for b in chunk) + ",")
    if not blob:
        out.append("    0u")
    out.append("};")
    out.append("")
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))
    print(f"ui_font: {len(table)} glyphs, {len(blob)} bitmap bytes -> {args.out}")


if __name__ == "__main__":
    main()
