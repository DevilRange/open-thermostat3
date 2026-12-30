"""Icons made of parts of free icons: the flame (a flame with a smaller one cut out), the cloud with the word MQTT, the calendar with another clock."""
import glob, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drawing import *
from deliver import word_shape

CLOCK = (46.664, 46.669, 13.319, 2.66, 17.953)      # the clock of the original schedule icon: centre, radius, line width, radius of the empty ring around it


def flame(pairs=()):
    """best outer shapes with best openings (results of search heat_outer and heat_inner) and the given pairs, then all twelve numbers together"""
    T, To, Ti = Target(org('icon_heat')), Target(org('heat_outer')), Target(org('heat_inner')); names = re.compile('flame|fire|hot|burn|heat'); R = []; done = {}
    def shot(c, o, p, t): m, b = place(SH[c], t, o, p[5]); return render(SH[c], matrix(m, b, p, t), 48, dw=p[4])
    A = [r[1:4] for r in json.load(open(f'{WORK}/results/search_heat_outer.json')) if names.search(r[1])]; B = [r[1:4] for r in json.load(open(f'{WORK}/results/search_heat_inner.json'))][:24]
    pairs = [(next(a for a in A if a[0] == x), (y, o, [1., 1., 0., 0., 0., 0.])) for x, y, o in pairs]; SH = {c: get(c) for c, *_ in A[:9] + B + [q for p in pairs for q in p]}
    for a in A[:9]:
        s = shot(*a, To); R += [(T.measure(s*(1-shot(*b, Ti)))['score'], a, b) for b in B]
    out = []
    for _, a, b in [(0, *p) for p in pairs] + sorted(R, key=lambda r: r[0])[:40]:
        if done.setdefault(a[0], 0) >= 3 + len(pairs): continue
        done[a[0]] += 1; f = lambda q: float(T.measure(shot(a[0], a[1], q[0], To)*(1-shot(b[0], b[1], q[1], Ti)))['score']); p = [list(a[2]), list(b[2])]; r0 = [q[0]/q[1] for q in p]; best = f(p); st = 1.
        while st > .06:
            moved = False
            for w, i, s in ((w, i, s) for w in (0, 1) for i in range(6) for s in (1, -1)):
                q = [list(p[0]), list(p[1])]; q[w][i] += s*st*(.05, .05, .7, .7, .4, 4.)[i]*(1 if w else .5)
                if abs(q[w][5]) > (25 if w else 12) or not .8 < q[w][0]/q[w][1]/r0[w] < 1.25: continue
                v = f(q)
                if v < best-1e-3: best, p, moved = v, q, True
            if not moved: st /= 2
        out.append((best, dict(cut=[[a[0], a[1], p[0]], [b[0], b[1], p[1]]]))); print('%.1f %s - %s' % (best, a[0], b[0]), flush=True)
    json.dump(sorted(out, key=lambda r: r[0]), open(f'{WORK}/results/flame.json', 'w'))


def word():
    """MQTT in every font of the work folder, fitted to the word of the original"""
    T = Target(org('mqtt_word')); R = []
    for f in sorted(glob.glob(WORK + '/fonts/*.woff2')):
        font = os.path.basename(f)[:-6]; sh = word_shape(font); v, q = polish(sh, T, 0, fit(sh, T, 0)[1], asp=.08, turn=.01); R.append((float(v), font, [float(x) for x in q]))
    R.sort(); json.dump(R, open(f'{WORK}/results/word.json', 'w')); print('\n'.join('%.1f %s' % r[:2] for r in R[:8]))


def calendar(sheet='healthicons:i-schedule-school-date-time-outline', away=((1, 0), (2, 2)), clocks=('bx:time-five', 'tabler:clock-hour-5', 'tabler:clock-hour-4', 'tabler:clock', 'uil:clock-five', 'humbleicons:clock')):
    """a free calendar without its clock, and a free clock in the place of the original's"""
    a = org('menu_schedule'); x, y, r, w, gap = CLOCK; yy, xx = np.mgrid[:64, :64]; d = np.hypot(xx+.5-x, yy+.5-y); hole = np.clip(d-gap+.5, 0, 1).astype(np.float32)
    class Outside(Target):
        def quick(self, b): return Target.quick(self, b*hole)
        def soft(self, b): return Target.soft(self, b*hole)
    Tc = Outside((a*hole).astype(np.float32)); Tc.box = ink_box(a*hole, .3); Tk = Target((a*(d < r+w/2+1)).astype(np.float32)); page = drop(get(sheet), set(away)); R = []
    q = min((fit(page, Tc, 0, uniform=False, stop=.03, start=[1, 1, 0, 0, v, 0], steps=(.01, .01, .3, .3, .4)) for v in (0, -.5, -1, -1.5)), key=lambda z: z[0])
    for c in clocks: s = get(c); v, p = polish(s, Tk, 0, fit(s, Tk, 0, stop=.05)[1], asp=.02, turn=12); R.append((float(v), c, [float(z) for z in p]))
    R.sort(); print('%.1f %s' % R[0][:2]); json.dump(dict(calendar=[sheet, [float(z) for z in q[1]]], drop=list(away), hole=[x, y, gap], clock=[R[0][1], R[0][2]], clock_radius=r+w/2+1), open(f'{WORK}/results/calendar.json', 'w'))
