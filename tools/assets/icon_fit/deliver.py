"""Makes the delivered SVG files, the rows for make_public_assets.py and the picture with all candidates from choice.json.

choice.json: per icon the candidates in the order of the picture and "use" (the numbers of those that get a file, the first is the one in use).
A candidate has "name", "file" (folder, name), "note" and one of: "icon" [source, orientation, p]; "shape" [template, numbers]; "cut" [outer icon, inner icon];
"word" [cloud icon, font, p]; "calendar" (see calendar()); "symbol" [file, p]. With "plain" (a box) the unchanged source file is used.
"""
import os, shutil, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from drawing import *
from outline import fitted, solid, text
import make_public_assets as public
import pathops as po
import shapes
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from PIL import ImageDraw, ImageFont

CHOICE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'choice.json')
CAPS, JOINS = ('butt', 'round', 'square'), ('miter', 'round', 'bevel')


def number(v):
    s = ('%.3f' % v).rstrip('0').rstrip('.'); return '0' if s == '-0' else s


def lines(sh, M, dw):
    """an icon as paths in pixels that keep their lines; as one filled path where a line would have to take something away"""
    if any(s['fill'] and not s['sw'] for s in sh) and dw < -.01: return area(solid(sh, M, dw))
    k = math.sqrt(abs(M[0]*M[3]-M[1]*M[2])); o = ''
    for s in sh:
        d = ''.join('MLCZ'[t] + ' '.join(number(v) for i in range(0, len(q), 2) for v in (M[0]*q[i]+M[2]*q[i+1]+M[4], M[1]*q[i]+M[3]*q[i+1]+M[5])) for sub in s['subs'] for t, q in sub)
        w = s['sw']*k + dw if s['sw'] else max(dw, 0); a = ('' if s['fill'] else ' fill="none"') + (' fill-rule="evenodd"' if s['eo'] else ''); own = bool(s['sw'])
        if w > .01: a += f' stroke="#000" stroke-width="{number(w)}" stroke-linecap="{CAPS[s["cap"]] if own else "round"}" stroke-linejoin="{JOINS[s["join"]] if own else "round"}"'
        o += f'<path{a} d="{re.sub(r"M[^A-Za-z]*$", "", d)}"/>'
    return o


def area(p): return f'<path fill-rule="evenodd" d="{text(p)}"/>'


def word_shape(font, word='MQTT'):
    f = TTFont(f'{WORK}/fonts/{font}.woff2'); g = f.getGlyphSet(); c = f.getBestCmap(); u = f['head'].unitsPerEm; x = 0; d = ''
    for ch in word: p = SVGPathPen(g); g[c[ord(ch)]].draw(TransformPen(p, (1, 0, 0, -1, x, 0))); d += p.getCommands(); x += g[c[ord(ch)]].width
    return parse(f'<path d="{d}"/>', (0, -u, max(x, u), max(x, u)))[0]


def calendar(j, a):
    """the calendar without its own clock ("drop"), a round gap ("hole": x, y, radius), another clock in it"""
    x, y, r = j['hole']; yy, xx = np.mgrid[:a.shape[0], :a.shape[1]]; away = np.hypot(xx+.5-x, yy+.5-y); rest = (a*np.clip(away-r+.5, 0, 1)).astype(np.float32); Tc = Target(rest); Tc.box = ink_box(rest, .3)
    ring = solid(parse(f'<circle cx="{x}" cy="{y}" r="{r}"/>', (0, 0, 64, 64))[0], (64/BASE, 0, 0, 64/BASE, 0, 0), 0); page = fitted(drop(get(j['calendar'][0]), {tuple(v) for v in j['drop']}), 0, j['calendar'][1], Tc)
    return area(po.op(po.op(page, ring, po.PathOp.DIFFERENCE), fitted(get(j['clock'][0]), 0, j['clock'][1], Target((a*(away < j['clock_radius'])).astype(np.float32))), po.PathOp.UNION))


def body(name, c):
    """the candidate as SVG paths in the pixels of the picture"""
    a = org(name)
    if 'shape' in c: return ''.join(shapes.START[c['shape'][0]][0](c['shape'][1]))
    if 'cut' in c:
        (s, o, p), (s2, o2, p2) = c['cut']; outer = [{**x, 'fill': True} for x in get(s)] if c.get('filled') else get(s)
        return area(po.op(fitted(outer, o, p, Target(org('heat_outer'))), fitted(get(s2), o2, p2, Target(org('heat_inner'))), po.PathOp.DIFFERENCE))
    if 'word' in c:
        (s, o, p), font, q = c['word']; return area(po.op(fitted(get(s), o, p, Target(org('mqtt_cloud'))), fitted(word_shape(font), 0, q, Target(org('mqtt_word'))), po.PathOp.DIFFERENCE))
    if 'calendar' in c: return calendar(c['calendar'], a)
    if 'symbol' in c:
        f, p = c['symbol']; s = open(f'{ROOT}/{f}').read(); sh, o = parse(re.sub(r'</?svg[^>]*>', '', s), [float(v) for v in re.search(r'viewBox="([^"]+)"', s)[1].split()])[0], 0
    else: s, o, p = c['icon']; sh = get(s)
    T = Target(a); m, b = place(sh, T, o, p[5]); return lines(sh, matrix(m, b, p, T), p[4])


def picture(paths, n): return render(parse(paths, (0, 0, n, n))[0], (n/BASE, 0, 0, n/BASE, 0, 0), n)


def folder(f): return ('tools/assets/shapes' if f == 'shapes' else 'third_party/' + f) + '/icons/'


def files(out):
    """writes the SVG files below OUT and prints the rows; every file is drawn by make_public_assets.py for the score"""
    out = os.path.abspath(out); public.SOURCES, public.OWN = os.path.join(out, 'third_party'), os.path.join(out, 'tools/assets')
    for name, e in json.load(open(CHOICE)).items():
        for i in e['use']:
            c = e['candidates'][i-1]; f, file = c['file']; T = Target(org(name)); n = T.a.shape[0]; path = os.path.join(out, folder(f), file + '.svg')
            os.makedirs(os.path.dirname(path), exist_ok=True)
            if 'plain' in c:
                box = c['plain']
                if not os.path.exists(path): shutil.copy(os.path.join(ROOT, folder(f), file + '.svg'), path)
            else:
                paths = re.sub('(<path)', r'\n  \1', body(name, c))
                with open(path, 'w', newline='\n') as h: h.write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {n} {n}">\n  <!-- {c["note"]} -->{paths}\n</svg>\n')
                x0, y0, x1, y1 = public.draw(cairo.Context(cairo.ImageSurface(cairo.FORMAT_A8, 1, 1)), list(public.shapes(ET.parse(path).getroot(), {})), is_painted=False); box = tuple(round(v, 3) for v in (x0, y0, x1-x0, y1-y0))
            a = np.frombuffer(b''.join(public.icon_alpha(f, file, n, box)), np.uint8).reshape(n, n).astype(np.float32)/255
            print(f"    '{name}': ('{f}', '{file}', {n}, {tuple(box)}),   # {T.measure(a)['score']:.1f}{'' if i == e['use'][0] else ', the alternative'}")


ROWS = [('icon_heat', 'Heat'), ('icon_manual', 'Manual'), ('icon_off', 'Off'), ('icon_refresh', 'Search again'), ('menu_reset', 'Reset'), ('menu_schedule', 'Schedule'), ('sensor_builtin', 'Built-in\nsensor'), ('bar_opentherm', 'OpenTherm\n(status bar)'),
        ('sensor_external', 'External\nsensor'), ('sensor_mqtt', 'MQTT\nsensor'), ('sensor_bluetooth', 'Bluetooth\nsensor'), ('icon_water', 'Hot water'), ('icon_cool', 'Cool'), ('menu_wifi', 'WiFi'), ('menu_sysinfo', 'System info'), ('menu_display', 'Display'),
        ('bar_wifi', 'WiFi\n(status bar)'), ('bar_bluetooth', 'Bluetooth\n(status bar)'), ('icon_add', 'Add'), ('icon_delete', 'Delete'), ('icon_menu', 'Menu'), ('arrow_left', 'Back'), ('arrow_right', 'Forward')]


def before(name, commit):
    """the picture that the firmware had at that commit"""
    t = subprocess.run(['git', '-C', ROOT, 'show', f'{commit}:firmware/components/screen/assets/ot3_{name}.c'], capture_output=True, text=True, check=True).stdout
    v = [int(x) for x in re.findall(r'\d+', re.search(r'pixels\[\] = \{(.*?)\};', t, re.S)[1])][2::3]; n = int(len(v)**.5); return np.array(v, np.float32).reshape(n, n)/255


def sheet(path, commit):
    """original, picture of the commit and the candidates, real size and enlarged, on the colours of the screen"""
    R = json.load(open(CHOICE)); F = lambda s, b=False: ImageFont.truetype('DejaVuSans%s.ttf' % ('-Bold' if b else ''), s); CW, RH, NW, TOP, half = 218, 150, 148, 92, 12
    im = Image.new('RGB', (2*(NW+5*CW)+40, TOP+half*RH+10), (38, 40, 44)); d = ImageDraw.Draw(im); white, yellow = (255, 255, 255), (255, 210, 90)
    d.text((14, 8), 'Icons of the screen: original, replacement used so far, and the new candidates. Small = real size on the thermostat, large = the same pixels enlarged.', font=F(19, True), fill=white)
    d.text((14, 36), 'The number under a picture is its distance from the original: 0 = equal, up to 8 = practically the same, up to 20 = close, above = visibly different. A frame marks the chosen one.', font=F(16), fill=(200, 205, 210))
    for h in (0, 1):
        for i, t in enumerate(('Original', 'So far', '1', '2', '3')): d.text((h*(NW+5*CW+40)+NW+i*CW+90, 64), t, font=F(18, True), fill=yellow if i > 1 else white)
    for r, (name, label) in enumerate(ROWS):
        x0, y0 = (r//half)*(NW+5*CW+40), TOP+(r % half)*RH; T = Target(org(name)); n = T.a.shape[0]; bg = (0x18, 0x1c, 0x18) if name.startswith(('menu', 'sensor')) else (0, 0, 0); d.multiline_text((x0+12, y0+44), label, font=F(17, True), fill=white)
        for i, a in enumerate([T.a, before(name, commit)] + [picture(body(name, c), n) for c in R[name]['candidates']]):
            x, y = x0+NW+i*CW, y0; d.rectangle((x, y, x+CW-8, y+RH-8), fill=bg, outline=yellow if i-1 == R[name]['use'][0] else None, width=2)
            c = (n-40)//2 if n in (48, 56) and name != 'icon_cool' else 0; z = a[c:n-c, c:n-c]; k = 128//z.shape[0]; e = z.shape[0]*k
            for q, f, X, Y in ((a, 1, x+4, y+(RH-8-n)//2), (z, k, x+72+(128-e)//2, y+3+(128-e)//2)): m = Image.fromarray((q*255).round().astype('uint8')); m = m.resize((m.width*f, m.height*f), 0); im.paste(Image.new('RGB', m.size, white), (X, Y), m)
            if i: d.text((x+6, y+RH-32), '%.0f' % T.measure(a)['score'], font=F(16), fill=yellow if i > 1 else (190, 190, 190))
    im.save(path)
