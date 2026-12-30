"""Looks for an icon in all free sets: thumbnails first, then the exact fit of the best by shape and the best by name."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drawing import *
import drawing

WORD = dict(heat_outer='fire|flame|heat|burn|hot|gas|campfire|torch|bonfire|calories|trending|drop.*|spark|blaze|tulip|leaf', heat_inner='fire|flame|heat|burn|hot|gas|torch|drop.*|water|leaf|blaze|mountain|tent|triangle|tree|spark|peak',
 mqtt_cloud='cloud.*|weather', heat_hole='x',
 icon_heat='fire|flame|heat|burn|hot|gas|campfire|torch|bonfire|calories|trending', icon_manual='hand|palm|stop|manual|five|glove|high-?five|raise|wave|gesture',
 icon_off='power|shutdown|standby|switch-off|turn-off|toggle-off', icon_refresh='refresh|cached|sync|reload|rotate|update|loop|arrows?-.*|recycle|repeat|cycle|convert|exchange|swap',
 menu_reset='rotate|undo|reset|restore|refresh|restart|reload|counter|back-?up|history|arrow|replay|anticlockwise|ccw|revert',
 menu_schedule='calendar|schedul|event|agenda|date|appointment|timetable', sensor_builtin='cpu|chip|processor|micro.*|circuit|memory|integrated|ic|ai|hardware|board|core|semiconductor',
 sensor_external='cable|wire|plug|connect.*|cord|route|jack|patch|path|curve|link|flow|git|node|pipeline', icon_water='drop.*|water|blood|liquid|humidity|rain|moisture|oil|ink|opacity|invert.*|blur|fluid|tint',
 icon_cool='snow.*|cool|cold|freez.*|frost|ice|winter|ac|air|mode', sensor_bluetooth='bluetooth.*', bar_bluetooth='bluetooth.*', menu_wifi='wifi.*|wi|wireless|signal|network', bar_wifi='wifi.*|wi|wireless|signal|network',
 menu_sysinfo='grid|squares?|apps?|dashboard|categor.*|widgets?|modules?|four|tiles?|layout|blocks|quadrant|view|components?|menu', icon_add='add|plus|create|new', icon_delete='close|x|cancel|delete|remove|cross|times|error|dismiss|clear|multiply',
 icon_menu='menu|list|bars|hamburger|lines|justify|navigation|equal|align|rows', arrow_left='chevron|caret|arrow|angle|back|left|prev.*|cheveron|expand', arrow_right='chevron|caret|arrow|angle|right|next|forward|cheveron|expand',
 menu_display='brightness|display|screen|monitor|contrast|settings', cloud='cloud.*|weather', bar_opentherm='boiler|radiator|orbit|planet|heater|pipe|saturn|therm.*|pencil|pen|edit|tag|link|connect.*|label|bookmark|column|device|slash|contrast|half|tilt|swatch|atom|galaxy|satellite|ring')
BADW = re.compile(r'(^|-)(off|slash|disabled|microsoft|windows|logo)(-|$)', re.I)
UP = (0, 4)                                                       # upright icons: as drawn or mirrored, both are fitted
ORIS = dict.fromkeys('icon_heat heat_outer heat_inner icon_manual icon_water mqtt_cloud menu_schedule icon_off menu_wifi bar_wifi icon_menu menu_display sensor_bluetooth bar_bluetooth'.split(), UP)
def best(sh, T, oris=range(8), full=True):
    """quick look at the drawn boxes in every orientation, then the fit of the best two"""
    H, W = T.a.shape; o = []
    for k in oris:
        m, b = place(sh, T, k)
        if b is None or b[2]-b[0] < 1 or b[3]-b[1] < 1: return None
        r = ((b[2]-b[0])/(b[3]-b[1]))/((T.box[2]-T.box[0])/(T.box[3]-T.box[1]))
        if not 0.55 < r < 1.8: continue
        o.append((T.soft(render(sh, matrix(m, b, (1, 1, 0, 0), T), W, H)), k))
    o.sort(); res = None
    L = []
    for q, k in o[:2]:
        f = fit(sh, T, k, uniform=True, stop=.2)
        if f: L.append((*f, k))
    L.sort(key=lambda x: x[0])
    return L if len(oris) == 2 else L[:1]
def rank(n, T, names, load=get, keep=60, pol=40):
    """names -> best list: quick fit of all, then the search on the score for the best. One entry per drawing"""
    R = []; cnt = 0
    for c in names:
        cnt += 1
        try: sh = load(c); L_ = best(sh, T, ORIS.get(n, range(8)))
        except Exception: continue
        for r in L_ or (): R.append((r[0], c, r[3], r[1], sh))
        if len(R) > 1200: R.sort(key=lambda x: x[0]); del R[300:]
    R.sort(key=lambda x: x[0]); L = []; pics = []
    for v, c, o, p, sh in R[:260]:
        m, b = place(sh, T, o, p[5]); a = render(sh, matrix(m, b, p, T), T.a.shape[1], dw=p[4])
        if any(np.abs(a-z).mean() < .004 for z in pics): continue
        pics.append(a); L.append((T.measure(a)['score'], c, o, p, sh))
    L.sort(key=lambda x: x[0]); out = []
    for v, c, o, p, sh in L[:pol]:
        v, q = polish(sh, T, o, p, stop=.06); m, b = place(sh, T, o, q[5]); a = render(sh, matrix(m, b, q, T), T.a.shape[1], dw=q[4])
        out.append((float(v), c, o, [float(x) for x in q], {k: (float(x) if k != 'topo' else x) for k, x in T.measure(a).items()}))
    out.sort(key=lambda x: x[0]); return cnt, out[:keep]
def show(out, n=10):
    for s, c, o, p, m in out[:n]: print('  %5.1f area %4.1f line %.2f far %4.1f box %4.1f topo %s  %s o%d dw %.2f turn %.0f [%s]' % (s, m['area'], m['line'], m['far'], m['box'], m['topo'], c, o, p[4], p[5], COL[c.split(':')[0]]['license']['spdx'] if ':' in c else ''))
N = 24
def norm24(a, t=.12):
    x0, y0, x1, y1 = ink_box(a, t); c = a[y0:y1, x0:x1]; h, w = c.shape; k = N/max(h, w); im = Image.fromarray((c*255).astype('uint8')).resize((max(1, round(w*k)), max(1, round(h*k))), Image.BOX if k < 1 else Image.BILINEAR)
    o = np.zeros((N, N), np.float32); b = np.asarray(im, np.float32)/255; y, x = (N-b.shape[0])//2, (N-b.shape[1])//2; o[y:y+b.shape[0], x:x+b.shape[1]] = b; return o
def feat(A): A = nd.gaussian_filter(A, (0, .9, .9)).reshape(len(A), -1); A = A-A.mean(1, keepdims=True); return A/(np.linalg.norm(A, axis=1, keepdims=True)+1e-6)
def targets(a, name=''):
    """the original in 8 orientations and with 5 line widths, so that an icon with another line width is found too"""
    big = nd.zoom(np.pad(a, 6), 4, order=1).clip(0, 1); d = nd.distance_transform_edt(big > .5) - nd.distance_transform_edt(big <= .5); o = []
    for w in (-5, -2.5, 0, 3, 6, 10):
        b = np.clip(d + w + .5, 0, 1).astype(np.float32)
        if (b > .5).sum() < 60: continue
        b = norm24(b)
        for k in (range(1) if name in ORIS else range(4)): r = np.rot90(b, k); o += [r, r[:, ::-1]]
    return feat(np.stack(o))
def first_pass(names, every=300, named=300):
    """all thumbnails once: per original the best by shape whatever their name, and the best among those with a fitting name"""
    Q = {n: targets(org(n), n) for n in names}; C = {n: ([], []) for n in names}; rx = {n: re.compile(r'(^|[-:])(' + WORD.get(n, 'x') + r')(\d*)(-|$)', re.I) for n in names}
    for f in sorted(os.listdir(WORK + '/thumbs')):
        if not f.endswith('.npz'): continue
        z = np.load(WORK + '/thumbs/' + f); k = z['k']; A = z['a']; ok = np.array([not BADW.search(x) for x in k])
        for i in range(0, len(k), 8000):
            F = feat(A[i:i+8000].astype(np.float32)/255)
            for n in names:
                s = (F @ Q[n].T).max(1); s[~ok[i:i+8000]] = -1
                for j in np.argsort(-s)[:150]:
                    if s[j] > .5: C[n][0].append((float(s[j]), str(k[i+j])))
                for j in np.where(s > .25)[0]:
                    if rx[n].search(k[i+j]): C[n][1].append((float(s[j]), str(k[i+j])))
    return {n: list(dict.fromkeys([c for s, c in sorted(C[n][0], reverse=True)[:every]] + [c for s, c in sorted(C[n][1], reverse=True)[:named]])) for n in names}
def search(names):
    """results/search_NAME.json: [score, icon, orientation, p, measures], best first"""
    t = time.time(); C = first_pass(names); print('first pass %.0f s' % (time.time()-t), {n: len(C[n]) for n in names}, flush=True); need = {}; loaded = {}
    for n in names:
        for c in C[n]: need.setdefault(c.split(':')[0], set()).add(c)
    for p in sorted(need):
        for c in need[p]:
            try: loaded[c] = get(c)
            except Exception: pass                    # a drawing with something that parse() does not know
        drawing._cache.clear()
    for n in names:
        T = Target(org(n)); cnt, out = rank(n, T, C[n], loaded.__getitem__); json.dump(out, open(f'{WORK}/results/search_{n}.json', 'w')); print(n, cnt, 'fitted, %.0f s' % (time.time()-t), 'parts and holes of the original', T.topo); show(out, 8); sys.stdout.flush()
