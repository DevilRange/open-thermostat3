#!/usr/bin/env python3
"""Makes the free icons and the large digits of the screen as LVGL 8 sources.

    python3 -I tools/assets/make_public_assets.py icons
    python3 -I tools/assets/make_public_assets.py digits PATH/lv_font_conv.js

The results are committed, so this runs only when the table below or a source changes. "icons" needs pycairo; "digits" needs node and lv_font_conv
1.5.3 (npm). Sources, versions and licences: third_party/README.md. One line of pixels or one glyph per line of the output.
"""
import math, os, re, subprocess, sys, tempfile
import xml.etree.ElementTree as ET

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SOURCES = os.path.join(ROOT, 'third_party')
OWN = os.path.join(ROOT, 'tools', 'assets')
DIGITS = os.path.join(ROOT, 'third_party', 'tex-gyre-heros', 'texgyreheros-regular.otf')
OUT = os.path.join(ROOT, 'firmware', 'components', 'screen', 'assets')
PREFIX = 'ot3_'

# Folder in third_party/ and licence of each icon set; 'shapes' lies in tools/assets/.
SETS = {
    'basil': 'CC BY 4.0', 'boxicons': 'MIT', 'energy-icons': 'MIT', 'fluent-icons': 'MIT', 'keyline-icons': 'MIT', 'lucide-screen': 'ISC', 'mage-icons': 'Apache 2.0',
    'material-icons': 'Apache 2.0', 'noto-emoji': 'OFL 1.1', 'opentherm': 'trademark of the OpenTherm Association', 'phosphor': 'MIT',
    'shapes': 'own simple shapes, fitted to the original in size and place; licence of this project', 'vk-icons': 'MIT',
}
# name: (icon set, icon, width and height in pixels, box). The icon is made as large as fits into the box (x, y, width, height) and centred there.
# The boxes are the drawn areas of the original's icons, so ours have the same size and place.
ICONS = {
    'icon_cool': ('energy-icons', 'snowflake-20-fitted', 48, (2.5, -0.469, 42.996, 48.938)),
    'icon_heat': ('basil', 'fire-solid-cut', 48, (14.25, 9.914, 19.367, 29.438)),
    'icon_manual': ('vk-icons', 'hand_20-fitted', 48, (11.859, 7.664, 24.676, 32.344)),
    'icon_off': ('shapes', 'icon_off', 48, (9.664, 8.137, 28.684, 31.789)),
    'icon_water': ('noto-emoji', 'u1fa78-fitted', 48, (13.008, 5.805, 22.023, 32.66)),
    'icon_menu': ('phosphor', 'list-fitted', 48, (7.965, 12.426, 32.07, 23.074)),
    'icon_add': ('phosphor', 'plus-circle', 48, (8, 8, 32, 32)),
    'icon_delete': ('fluent-icons', 'dismiss-circle-32-regular', 48, (8, 8, 32, 32)),
    'icon_refresh': ('shapes', 'icon_refresh', 48, (8.086, 10.531, 31.828, 26.969)),
    'arrow_left': ('lucide-screen', 'chevron-left-fitted', 56, (18.883, 12.203, 18.27, 31.594)),
    'arrow_right': ('lucide-screen', 'chevron-right-fitted', 56, (18.848, 12.23, 18.305, 31.539)),
    'sensor_builtin': ('phosphor', 'cpu-bold', 64, (2, 2, 60, 60)),
    'sensor_external': ('keyline-icons', 'cable', 64, (2, 2, 60, 60)),
    'sensor_mqtt': ('material-icons', 'wb_cloudy-mqtt', 64, (0.777, 11.051, 62.82, 41.82)),
    'sensor_bluetooth': ('shapes', 'sensor_bluetooth', 64, (13.805, 2.078, 35.801, 59.852)),
    'menu_schedule': ('boxicons', 'calendar-time-five', 64, (2.754, 0.98, 58.57, 60.32)),
    'menu_wifi': ('shapes', 'menu_wifi', 64, (0.199, 6.895, 63.91, 50.387)),
    'menu_display': ('material-icons', 'settings_brightness', 64, (2, 8, 60, 48)),
    'menu_sysinfo': ('shapes', 'menu_sysinfo', 64, (4.957, 5.973, 54.059, 54.059)),
    'menu_reset': ('mage-icons', 'refresh-reverse-fitted', 64, (5.457, 0.758, 53.086, 61.637)),
    'bar_wifi': ('shapes', 'bar_wifi', 16, (0.105, 2.105, 15.797, 11.934)),
    'bar_bluetooth': ('shapes', 'bar_bluetooth', 16, (3.047, -0.387, 9.824, 16.723)),
    'bar_opentherm': ('opentherm', 'opentherm-fitted', 16, (0.723, -0.172, 15.156, 16.34)),
}
# name: (pixels, line height, base line); 8 bit per pixel, U+0020-7E and U+00B0
FONTS = {'digits_large': (72, 72, 15)}


def path_steps(text):
    """Yields (command, numbers) of an SVG path; repeated number groups are separate steps. Arc flags may be written without a space."""
    count = {'m': 2, 'l': 2, 'h': 1, 'v': 1, 'c': 6, 's': 4, 'q': 4, 't': 2, 'a': 7, 'z': 0}
    pos, command = 0, ''
    skip, letter = re.compile(r'[\s,]*'), re.compile(r'[A-Za-z]')
    number, flag = re.compile(r'[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?'), re.compile(r'[01]')
    while (pos := skip.match(text, pos).end()) < len(text):
        if letter.match(text, pos):
            command, pos = text[pos], pos + 1
        values = []
        for i in range(count[command.lower()]):
            found = (flag if command in 'aA' and i in (3, 4) else number).match(text, skip.match(text, pos).end())
            values.append(float(found.group()))
            pos = found.end()
        yield command, values
        command = {'m': 'l', 'M': 'L'}.get(command, command)


def draw_arc(cr, start, values):
    """SVG elliptical arc (circles only, which is all these icons use)."""
    rx, ry, _turn, large, sweep, x2, y2 = values
    if rx != ry:
        raise ValueError('ellipse in a path')
    (x1, y1), distance = start, math.dist(start, (x2, y2))
    r = max(rx, distance / 2)
    height = math.sqrt(max(r * r - distance * distance / 4, 0)) * (1 if bool(large) != bool(sweep) else -1)
    cx = (x1 + x2) / 2 - height * (y2 - y1) / distance
    cy = (y1 + y2) / 2 + height * (x2 - x1) / distance
    ends = math.atan2(y1 - cy, x1 - cx), math.atan2(y2 - cy, x2 - cx)
    (cr.arc if sweep else cr.arc_negative)(cx, cy, r, *ends)


def mirrored(control, x, y):
    return (2 * x - control[0], 2 * y - control[1]) if control else (x, y)


def draw_path(cr, text):
    last_control = None
    for command, v in path_steps(text):
        x, y = cr.get_current_point() if cr.has_current_point() else (0.0, 0.0)
        kind = command.lower()
        if command.islower():
            offsets = {'h': [x], 'v': [y], 'a': [0, 0, 0, 0, 0, x, y]}.get(kind) or [x, y] * (len(v) // 2)
            v = [a + b for a, b in zip(v, offsets)]
        if kind == 'm': cr.move_to(*v)
        elif kind == 'l': cr.line_to(*v)
        elif kind == 'h': cr.line_to(v[0], y)
        elif kind == 'v': cr.line_to(x, v[0])
        elif kind == 'c': cr.curve_to(*v)
        elif kind == 's':
            cr.curve_to(*mirrored(last_control, x, y), *v)
        elif kind in 'qt':
            qx, qy, x2, y2 = v if kind == 'q' else (*mirrored(last_control, x, y), *v)
            v = [qx, qy, x2, y2]
            cr.curve_to(x + (qx - x) * 2 / 3, y + (qy - y) * 2 / 3, x2 + (qx - x2) * 2 / 3, y2 + (qy - y2) * 2 / 3, x2, y2)
        elif kind == 'a': draw_arc(cr, (x, y), v)
        elif kind == 'z': cr.close_path()
        else: raise ValueError(f'path command {command} is not supported')
        last_control = v[-4:-2] if kind in 'csqt' else None


def shapes(element, inherited):
    """Yields every path of the drawing with its attributes, those of the groups around it included."""
    attributes = {**inherited, **element.attrib}
    if element.tag.endswith('}path'): yield attributes
    elif element.tag.endswith(('}svg', '}g')):
        for child in element:
            yield from shapes(child, attributes)
    else: raise ValueError(f'{element.tag} is not supported')


def draw(cr, paths, is_painted):
    """Draws the icon, or only finds the box of what it would draw: left, top, right, bottom."""
    import cairo
    caps = {'butt': cairo.LINE_CAP_BUTT, 'round': cairo.LINE_CAP_ROUND, 'square': cairo.LINE_CAP_SQUARE}
    joins = {'miter': cairo.LINE_JOIN_MITER, 'round': cairo.LINE_JOIN_ROUND}
    boxes = []
    for a in paths:
        has_fill, has_line = a.get('fill') != 'none', a.get('stroke', 'none') != 'none'
        cr.new_path()
        draw_path(cr, a['d'])
        if has_fill:
            cr.set_fill_rule(cairo.FILL_RULE_EVEN_ODD if a.get('fill-rule') == 'evenodd' else cairo.FILL_RULE_WINDING)
            boxes.append(cr.fill_extents())
            if is_painted: cr.fill_preserve()
        if has_line:
            cr.set_line_width(float(a['stroke-width']))
            cr.set_line_cap(caps[a.get('stroke-linecap', 'butt')])
            cr.set_line_join(joins[a.get('stroke-linejoin', 'miter')])
            cr.set_miter_limit(float(a.get('stroke-miterlimit', 4)))
            boxes.append(cr.stroke_extents())
            if is_painted: cr.stroke_preserve()
    return [pick(edge) for pick, edge in zip((min, min, max, max), zip(*boxes))]


def icon_alpha(folder, name, size, box):
    """The icon as rows of alpha values."""
    import cairo
    paths = list(shapes(ET.parse(os.path.join(OWN if folder == 'shapes' else SOURCES, folder, 'icons', name + '.svg')).getroot(), {}))
    surface = cairo.ImageSurface(cairo.FORMAT_A8, size, size)
    cr = cairo.Context(surface)
    cr.set_antialias(cairo.ANTIALIAS_BEST)
    left, top, right, bottom = draw(cr, paths, is_painted=False)
    x, y, width, height = box
    scale = min(width / (right - left), height / (bottom - top))
    cr.translate(x + width / 2, y + height / 2)
    cr.scale(scale, scale)
    cr.translate(-(left + right) / 2, -(top + bottom) / 2)
    draw(cr, paths, is_painted=True)
    surface.flush()
    data, stride = bytes(surface.get_data()), surface.get_stride()
    return [data[y * stride:y * stride + size] for y in range(size)]


def head(source):
    return f'/* Made by tools/assets/make_public_assets.py from {source}. Do not edit. */\n#include "screen_assets.h"\n\n'


def icon_source(name, folder, source, size, box):
    rows = ''.join('    ' + ','.join(f'255,255,{a}' for a in row) + ',\n' for row in icon_alpha(folder, source, size, box))
    return head(f'the icon "{source}" of {folder} (licence: {SETS[folder]})') + (
        '#if LV_COLOR_DEPTH != 16 || LV_COLOR_16_SWAP != 0\n#error "these pictures need LV_COLOR_DEPTH 16 and LV_COLOR_16_SWAP 0"\n#endif\n\n'
        f'static const LV_ATTRIBUTE_MEM_ALIGN uint8_t pixels[] = {{\n{rows}}};\n\nconst lv_img_dsc_t {PREFIX}{name} = {{\n'
        '    .header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA,\n    .header.always_zero = 0,\n    .header.reserved = 0,\n'
        f'    .header.w = {size},\n    .header.h = {size},\n    .data_size = sizeof(pixels),\n    .data = pixels,\n}};\n')


def font_source(name, converter):
    pixels, line_height, base_line = FONTS[name]
    with tempfile.TemporaryDirectory() as folder:
        made = os.path.join(folder, 'font.c')
        subprocess.run(['node', os.path.abspath(converter), '--font', DIGITS, '-r', '0x20-0x7E', '-r', '0xB0', '--size', str(pixels), '--bpp', '8',
                        '--format', 'lvgl', '--no-compress', '--no-kerning', '--lv-include', 'lvgl.h', '-o', made], check=True, cwd=folder)
        with open(made) as f:
            text = f.read()
    if '.kern_dsc = NULL' not in text or text.count('.range_start') != 2:
        raise ValueError('the converter wrote another layout than expected')
    glyphs = [{k: int(v) for k, v in re.findall(r'\.(\w+) = (-?\d+)', line)} for line in re.findall(r'\{(\.bitmap_index.*?)\}', text)]
    bitmap = [int(v, 16) for v in re.findall(r'0x([0-9a-f]+)', re.search(r'glyph_bitmap\[\] = \{(.*?)\};', re.sub(r'/\*.*?\*/', '', text), re.S).group(1))]
    ends = [g['bitmap_index'] for g in glyphs[1:]] + [len(bitmap)]
    rows = ''.join('    ' + ','.join(map(str, bitmap[g['bitmap_index']:end])) + ',\n' for g, end in zip(glyphs, ends) if end > g['bitmap_index'])
    entries = ''.join('    {' + ', '.join(f'.{k} = {v}' for k, v in g.items()) + '},\n' for g in glyphs)
    cmap = '    {{.range_start = {}, .range_length = {}, .glyph_id_start = {}, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}},\n'
    return head('TeX Gyre Heros Regular 2.004 (GUST Font License; other format, therefore another name, as the licence asks)') + (
        f'static const LV_ATTRIBUTE_LARGE_CONST uint8_t bitmap[] = {{\n{rows}}};\n\nstatic const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {{\n{entries}}};\n\n'
        f'static const lv_font_fmt_txt_cmap_t cmaps[] = {{\n{cmap.format(32, 95, 1)}{cmap.format(176, 1, 96)}}};\n\n'
        'static lv_font_fmt_txt_glyph_cache_t cache;\nstatic const lv_font_fmt_txt_dsc_t font_dsc = {\n    .glyph_bitmap = bitmap,\n    .glyph_dsc = glyphs,\n'
        '    .cmaps = cmaps,\n    .cmap_num = 2,\n    .bpp = 8,\n    .cache = &cache,\n};\n\n'
        f'const lv_font_t {PREFIX}{name} = {{\n    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n'
        f'    .line_height = {line_height},\n    .base_line = {base_line},\n    .subpx = LV_FONT_SUBPX_NONE,\n    .underline_position = -2,\n'
        '    .underline_thickness = 5,\n    .dsc = &font_dsc,\n};\n')


def put(name, text):
    with open(os.path.join(OUT, name), 'w', newline='\n') as f:
        f.write(text)


def main():
    if sys.argv[1:] == ['icons']:
        for name, icon in ICONS.items():
            put(f'{PREFIX}{name}.c', icon_source(name, *icon))
    elif len(sys.argv) == 3 and sys.argv[1] == 'digits':
        for name in FONTS:
            put(f'{PREFIX}{name}.c', font_source(name, sys.argv[2]))
    else:
        raise SystemExit(__doc__)
    names = [('lv_img_dsc_t', n) for n in ICONS] + [('lv_font_t', n) for n in FONTS]
    put('screen_assets.h', '// Free icons and digits, made by tools/assets/make_public_assets.py. Another folder with files of the same names\n'
        '// can take its place (OT3_SCREEN_ASSETS_DIR).\n'
        '#pragma once\n#include "lvgl.h"\n\n#ifdef __cplusplus\nextern "C" {\n#endif\n\n' +
        ''.join(f'extern const {kind} {PREFIX}{n};\n' for kind, n in names) + '\n#ifdef __cplusplus\n}\n#endif\n')
    put('sources.cmake', 'set(OT3_SCREEN_ASSETS\n' + ''.join(f'    ${{CMAKE_CURRENT_LIST_DIR}}/{PREFIX}{n}.c\n' for _, n in names) + ')\n')


if __name__ == '__main__':
    main()
