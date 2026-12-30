"""Icons put together from simple shapes (circle, bar, arc, rounded rectangle, arrow head) whose few numbers are found by a search on the score.

Each template gives SVG paths in the pixels of the picture. No free curves: only what a template draws can come out, so nothing is traced.
"""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drawing import *
def P(d, sw=0, cap='round', join='round'): return f'<path d="{d}"/>' if not sw else f'<path d="{d}" fill="none" stroke="#000" stroke-width="{sw:.3f}" stroke-linecap="{cap}" stroke-linejoin="{join}"/>'
n = lambda *v: ' '.join(('%.3f' % x).rstrip('0').rstrip('.') for x in v)
def pol(cx, cy, r, a): a = math.radians(a); return cx + r*math.cos(a), cy + r*math.sin(a)
def arc(cx, cy, r, a0, a1):
    """clockwise on the screen from a0 to a1 (degrees, 0 = right, 90 = down)"""
    a1 = a0 + (a1-a0) % 360; return f'M{n(*pol(cx, cy, r, a0))}A{n(r, r)} 0 {int(a1-a0 > 180)} 1 {n(*pol(cx, cy, r, a1))}'
def circle(cx, cy, r): return f'M{n(cx-r, cy)}A{n(r, r)} 0 1 1 {n(cx+r, cy)}A{n(r, r)} 0 1 1 {n(cx-r, cy)}Z'
def rrect(x0, y0, x1, y1, r):
    if r < .05: return f'M{n(x0, y0)}H{n(x1)}V{n(y1)}H{n(x0)}Z'
    return f'M{n(x0+r, y0)}H{n(x1-r)}A{n(r, r)} 0 0 1 {n(x1, y0+r)}V{n(y1-r)}A{n(r, r)} 0 0 1 {n(x1-r, y1)}H{n(x0+r)}A{n(r, r)} 0 0 1 {n(x0, y1-r)}V{n(y0+r)}A{n(r, r)} 0 0 1 {n(x0+r, y0)}Z'
def bow(cx, hx, ye, yt):
    """arc over cx from (cx-hx, ye) over (cx, yt) to (cx+hx, ye)"""
    h = ye-yt; r = (hx*hx+h*h)/2/h; return f'M{n(cx-hx, ye)}A{n(r, r)} 0 0 1 {n(cx+hx, ye)}'
def chip(p): c, h, r, w, s, l, v = p; return [P(rrect(c-h, c-h, c+h, c+h, r), w), P(''.join(f'M{n(c+a*s, c+b*h)}V{n(c+b*l)}M{n(c+b*h, c+a*s)}H{n(c+b*l)}' for a in (-1, 1) for b in (-1, 1)), v)]
def power(p): cx, cy, r, g, w, y0, y1, v = p; return [P(arc(cx, cy, r, -90+g, -90-g), w), P(f'M{n(cx, y0)}V{n(y1)}', v)]
def reset(p):
    cx, cy, r, a0, a1, w, l1, b1, l2, b2, v = p; t = pol(cx, cy, r, a0); q1, q2 = (t[0]+l1*math.cos(math.radians(b1)), t[1]+l1*math.sin(math.radians(b1))), (t[0]+l2*math.cos(math.radians(b2)), t[1]+l2*math.sin(math.radians(b2)))
    return [P(arc(cx, cy, r, a0, a1), w), P(f'M{n(*q1)}L{n(*t)}L{n(*q2)}', v)]
def refresh(p):
    """two arcs turned by 180 degrees, each with a triangle (corners rounded by a thin line) at its left end"""
    cx, cy, r, w, a1, hw, hl, da, j, hx, by = p; o = []; tri = arcs = ''
    for s in (1, -1):
        m = lambda x, y: n(cx + s*x, cy + s*y); arcs += arc(cx, cy, r, (180 if s > 0 else 0)-da, a1 + (0 if s > 0 else 180))
        tri += f'M{m(-r+hx-hw, by)}L{m(-r+hx+hw, by)}L{m(-r+hx, by+hl)}Z'
    return [P(arcs, w, 'butt'), P(tri)] + ([P(tri, j)] if j > .05 else [])
def rune(p):
    """the Bluetooth sign: one line through six points"""
    xl, xm, xr, y0, y1, y2, y3, w, k = p; return [P(f'M{n(xl, y1)}L{n(xr, y2)}L{n(xm, y3)}V{n(y0)}L{n(xr, y1)}L{n(xl, y2)}', w, 'round', 'round' if k > 0 else 'miter')]
def wifi(p): cx, r, cy, h1, e1, t1, h2, e2, t2, h3, e3, t3, w, w3 = p; return [P(bow(cx, h1, e1, t1), w), P(bow(cx, h2, e2, t2), w), P(bow(cx, h3, e3, t3), w3), P(circle(cx, cy, r))]
def grid(p): x0, y0, s, g, w = p; h = w/2; return [P(''.join(rrect(x0+i*(s+g)+h, y0+j*(s+g)+h, x0+i*(s+g)+s-h, y0+j*(s+g)+s-h, 0) for j in (0, 1) for i in (0, 1)), w, 'butt', 'miter')]
def flake(p):
    cx, cy, L, w, a, s, b, v = p; o = ''; q = ''
    for k in range(6):
        t = 60*k + 90; e = pol(cx, cy, L if k % 3 else L*1.0, t); o += f'M{n(cx, cy)}L{n(*e)}'; m = pol(cx, cy, s, t)
        for z in (-1, 1): c = pol(*m, b, t+z*a); q += f'M{n(*m)}L{n(*c)}'
    return [P(o, w), P(q, v)]
START = dict(
 sensor_builtin=(chip, [32, 16.5, 5, 5, 8, 27.5, 5]), icon_off=(power, [24, 25, 13, 35, 4, 10, 20, 4]),
 menu_reset=(reset, [32, 36, 24, 222, 187, 5, 15, -75, 16, 10, 5]), icon_refresh=(refresh, [24, 24, 11.4, 4.4, -50, 4.5, 5.8, 3, .8, .2, .2]), sensor_bluetooth=(rune, [17, 30.6, 47.4, 4.6, 18.4, 46, 59.4, 5, 1]), bar_bluetooth=(rune, [3.5, 7.5, 12, .8, 4.5, 11.5, 15.2, 1.4, 1]),
 menu_wifi=(wifi, [32, 6, 51.4, 29, 23, 10, 19.4, 31.6, 23, 10, 41, 35.4, 6.4, 6.4]), bar_wifi=(wifi, [8, 1, 13, 7, 6, 2.6, 5, 8, 5.7, 2.6, 10.4, 9, 1.4, 1.4]),
 menu_sysinfo=(grid, [5, 6, 26, 2, 4]),
 icon_cool=(flake, [24, 24, 24, 4, 50, 15, 7, 4]))
def fitgeo(name, T, budget=90, starts=8):
    """the search from the rough start, then from slightly changed results (fixed seed), the best counts"""
    rng = np.random.default_rng(1); best = fit1(name, T, None, budget/starts)
    for k in range(starts-1):
        p = np.array(best[0]); q = fit1(name, T, list(p + rng.normal(0, 1, len(p))*np.maximum(np.abs(p)*.03, .25)), budget/starts)
        if q[2]['score'] < best[2]['score']: best = q
    return best
def fit1(name, T, start, budget):
    f, p = START[name]; p = list(map(float, start or p)); H, W = T.a.shape
    def shp(p): return parse(''.join(f(p)), (0, 0, W, H))[0]
    def val(p, soft):
        try: a = render(shp(p), (W/BASE, 0, 0, W/BASE, 0, 0), W)
        except (ValueError, ZeroDivisionError): return 1e3
        return 100*T.soft(a) if soft else float(T.measure(a)['score'])
    t = time.time()
    for soft in (True, False, True, False):
        best = val(p, soft); inc = [max(abs(x)*.04, .4) if x > 0 else 4. for x in p]
        while max(inc) > .02 and time.time()-t < budget:
            for i in range(len(p)):
                hit = False
                for s in (1, -1):
                    q = list(p); q[i] += s*inc[i]; v = val(q, soft)
                    if v < best-1e-4: best, p, hit = v, q, True; break
                inc[i] *= 1.6 if hit else .5
                inc[i] = min(max(inc[i], .005), 6)
            if all(x <= .02 for x in inc): break
    a = render(shp(p), (W/BASE, 0, 0, W/BASE, 0, 0), W); return p, ''.join(f(p)), T.measure(a), a
def search(name):
    """fits the template to the original and saves the numbers in the form of choice.json"""
    T = Target(org(name)); p, body, m, _ = fitgeo(name, T); json.dump(dict(shape=name, p=p), open(f'{WORK}/results/shape_{name}.json', 'w'))
    print('%-17s score %.1f  area %.1f line %.2f far %.1f' % (name, m['score'], m['area'], m['line'], m['far']), flush=True)
