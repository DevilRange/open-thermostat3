"""Icon shapes: read SVG, draw with another size, place, turn and line width, and measure the distance from an original picture.

Shapes are held in units of 1/4096 of the icon's frame. A fit is six numbers p = [sx, sy, dx, dy, dw, turn]: width and height (1 = the drawn box of
the original), shift in pixels, change of the line width in pixels, turn in degrees; orientation 0-3 = quarter turns, 4-7 = mirrored first.
Score: 0 = equal; the parts are explained in Target.measure().
"""
import json, math, os, re, sys
import xml.etree.ElementTree as ET
sys.dont_write_bytecode = True
import cairo
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
REFERENCE = os.environ.get('OT3_REFERENCE', ROOT + '/reference')        # the folder with everything that is never committed
WORK = REFERENCE + '/downloads/icon_fit'                                # downloads and results of this tool
ICONIFY = REFERENCE + '/downloads/screen_dl_iconify/x/package'          # npm package @iconify/json, unpacked
ORIGINALS = REFERENCE + '/screens/extracted-assets/ot3_'                # made by extract_screen_assets.py --png


def flame_parts(a):
    """the original flame as outer shape without its opening, and the opening"""
    f = a.copy()
    for y in range(25, a.shape[0]):
        x = np.where(a[y] > .5)[0]
        if len(x): f[y, x.min():x.max()+1] = 1
    i = np.clip(f-a, 0, 1); i[i < .15] = 0; l, k = nd.label(i > .15, np.ones((3, 3))); z = nd.sum(i, l, range(1, k+1)); return f, (i*(l == 1+int(np.argmax(z)))).astype(np.float32)


def cloud_parts(a):
    """the original cloud without the word, and the word"""
    l, _ = nd.label(a < .5); bg = l == l[0, 0]
    return np.where(nd.binary_dilation(bg, iterations=1), a, 1.0).astype(np.float32), (np.clip(1-a, 0, 1)*(~nd.binary_dilation(bg, iterations=2))).astype(np.float32)


PARTS = {'heat_outer': ('icon_heat', flame_parts, 0), 'heat_inner': ('icon_heat', flame_parts, 1), 'mqtt_cloud': ('sensor_mqtt', cloud_parts, 0), 'mqtt_word': ('sensor_mqtt', cloud_parts, 1)}


def org(name):
    """the original (or a part of it) as coverage 0..1"""
    if name in PARTS: n, f, i = PARTS[name]; return f(org(n))[i]
    return np.asarray(Image.open(ORIGINALS + name + '.png').getchannel('A'), np.float32) / 255


NUM=re.compile(r'[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?')
def svg_arc(c,x0,y0,rx,ry,phi,fa,fs,x,y):
    if (x0,y0)==(x,y): return
    rx,ry=abs(rx),abs(ry)
    if not rx or not ry: c.line_to(x,y); return
    p=math.radians(phi); cp,sp=math.cos(p),math.sin(p); dx,dy=(x0-x)/2,(y0-y)/2; X=cp*dx+sp*dy; Y=-sp*dx+cp*dy
    k=X*X/rx/rx+Y*Y/ry/ry
    if k>1: rx*=math.sqrt(k); ry*=math.sqrt(k)
    n=rx*rx*ry*ry-rx*rx*Y*Y-ry*ry*X*X; q=math.sqrt(max(0,n/(rx*rx*Y*Y+ry*ry*X*X)))*(-1 if fa==fs else 1); cx=q*rx*Y/ry; cy=-q*ry*X/rx
    CX=cp*cx-sp*cy+(x0+x)/2; CY=sp*cx+cp*cy+(y0+y)/2; a1=math.atan2((Y-cy)/ry,(X-cx)/rx); a2=math.atan2((-Y-cy)/ry,(-X-cx)/rx)
    c.save(); c.translate(CX,CY); c.rotate(p); c.scale(rx,ry); (c.arc if fs else c.arc_negative)(0,0,1,a1,a2); c.restore()
def path_tokens(d):
    """tokens of a path; the flags of an arc may be written without separators"""
    out=[]; i=0; cmd=None; k=0; n=len(d)
    while i<n:
        ch=d[i]
        if ch in 'MmLlHhVvCcSsQqTtAaZz': cmd=ch; k=0; out.append(ch); i+=1; continue
        if ch in ' ,\t\n\r': i+=1; continue
        if cmd in 'Aa' and k%7 in(3,4): out.append(float(ch)); i+=1; k+=1; continue
        m=NUM.match(d,i)
        if not m: raise ValueError(d[i:i+10])
        out.append(float(m[0])); i=m.end(); k+=1
    return out
def svg_path(c,d):
    t=path_tokens(d); i=0; x=y=sx=sy=0; cmd=None; px=py=None; last=''
    def g(n):
        nonlocal i; v=t[i:i+n]; i+=n; return v
    while i<len(t):
        if isinstance(t[i],str): cmd=t[i]; i+=1
        r=cmd.islower(); u=cmd.upper(); ox,oy=(x,y) if r else (0,0)
        if u=='M': a,b=g(2); x,y=ox+a,oy+b; c.move_to(x,y); sx,sy=x,y; cmd='l' if r else 'L'
        elif u=='Z': c.close_path(); x,y=sx,sy
        elif u=='L': a,b=g(2); x,y=ox+a,oy+b; c.line_to(x,y)
        elif u=='H': x=ox+g(1)[0]; c.line_to(x,y)
        elif u=='V': y=oy+g(1)[0]; c.line_to(x,y)
        elif u=='C': a=g(6); p=[a[j]+(ox,oy)[j&1] for j in range(6)]; c.curve_to(*p); px,py=p[2:4]; x,y=p[4:]
        elif u=='S': a=g(4); p=[a[j]+(ox,oy)[j&1] for j in range(4)]; q=(2*x-px,2*y-py) if last in'CS' and last else (x,y); c.curve_to(*q,*p); px,py=p[:2]; x,y=p[2:]
        elif u in'QT':
            if u=='Q': a=g(4); q=(a[0]+ox,a[1]+oy); e=(a[2]+ox,a[3]+oy)
            else: a=g(2); q=(2*x-px,2*y-py) if last in'QT' and last else (x,y); e=(a[0]+ox,a[1]+oy)
            c.curve_to(x+2/3*(q[0]-x),y+2/3*(q[1]-y),e[0]+2/3*(q[0]-e[0]),e[1]+2/3*(q[1]-e[1]),*e); px,py=q; x,y=e
        elif u=='A': a=g(7); e=(a[5]+ox,a[6]+oy); svg_arc(c,x,y,a[0],a[1],a[2],a[3],a[4],*e); x,y=e
        last=u
def svg_transform(c,s):
    for f,a in re.findall(r'(\w+)\s*\(([^)]*)\)',s or ''):
        v=[float(z) for z in NUM.findall(a)]
        if f=='translate': c.translate(v[0],v[1] if len(v)>1 else 0)
        elif f=='scale': c.scale(v[0],v[1] if len(v)>1 else v[0])
        elif f=='rotate':
            if len(v)==3: c.translate(v[1],v[2]); c.rotate(math.radians(v[0])); c.translate(-v[1],-v[2])
            else: c.rotate(math.radians(v[0]))
        elif f=='matrix': c.transform(cairo.Matrix(*v))
NUMBER=lambda e,n,d=0.0: float(NUM.match(e.get(n,'') or str(d))[0]) if NUM.match(e.get(n,'') or str(d)) else d
def svg_style(e,st):
    s=dict(st)
    for k in('fill','stroke','stroke-width','stroke-linecap','stroke-linejoin','fill-rule','opacity','fill-opacity','stroke-opacity','display'):
        if e.get(k) is not None: s[k]=e.get(k)
    for kv in (e.get('style') or '').split(';'):
        if ':' in kv: k,v=kv.split(':',1); s[k.strip()]=v.strip()
    return s

COL = {}
for _f in (ICONIFY + '/collections.json', WORK + '/sets.json'):
    if os.path.exists(_f): COL.update(json.load(open(_f)))
def jpath(p): return (WORK + '/sets/' if p.startswith('x-') else ICONIFY + '/json/') + p + '.json'
NOT = re.compile('logo|brand|flag|emoji|social|programming', re.I)
def allowed(lic=None): return [p for p, v in COL.items() if v['license'].get('spdx') in (lic or FREE | BY) and not v.get('palette') and (p.startswith('x-') or not NOT.search(v.get('category', '') + ' ' + v['name'])) and os.path.exists(jpath(p))]
FREE = {'MIT', 'ISC', 'Apache-2.0', 'CC0-1.0', 'OFL-1.1', 'Unlicense', 'BSD-3-Clause'}; BY = {'CC-BY-4.0', 'CC-BY-3.0'}
BASE = 4096.0
_sf = cairo.ImageSurface(cairo.FORMAT_A8, 1, 1)

def parse(body, vb):
    """-> list of shapes; coordinates scaled so that the view box has the width/height BASE at most"""
    c = cairo.Context(_sf); k = BASE / max(vb[2], vb[3]); c.scale(k, k); c.translate(-vb[0], -vb[1])
    out = []; flags = {'mask': 'mask=' in body}
    def walk(e, st):
        n = e.tag.split('}')[-1]
        if n in ('defs', 'mask', 'clipPath', 'title', 'desc', 'animate', 'animateTransform', 'linearGradient', 'radialGradient', 'symbol', 'metadata', 'style', 'text'): return
        s = svg_style(e, st)
        if s.get('display') == 'none': return
        c.save(); svg_transform(c, e.get('transform'))
        if n in ('g', 'svg', 'a', 'switch'):
            for x in e: walk(x, s)
        else:
            c.new_path(); F = NUMBER
            if n == 'path': svg_path(c, e.get('d') or '')
            elif n == 'rect':
                x, y, w, h = F(e, 'x'), F(e, 'y'), F(e, 'width'), F(e, 'height'); r = e.get('rx') or e.get('ry'); r = min(float(NUM.match(r)[0]) if r and NUM.match(r) else 0, w / 2, h / 2)
                if r: c.new_sub_path(); c.arc(x+w-r, y+r, r, -math.pi/2, 0); c.arc(x+w-r, y+h-r, r, 0, math.pi/2); c.arc(x+r, y+h-r, r, math.pi/2, math.pi); c.arc(x+r, y+r, r, math.pi, 1.5*math.pi); c.close_path()
                else: c.rectangle(x, y, w, h)
            elif n in ('circle', 'ellipse'):
                rx = F(e, 'r') if n == 'circle' else F(e, 'rx'); ry = F(e, 'r') if n == 'circle' else F(e, 'ry')
                if rx and ry: c.save(); c.translate(F(e, 'cx'), F(e, 'cy')); c.scale(rx, ry); c.new_sub_path(); c.arc(0, 0, 1, 0, 2*math.pi); c.close_path(); c.restore()
            elif n == 'line': c.move_to(F(e, 'x1'), F(e, 'y1')); c.line_to(F(e, 'x2'), F(e, 'y2'))
            elif n in ('polyline', 'polygon'):
                v = [float(z) for z in NUM.findall(e.get('points') or '')]
                for j in range(0, len(v)-1, 2): (c.line_to if j else c.move_to)(v[j], v[j+1])
                if n == 'polygon': c.close_path()
            op = float(s.get('opacity') or 1) if NUM.match(str(s.get('opacity') or 1)) else 1
            m = c.get_matrix(); mk = math.sqrt(abs(m.xx*m.yy - m.xy*m.yx))
            c.save(); c.identity_matrix(); pth = [(t, p) for t, p in c.copy_path()]; c.restore(); c.new_path()
            fo = float(s.get('fill-opacity') or 1) if NUM.match(str(s.get('fill-opacity') or 1)) else 1
            f = s.get('fill', 'black') != 'none' and op*fo > 0.4; k_ = s.get('stroke', 'none') != 'none' and op > 0.4
            if pth and (f or k_):
                sw = NUM.match(str(s.get('stroke-width', '1')))
                subs = []
                for t, p in pth:
                    if t == cairo.PATH_MOVE_TO: subs.append([])
                    if not subs: subs.append([])
                    subs[-1].append((t, p))
                subs = [q for q in subs if len(q) > 1]
                if subs: out.append(dict(subs=subs, fill=f, eo=s.get('fill-rule') == 'evenodd', sw=(float(sw[0]) if sw else 1)*mk if k_ else 0,
                    cap={'round': 1, 'square': 2}.get(s.get('stroke-linecap'), 0), join={'round': 1, 'bevel': 2}.get(s.get('stroke-linejoin'), 0)))
        c.restore()
    walk(ET.fromstring('<svg xmlns:xlink="http://www.w3.org/1999/xlink">' + body + '</svg>'), {})
    return out, flags

def parts(sh): return [(i, j) for i, s in enumerate(sh) for j in range(len(s['subs']))]

def drop(sh, d):
    o = []
    for i, s in enumerate(sh):
        q = [x for j, x in enumerate(s['subs']) if (i, j) not in d]
        if q: o.append({**s, 'subs': q})
    return o

def trace(c, subs):
    for sp in subs:
        for t, p in sp:
            if t == 0: c.move_to(*p)
            elif t == 1: c.line_to(*p)
            elif t == 2: c.curve_to(*p)
            else: c.close_path()

def bbox(sh, m=None):
    """box of what is drawn, in BASE units (stroke included); m: linear part (a,b,c,d) applied first"""
    c = cairo.Context(_sf); b = []
    if m: c.set_matrix(cairo.Matrix(*m, 0, 0))
    for s in sh:
        c.new_path(); trace(c, s['subs']); c.save(); c.identity_matrix()
        if s['fill']: b.append(c.fill_extents() if s['fill'] else None)
        if s['sw']: c.set_line_width(s['sw']); c.set_line_cap(cairo.LineCap(s['cap'])); c.set_line_join(cairo.LineJoin(s['join'])); b.append(c.stroke_extents())
        c.restore()
    b = np.array([x for x in b if x != (0, 0, 0, 0)])
    return None if not len(b) else (b[:, 0].min(), b[:, 1].min(), b[:, 2].max(), b[:, 3].max())

ORI = [(1, 0, 0, 1), (0, 1, -1, 0), (-1, 0, 0, -1), (0, -1, 1, 0), (-1, 0, 0, 1), (0, 1, 1, 0), (1, 0, 0, -1), (0, -1, -1, 0)]  # cairo xx,yx,xy,yy; 0-3 turns, 4-7 mirrored

def render(sh, M, w, h=None, dw=0.0, ss=1):
    """M: cairo matrix values BASE units -> pixels; dw: change of the line width in pixels"""
    h = h or w; sf = cairo.ImageSurface(cairo.FORMAT_A8, w*ss, h*ss); c = cairo.Context(sf); c.set_antialias(cairo.ANTIALIAS_BEST); c.set_tolerance(0.05)
    m = cairo.Matrix(*[x*ss for x in M]); k = math.sqrt(abs(M[0]*M[3] - M[1]*M[2]))
    solo = len(sh) == 1
    for s in sh:
        thin = s['fill'] and not s['sw'] and dw < 0
        if thin and not solo: c.push_group()
        c.save(); c.transform(m); trace(c, s['subs']); c.restore(); c.set_source_rgba(1, 1, 1, 1)
        c.set_line_cap(cairo.LineCap(s['cap'])); c.set_line_join(cairo.LineJoin(s['join']))
        c.set_fill_rule(cairo.FILL_RULE_EVEN_ODD if s['eo'] else cairo.FILL_RULE_WINDING)
        if s['fill']: c.fill_preserve()
        if s['sw']:
            lw = s['sw']*k + dw
            if lw > 0.05: c.set_line_width(lw*ss); c.stroke()
        elif abs(dw) > 0.01:
            c.set_line_join(cairo.LINE_JOIN_ROUND); c.set_line_width(abs(dw)*ss)
            if dw < 0: c.set_operator(cairo.OPERATOR_DEST_OUT)
            c.stroke(); c.set_operator(cairo.OPERATOR_OVER)
        c.new_path()
        if thin and not solo: c.pop_group_to_source(); c.paint()
    sf.flush(); a = np.frombuffer(sf.get_data(), np.uint8).reshape(h*ss, sf.get_stride())[:, :w*ss].astype(np.float32)/255
    return a.reshape(h, ss, w, ss).mean((1, 3)) if ss > 1 else a

def ink_box(a, t=0.12):
    ys, xs = np.where(a > t); return xs.min(), ys.min(), xs.max()+1, ys.max()+1

def edges(a, t=0.5):
    """points where the outline (coverage 0.5) crosses the lines between pixel centres"""
    p = np.pad(a, 1); o = []
    for ax in (0, 1):
        u, v = (p[:-1], p[1:]) if ax == 0 else (p[:, :-1], p[:, 1:])
        y, x = np.where((u > t) != (v > t)); f = (t - u[y, x])/(v[y, x] - u[y, x]); o.append(np.stack([y + f, x], 1) if ax == 0 else np.stack([y, x + f], 1))
    return np.concatenate(o) if len(o[0]) + len(o[1]) else np.zeros((1, 2))

def oriented(a, lam, mu, sig):
    """outline points: x, y, direction of the normal times lam, and how pointed the outline is there times mu
    (share of ink around the point: straight 0.5, tip less, notch more); second result: weight, high at tips and notches"""
    e = edges(a); q = np.pad(a, 6); g = nd.gaussian_filter(q, 0.7); gy, gx = np.gradient(g); c = (e + 5).T
    x, y = nd.map_coordinates(gx, c, order=1), nd.map_coordinates(gy, c, order=1); h = np.hypot(x, y) + 1e-6
    k = nd.map_coordinates(nd.gaussian_filter(q, sig), c, order=1)
    return np.concatenate([e, lam*np.stack([x/h, y/h], 1), mu*k[:, None]], 1), 1 + 12*np.maximum(np.abs(k-.5)-.12, 0)
E8 = np.ones((3, 3))
def topo(a):
    """drawn parts and holes of a picture, seen at three times its size; specks do not count"""
    z = nd.zoom(np.pad(a, 1), 3, order=1); b = z > 0.45; l, n = nd.label(b, E8); parts_ = sum(1 for s in nd.sum(b, l, range(1, n+1)) if s >= 12) if n else 0
    l, n = nd.label(~b); holes = sum(1 for s in nd.sum(~b, l, range(1, n+1)) if s >= 12) - 1 if n else 0
    return parts_, holes

class Target:
    def __init__(self, a):
        self.a = a; self.s = a.sum(); self.box3 = ink_box(a, .3); self.box = ink_box(a); self.topo = topo(a)
        self.size = max(self.box[2]-self.box[0], self.box[3]-self.box[1]); self.o = (0.06*self.size, 0.3*self.size, 0.065*self.size); self.e, self.w = oriented(a, *self.o); self.t = cKDTree(self.e); self.b = nd.gaussian_filter(a, .8)
    def quick(self, b): return float(np.abs(self.a - b).sum()/(self.s + b.sum() + 1e-6))
    def soft(self, b): return self.quick(b) + float(np.abs(self.b - nd.gaussian_filter(b, .8)).sum()/(self.s + b.sum() + 1e-6))
    def measure(self, b):
        """score 0 = equal. area: part of the ink that does not agree (0..1). line: mean distance of the outlines, far: the 95th percentile, both in percent of the icon's size"""
        q = self.quick(b); e, w = oriented(b, *self.o); d1 = self.t.query(e)[0]; d2 = cKDTree(e).query(self.e)[0]
        line = 100*((d1*w).sum()/w.sum() + (d2*self.w).sum()/self.w.sum())/2/self.size; far = 100*max(np.percentile(d1, 95), np.percentile(d2, 95))/self.size
        bb = ink_box(b, .3); bo = 100*max(abs(x-y) for x, y in zip(bb, self.box3))/self.size
        tp = topo(b); dt = min(abs(tp[0]-self.topo[0]) + abs(tp[1]-self.topo[1]), 4)
        return dict(score=100*q + 4*line + far + 3*dt + .5*max(bo-3, 0), box=bo, area=100*q, line=line, far=far, topo=tp)

def place(sh, T, o=0, rot=0.0):
    """start: drawn box on drawn box"""
    m = ORI[o]
    if rot: r = math.radians(rot); cs, sn = math.cos(r), math.sin(r); m = (cs*m[0]-sn*m[1], sn*m[0]+cs*m[1], cs*m[2]-sn*m[3], sn*m[2]+cs*m[3])
    b = bbox(sh, m)
    return m, b

def matrix(m, b, p, T):
    """p = sx, sy (1 = drawn box of the original), dx, dy in pixels"""
    x0, y0, x1, y1 = T.box; kx, ky = (x1-x0)/(b[2]-b[0])*p[0], (y1-y0)/(b[3]-b[1])*p[1]
    cx, cy = (x0+x1)/2 + p[2], (y0+y1)/2 + p[3]
    return (m[0]*kx, m[1]*ky, m[2]*kx, m[3]*ky, cx - kx*(b[0]+b[2])/2, cy - ky*(b[1]+b[3])/2)

def fit(sh, T, o=0, uniform=True, rot=None, steps=(0.03, 0.03, 0.6, 0.6, 0.6), stop=0.08, start=None, soft=True, maxdw=None, asp=1.0):
    """coordinate search over scale (x, y), place, line width and turn. uniform: the width/height ratio of the icon is kept"""
    if start: p = list(start)
    else:
        m, b = place(sh, T, o)
        if b is None or b[2]-b[0] < 1 or b[3]-b[1] < 1: return None
        rx, ry = (T.box[2]-T.box[0])/(b[2]-b[0]), (T.box[3]-T.box[1])/(b[3]-b[1]); k = min(rx, ry); k = math.sqrt(k*math.sqrt(rx*ry)) if uniform else 1
        p = [k/rx if uniform else 1.0, k/ry if uniform else 1.0, 0., 0., 0., rot or 0.]
    if len(p) < 6: p.append(rot or 0.)
    H, W = T.a.shape; f = T.soft if soft else T.quick; cache = {}
    lim = maxdw if maxdw is not None else T.size*0.12
    def val(p):
        key = tuple(round(x, 4) for x in p)
        if key not in cache:
            m, b = place(sh, T, o, p[5]) if key[5] not in mb else mb[key[5]]; mb[key[5]] = (m, b)
            cache[key] = f(render(sh, matrix(m, b, p, T), W, H, p[4])) if abs(p[4]) <= lim else 9
        return cache[key]
    mb = {}; best = val(p); st = 1.0
    moves = [(0, 1), (2,), (3,), (4,)] if uniform else [(0, 1), (0,), (1,), (2,), (3,), (4,)]
    if rot is not None: moves.append((5,))
    inc = list(steps) + [6.0]
    while st > stop:
        moved = False
        for mv in moves:
            for s in (1, -1):
                while True:
                    q = list(p)
                    for i in mv: q[i] *= (1 + s*st*inc[i]) if i < 2 else 1; q[i] += s*st*inc[i] if i >= 2 else 0
                    v = val(q)
                    if v < best - 1e-5: best, p, moved = v, q, True
                    else: break
        if not moved: st /= 2
    m, b = place(sh, T, o, p[5]); M = matrix(m, b, p, T)
    return best, p, M

def polish(sh, T, o, p, stop=0.04, asp=0.12, turn=15):
    """the same search on the score itself; the ratio may change by asp at most"""
    H, W = T.a.shape; tw, th = T.box[2]-T.box[0], T.box[3]-T.box[1]
    def ratio(p, b): return p[0]/p[1]*(tw/(b[2]-b[0]))/(th/(b[3]-b[1]))
    def val(p):
        m, b = place(sh, T, o, p[5]); r = ratio(p, b)
        if abs(math.log(r)) > math.log(1+asp) or abs(p[5]) > turn or abs(p[4]) > T.size*.12: return 999 + abs(math.log(r))
        return T.measure(render(sh, matrix(m, b, p, T), W, H, p[4]))['score']
    p = list(p); r = ratio(p, place(sh, T, o, p[5])[1])
    if abs(math.log(r)) > math.log(1+asp): q = math.sqrt(min(max(r, 1/(1+asp)*1.001), (1+asp)*.999)/r); p[0] *= q; p[1] /= q
    best = val(p); st = 1.0; inc = [.03, .03, .6, .6, .6, 5.]; mv = [(0, 1), (0,), (1,), (2,), (3,), (4,), (5,)]
    while st > stop:
        moved = False
        for g in mv:
            for s in (1, -1):
                while True:
                    q = list(p)
                    for i in g: q[i] = q[i]*(1+s*st*inc[i]) if i < 2 else q[i]+s*st*inc[i]
                    v = val(q)
                    if v < best-1e-3: best, p, moved = v, q, True
                    else: break
        if not moved: st /= 2
    return best, p

_cache = {}
def iconset(p):
    if p not in _cache:
        if len(_cache) > 3: _cache.clear()          # the files are large
        _cache[p] = json.load(open(jpath(p)))
    return _cache[p]
def get(c):
    p, k = c.split(':'); d = iconset(p)
    if k not in d['icons']:
        a = d['aliases'][k]; k = a['parent']
    v = d['icons'][k]; return parse(v['body'], (v.get('left', 0), v.get('top', 0), v.get('width', d.get('width', 16)), v.get('height', d.get('height', 16))))[0]

def raw(c):
    """body and view box of an icon as its set gives them"""
    p, k = c.split(':'); d = iconset(p); v = d['icons'][k if k in d['icons'] else d['aliases'][k]['parent']]
    return v['body'], f"{v.get('left', 0)} {v.get('top', 0)} {v.get('width', d.get('width', 16))} {v.get('height', d.get('height', 16))}"
