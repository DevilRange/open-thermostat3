"""Fitted icons -> plain paths in the pixels of the picture (viewBox = picture), one <path> per icon part; line widths, joins and cuts are worked in"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drawing import *
import pathops as po

CAP = {0: po.LineCap.BUTT_CAP, 1: po.LineCap.ROUND_CAP, 2: po.LineCap.SQUARE_CAP}; JOIN = {0: po.LineJoin.MITER_JOIN, 1: po.LineJoin.ROUND_JOIN, 2: po.LineJoin.BEVEL_JOIN}
U = 256.0                                                    # work in 1/256 pixel, Skia's boolean code likes larger numbers
def path_of(subs, M):
    f = lambda x, y: ((M[0]*x + M[2]*y + M[4])*U, (M[1]*x + M[3]*y + M[5])*U); p = po.Path()
    for sp in subs:
        for t, q in sp:
            if t == 0: p.moveTo(*f(*q))
            elif t == 1: p.lineTo(*f(*q))
            elif t == 2: p.cubicTo(*f(*q[:2]), *f(*q[2:4]), *f(*q[4:]))
            else: p.close()
    return p
def solid(sh, M, dw):
    """the drawn area of an icon as one path without lines"""
    k = math.sqrt(abs(M[0]*M[3] - M[1]*M[2])); al = po.Path(); b = po.OpBuilder(fix_winding=True)
    for s in sh:
        if s['fill']:
            p = path_of(s['subs'], M); p.fillType = po.FillType.EVEN_ODD if s['eo'] else po.FillType.WINDING; q = po.Path(p); q.simplify(fix_winding=True)
            if not s['sw'] and abs(dw) > .01:
                l = path_of(s['subs'], M)
                l.stroke(abs(dw)*U, po.LineCap.ROUND_CAP, po.LineJoin.ROUND_JOIN, 4); l.convertConicsToQuads(1); q = po.op(q, l, po.PathOp.UNION if dw > 0 else po.PathOp.DIFFERENCE)
            b.add(q, po.PathOp.UNION)
        if s['sw']:
            w = s['sw']*k + dw
            for sp in s['subs']:
                l = path_of([sp], M); l.stroke(w*U, CAP[s['cap']], JOIN[s['join']], 4); l.convertConicsToQuads(1); l.simplify(fix_winding=True); b.add(l, po.PathOp.UNION)
    return b.resolve()
def text(p):
    n = lambda v: ('%.3f' % (v/U)).rstrip('0').rstrip('.').replace('-0.', '-.').lstrip('0') or '0'; o = ''
    for v, q in p.segments:
        c = [x for a in q for x in a]; s = ' '.join(n(x) for x in c)
        if v == 'moveTo': o += 'M' + s
        elif v == 'lineTo': o += 'L' + s
        elif v == 'curveTo': o += 'C' + s
        elif v == 'qCurveTo':                                # TrueType style: points between are implied
            for i in range(len(q)-1): e = q[-1] if i == len(q)-2 else ((q[i][0]+q[i+1][0])/2, (q[i][1]+q[i+1][1])/2); o += 'Q' + ' '.join(n(x) for x in (*q[i], *e))
        elif v in ('closePath', 'endPath'): o += 'Z'
    return o
def fitted(sh, o, p, T):
    m, b = place(sh, T, o, p[5]); return solid(sh, matrix(m, b, p, T), p[4])
