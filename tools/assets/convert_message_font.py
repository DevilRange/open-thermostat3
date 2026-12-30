#!/usr/bin/env python3
"""Converts "Font4" of LovyanGFX, the font of the message before a restart, into an LVGL 8 font.

    python3 -I tools/assets/convert_message_font.py

Reads third_party/lovyangfx_font4/Font32rle.h, writes firmware/components/screen/fonts/ot3_font4.c. The result is committed, so this runs only when
the source changes. The font has 1 bit per pixel and stays the same pixel by pixel. Characters U+0020 to U+007E.
"""
import os, re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SOURCE = os.path.join(ROOT, 'third_party', 'lovyangfx_font4', 'Font32rle.h')
OUT = os.path.join(ROOT, 'firmware', 'components', 'screen', 'fonts', 'ot3_font4.c')
FIRST, COUNT, HEIGHT, BASE_LINE = 32, 95, 26, 19   # the source has one more character, U+007F, which is not used


def numbers(text):
    return [int(n, 0) for n in re.findall(r'0x[0-9A-Fa-f]+|\d+', re.sub(r'//.*', '', text))]


def read_source():
    """Returns [(width, rows of 0 and 1)] for every character."""
    with open(SOURCE) as f:
        text = f.read()
    for name, value in (('nr_chrs', COUNT + 1), ('chr_hgt', HEIGHT), ('baseline', BASE_LINE), ('firstchr', FIRST)):
        if not re.search(rf'#define {name}_f32 {value}\b', text):
            raise ValueError(f'{name}: not {value}')
    widths = numbers(re.search(r'widtbl_f32\[96\] =(.*?)\};', text, re.S).group(1))
    drawings = {int(code, 16): numbers(body) for code, body in re.findall(r'chr_f32_([0-9A-F]{2})\[\] =\s*\{(.*?)\};', text, re.S)}
    glyphs = []
    for code, width in zip(range(FIRST, FIRST + COUNT), widths):
        # Runs of equal pixels, row by row: bit 7 = letter or background, the rest = length - 1.
        pixels = [run >> 7 for run in drawings[code] for _ in range((run & 0x7F) + 1)]
        if len(pixels) != width * HEIGHT:
            raise ValueError(f'U+{code:04X}: {len(pixels)} pixels instead of {width * HEIGHT}')
        glyphs.append((width, [pixels[y * width:(y + 1) * width] for y in range(HEIGHT)]))
    return glyphs


def cut(rows):
    """Returns the drawn area as (x, y, rows); without a pixel (0, 0, [])."""
    ys = [y for y, row in enumerate(rows) if any(row)]
    if not ys:
        return 0, 0, []
    xs = [x for x in range(len(rows[0])) if any(row[x] for row in rows)]
    return xs[0], ys[0], [row[xs[0]:xs[-1] + 1] for row in rows[ys[0]:ys[-1] + 1]]


def main():
    size, lines, entries = 0, '', '    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0},\n'
    for width, rows in read_source():
        x, y, box = cut(rows)
        bits = ''.join(str(p) for row in box for p in row)
        packed = [int(bits[i:i + 8].ljust(8, '0'), 2) for i in range(0, len(bits), 8)]
        entries += (f'    {{.bitmap_index = {size}, .adv_w = {width * 16}, .box_w = {len(box[0]) if box else 0}, .box_h = {len(box)}, .ofs_x = {x}, '
                    f'.ofs_y = {BASE_LINE - y - len(box) if box else 0}}},\n')
        lines += '    ' + ','.join(map(str, packed)) + ',\n' if packed else ''
        size += len(packed)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', newline='\n') as f:
        f.write('/* Made by tools/assets/convert_message_font.py from Font4 of LovyanGFX 1.2.26, which has it from TFT_eSPI: FreeBSD licence,\n'
                '   copyright (c) 2020 Bodmer; whole text in third_party/lovyangfx_font4/license.txt. Do not edit. */\n#include "ot3_font4.h"\n\n'
                f'static const LV_ATTRIBUTE_LARGE_CONST uint8_t bitmap[] = {{\n{lines}}};\n\n'
                f'static const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {{\n{entries}}};\n\n'
                'static const lv_font_fmt_txt_cmap_t cmaps[] = {\n'
                f'    {{.range_start = {FIRST}, .range_length = {COUNT}, .glyph_id_start = 1, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}},\n}};\n\n'
                'static lv_font_fmt_txt_glyph_cache_t cache;\nstatic const lv_font_fmt_txt_dsc_t font_dsc = {\n    .glyph_bitmap = bitmap,\n'
                '    .glyph_dsc = glyphs,\n    .cmaps = cmaps,\n    .cmap_num = 1,\n    .bpp = 1,\n    .cache = &cache,\n};\n\n'
                'const lv_font_t ot3_font4 = {\n    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n'
                '    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n'
                f'    .line_height = {HEIGHT},\n    .base_line = {HEIGHT - BASE_LINE},\n    .subpx = LV_FONT_SUBPX_NONE,\n    .dsc = &font_dsc,\n}};\n')


if __name__ == '__main__':
    main()
