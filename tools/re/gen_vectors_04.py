#!/usr/bin/env python3
"""Vectors for specs/04-hybrid.md: runs the original 3.0.0 machine code in xtfast and records inputs and outputs.
Usage: python3 tools/re/gen_vectors_04.py [output dir, default specs/vectors]      Format: see "Test vectors" in the spec."""
import json, math, os, random, struct, sys
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from xtfast import Fast, f2b, b2f
NAN = float('nan'); F = lambda x: b2f(f2b(x))
FW = open(os.path.join(HERE, '../../reference/firmware/3.0.0-stock.bin'), 'rb').read()
def fs(b):                                      # float bits -> "bits=readable"
    v = b2f(b); return f'{b:08x}=' + ('NaN' if v != v else repr(float(f'{v:.6g}')))
# ---- original object
CFG = [('flowAtDesign', 'f', 55.), ('outDesign', 'f', -10.), ('emitExp', 'f', 1.25), ('outFilterH', 'f', 2.), ('bldTimeConstH', 'f', 25.), ('trimAuth', 'f', 8.),
       ('kpBase', 'f', 2.5), ('trimTi', 'f', 6000.), ('trimKd', 'f', 0.), ('deadband', 'f', .3), ('fbKp', 'f', 30.), ('fbKi', 'f', .01), ('minBurnSec', 'H', 180),
       ('minOffSec', 'H', 300), ('maxCyclesH', 'B3x', 6), ('dmRelease', 'f', 30.), ('rampLimit', 'f', 1.5), ('condTarget', 'f', 52.), ('heatLimitD', 'f', 3.),
       ('emitterCap', 'f', 0.), ('boilerFloor', 'f', 0.), ('quickSetback', 'B', 1), ('frostProt', 'B2x', 1), ('frostTemp', 'f', 6.), ('frostFlow', 'f', 35.),
       ('pwmLowLoad', 'B', 1), ('adaptCurve', 'B2x', 1), ('emitBase', 'f', 27.), ('applType', 'B3x', 0), ('chMax', 'f', 80.)]
INP = [('now', 'I', 0), ('room', 'f', 20.), ('sp', 'f', 20.), ('out', 'f', NAN), ('flow', 'f', NAN), ('ret', 'f', NAN), ('mod', 'f', NAN), ('kw', 'f', 24.), ('minMod', 'f', 15.),
       ('hour', 'b', -1), ('flame', 'B', 0), ('chActive', 'B', 0), ('dhwActive', 'B', 0), ('sensorBad', 'B', 0), ('enabled', 'B', 1), ('hpLikely', 'B', 0), ('lowLoadOk', 'B', 1)]
OUT = [('tset', 0, 'f'), ('ch', 4, 'B'), ('state', 5, 'B'), ('tsetFF', 8, 'f'), ('trim', 0xc, 'f'), ('outEff', 0x10, 'f'), ('outAtt', 0x14, 'f'), ('dm', 0x18, 'f'), ('dutyPct', 0x1c, 'f'),
       ('ffAbsent', 0x20, 'B'), ('heatLimited', 0x21, 'B'), ('coasting', 0x22, 'B'), ('condGuard', 0x23, 'B'), ('openWindow', 0x24, 'B'), ('reachAssist', 0x25, 'B')]
INNER = [('I', 0xb0, 'f'), ('gain', 0xb4, 'f'), ('J', 0xcc, 'f'), ('demand', 0x2ec, 'f'), ('learnedFlow', 0x88, 'f'), ('steadyFlow', 0x154, 'f'), ('opv', 0x15c, 'f'), ('demandHours', 0x160, 'f'),
         ('avgRet', 0x188, 'f'), ('guard', 0x17c, 'f'), ('lastTset', 0x18c, 'f'), ('starts', 0x164, 'B'), ('lastBurn', 0x148, 'I'), ('prevBurn', 0x14c, 'I'), ('meanBurn', 0x230, 'f'), ('below54', 0x24c, 'f'), ('mse', 0x240, 'f')]
def pack(tab, d): return struct.pack('<' + ''.join(t for _, t, _ in tab), *[d[n] for n, _, _ in tab])
class Orig:
    def __init__(s, fw=FW): s.e = Fast(fw); R = s.e.R; s.H, s.I, s.C, s.O, s.L = R + 0x1000, R + 0x100, R + 0x200, R + 0x300, R + 0x400
    def new(s, cfg, restore=None):
        s.e.put(s.H, bytes(0x300)); s.e.call(0x4201fa8c, s.H); s.config(cfg)
        if restore: s.restore(restore)
    def config(s, c): s.e.put(s.C, pack(CFG, c)); s.e.call(0x420375bc, s.H, s.C)
    def restore(s, v): s.e.put(s.L, struct.pack('<6I', *[f2b(v[k]) for k in ('learnedFlow', 'I', 'preheatMinPerK', 'steadyFlow', 'opv', 'demandHours')])); s.e.call(0x42037604, s.H, s.L)
    def update(s, i): s.e.put(s.I, pack(INP, i)); s.e.call(0x420376b0, s.O, s.H, s.I); return s.e.get(s.O, 0x28)
    def state(s): return s.e.get(s.H, 0x2f8)
def rec(tab, b, prev):                          # named values that changed
    r = {}
    for n, o, t in tab:
        v = struct.unpack_from('<I' if t == 'f' else '<' + t, b, o)[0]; v = fs(v) if t == 'f' else v
        if prev.get(n) != v: r[n] = prev[n] = v
    return r
RESTORE0 = dict(learnedFlow=NAN, I=0., preheatMinPerK=30., steadyFlow=NAN, opv=NAN, demandHours=0.)
class Seq:
    """One recorded sequence. step(ms, inputs...) advances the clock and calls the algorithm."""
    def __init__(s, o, name, about, cfg={}, restore=None, now=1000, inner=60, **inp):
        s.o = o; s.c = {n: d for n, _, d in CFG}; s.c.update(cfg); s.o.new(s.c, dict(RESTORE0, **restore) if restore else None); s.i = {n: d for n, _, d in INP}; s.i['now'] = now
        s.i.update(inp); s.pi = {}; s.po = {}; s.pn = {}; s.rows = []; s.n = 0; s.inner = inner; s.out = {}; s.st = 0
        s.d = dict(name=name, about=about, config=s.cj(cfg), restore={k: fs(f2b(v)) for k, v in dict(RESTORE0, **restore).items()} if restore else None, start=now, inner_every=inner, steps=s.rows)
    def cj(s, c): t = {n: t for n, t, _ in CFG}; return {k: fs(f2b(v)) if t[k] == 'f' else v for k, v in c.items()}
    def config(s, **k): s.c.update(k); s.o.config(s.c); s.rows.append({'config': s.cj(k)})
    def val(s, off, t='f'): return struct.unpack_from('<' + t, s.o.state(), off)[0]
    def step(s, ms=1000, **k):
        s.i.update(k); s.i['now'] = (s.i['now'] + ms) & 0xffffffff; b = s.o.update(s.i); row = {'ms': ms}
        ii = {n: (fs(f2b(s.i[n])) if t == 'f' else int(s.i[n])) for n, t, _ in INP if n not in ('now', 'kw')}
        d = {n: v for n, v in ii.items() if s.pi.get(n) != v}; s.pi = ii
        if d: row['in'] = d
        r = rec(OUT, b, s.po)
        if r: row['out'] = r
        s.n += 1
        if s.n % s.inner == 0:
            r = rec(INNER, s.o.state(), s.pn)
            if r: row['inner'] = r
        p = s.rows[-1] if s.rows else {}
        if len(row) == 1 and p.get('ms') == ms and set(p) <= {'ms', 'n'}: p['n'] = p.get('n', 1) + 1
        else: s.rows.append(row)
        s.out = {n: struct.unpack_from('<' + t, b, o)[0] for n, o, t in OUT}; s.st = s.out['state']; return s.out
    def run(s, sec, ms=10000, **k):
        for _ in range(int(sec * 1000 / ms)): s.step(ms, **k)
        return s.out
    def end(s): s.d['end'] = rec(INNER, s.o.state(), {}); return s.d
class Plant:
    """Rough boiler and house, only to get plausible inputs. Values rounded like OpenTherm data. Not part of what is tested."""
    def __init__(s, q, room, flow, out, power=12., load=.02, minp=.2, cut=5., firm=True, stag=.005):
        s.q = q; s.room = room; s.flow = flow; s.ret = flow - 4; s.o = out; s.P = power; s.k = load; s.min = minp; s.cut = cut; s.f = 0; s.filt = F(round(room, 1)); s.firm = firm; s.warm = 0.; s.stag = stag
    def go(s, ms=1000, dhw=0, n=1, **k):
        for _ in range(n):
            q = s.q; dt = ms / 1000; o = q.out or dict(ch=0, tset=10.); ch = o['ch'] and not dhw
            if dhw: s.f = 1
            elif not ch or s.flow > o['tset'] + s.cut: s.f = 0
            elif s.flow < o['tset'] - 2: s.f = 1
            m = 0.
            if s.f: m = 1. if dhw else min(1., max(s.min, (o['tset'] - s.flow) / 8 + .2)); s.flow += s.P * m * dt / 60 * (1.5 if dhw else 1.)
            s.flow += (s.room - s.flow) * min(.9, (s.k if ch else s.stag) * dt / 60)      # pump off: only standing losses
            s.flow = min(s.flow, 75. if dhw else 88.); s.ret += (s.flow - 6 * max(m, .3) - s.ret) * min(.9, dt / 40); hot = s.flow if ch else s.room + 5
            s.room += ((hot - s.room) * .02 - (s.room - s.o) * .025 + s.warm) * dt / 3600 * 1.6; s.filt = F(s.filt + (round(s.room, 1) - s.filt) * min(1., .00833 * dt))
            q.step(ms, room=s.filt, flow=round(s.flow * 4) / 4, ret=round(s.ret * 4) / 4, mod=float(round(m * 100)), flame=s.f, chActive=int(bool(ch) or bool(dhw and s.firm)), dhwActive=int(dhw), **k)
        return q.out
# ---- stage vectors
def stages(o):
    e = o.e; R = e.R; P = R + 0x800; rnd = random.Random(4); U = rnd.uniform; Ch = rnd.choice; out = {}
    pf = lambda a, v: e.wr(a, f2b(v), 4); gf = lambda a: fs(e.rd(a, 4)); S = lambda *v: [fs(f2b(x)) for x in v]
    xy = [(0., .8), (1., .8), (1.2, 1.), (1e-6, 1 / 1.4)] + [(U(0, 1.2), 1 / F(Ch([1, 1.05, 1.1, 1.15, 1.2, 1.25, 1.3, 1.35, 1.4]))) for _ in range(300)]
    out['pow'] = {'fields': ['x', 'y', 'result'], 'rows': [S(x, y) + [fs(e.call(0x4211f510, f2b(x), f2b(y)))] for x, y in xy]}
    rows = []
    for v, tau, x, dt in [(NAN, 60., 5., 1.), (5., 60., NAN, 1.), (5., 2., 6., 10.)] + [(U(-10, 60), Ch([60., 300., 600., 7200., 90000.]), U(-10, 60), Ch([1., .25, 1.049, 10., 3.3])) for _ in range(60)]:
        pf(P, tau); pf(P + 4, v); e.call(0x42035f98, P, f2b(x), f2b(dt)); rows.append(S(v, tau, x, dt) + [gf(P + 4)])
    out['ema'] = {'fields': ['v', 'tau', 'x', 'dt', 'v after'], 'rows': rows}
    rows = []; cases = [(21., -10., 60., 1.3), (21., 5., 60., 1.3), (21., 12., 60., 1.3)] + [(Ch([15., 18., 20., 21., 22.5, 24.]), U(-20, 26), Ch([28., 35., 45., 55., 70., 85.]), Ch([1., 1.1, 1.25, 1.3, 1.4])) for _ in range(150)]
    for k, (sp, t, fl, n) in enumerate(cases):
        f1 = t; f2 = t + U(-3, 3) if k > 2 else t; lf = Ch([NAN, NAN, fl + U(-5, 5)]) if k > 2 else NAN
        for a, v in ((4, f1), (0xc, f2), (0x18, fl), (0x1c, lf), (0x20, -10.), (0x24, n)): pf(P + a, v)
        e.wr(P + 0x28, 1000, 4); e.wr(P + 0x2c, 1, 1); r = e.call(0x420360a4, P, f2b(sp), 2000); rows.append(S(sp, f1, f2, fl, lf, n) + [fs(r)])
    out['curve'] = {'fields': ['sp', 'f1', 'f2', 'flowAtDesign', 'learnedFlow', 'emitExp', 'result'], 'note': 'outDesign -10, outside valid', 'rows': rows}
    rows = []
    for k in range(200):
        A = Ch([8., 8., 3., 15., 0.]); kp = Ch([1., 2.5, 5.]); Kd = Ch([0., 0., 0., 300.]); I = U(-A, A) if k % 9 else 0.; r1 = U(-1e-3, 1e-3); r2 = U(-1e-3, 1e-3); sp = Ch([18., 20., 21.5])
        err = Ch([NAN, .3, 1.5, U(-.3, .3), U(-1.6, 1.6), U(-3, 3)]); c = Ch([sp, U(sp, 80), U(25, 60)]); rate = Ch([NAN, U(-1e-3, 1e-3)]); dt = Ch([10., 10.049, 60., 600.]); inh = int(rnd.random() < .3)
        for a, v in ((0, A), (4, kp), (8, 6000.), (0xc, Kd), (0x10, .3), (0x14, I), (0x18, 2.), (0x1c, r1), (0x20, r2)): pf(P + a, v)
        r = e.call(0x420361d0, P, f2b(err), f2b(c), f2b(sp), f2b(rate), f2b(dt), inh)
        rows.append(S(A, kp, Kd, I, r1, r2, err, c, sp, rate, dt) + [inh, fs(r), gf(P + 0x14), gf(P + 0x18), gf(P + 0x1c), gf(P + 0x20)])
    out['trim update'] = {'fields': ['trimAuth', 'kpBase', 'trimKd', 'I', 'r1', 'r2', 'err', 'curve', 'sp', 'rate', 'dt', 'inhibit', 'result', 'I after', 'gain after', 'r1 after', 'r2 after'],
                          'note': 'trimTi 6000, deadband 0.3, gain before 2', 'rows': rows}
    rows = []
    for _ in range(60):
        A = Ch([8., 3., 15.]); g = U(1, 6); x = U(-20, 20); er = Ch([NAN, U(-3, 3)]); pf(P, A); pf(P + 0x18, g); e.call(0x42121bf0, P, f2b(x), f2b(er)); rows.append(S(A, g, x, er) + [gf(P + 0x14)])
    out['trim preset'] = {'fields': ['trimAuth', 'gain', 'x', 'err', 'I after'], 'rows': rows}
    rows = []
    for _ in range(100):
        kp = Ch([10., 30., 5.]); ki = Ch([.003, .01]); M = Ch([80., 60., 45.]); J = U(10, M); er = Ch([NAN, U(-3, 3), U(-.5, .5)]); dt = Ch([10., 10.049, 300.])
        for a, v in ((0, kp), (4, ki), (8, M), (0xc, J)): pf(P + a, v)
        r = e.call(0x42121c2c, P, f2b(er), f2b(dt)); a1 = gf(P + 0xc); fl = Ch([NAN, U(10, 80)]); e.call(0x42121c88, P, f2b(fl), f2b(er)); rows.append(S(kp, ki, M, J, er, dt) + [fs(r), a1, fs(f2b(fl)), gf(P + 0xc)])
    out['fallback'] = {'fields': ['Kp', 'Ki', 'M', 'J', 'err', 'dt', 'result', 'J after update', 'preset flow', 'J after preset'], 'note': 'update, then preset with the same err', 'rows': rows}
    rows = []
    for k in range(200):
        mb = Ch([60, 180, 300, 600, 900]); n = Ch([0, 2, 3, 6, 6, 12]); d = Ch([0., .01, .02, 1., U(0, 1), U(0, 1), U(0, .3), U(.7, 1)])
        e.wr(P + 0x30, mb, 2); e.wr(P + 0x34, n, 1); e.call(0x4203659c, P, f2b(d)); rows.append([mb, n, fs(f2b(d)), e.rd(P + 0xd0, 4), e.rd(P + 0xd4, 4)])
    out['pulse times'] = {'fields': ['minBurnSec', 'maxCyclesH', 'duty', 'on s', 'off s'], 'rows': rows}
    rows = []
    for _ in range(80):
        M = U(10, 120); de = Ch([U(-1, 8), 1., 2.]); ot = Ch([NAN, U(-20, 30)]); mx = Ch([30., 180., 360.]); v = Ch([U(0, 3), U(1, 450), 1., 400., U(5, 130)])
        pf(P + 0x28, M); r = e.call(0x42037244, P, f2b(de), f2b(ot), f2b(mx)); e.call(0x420372d8, P, f2b(v)); rows.append(S(M, de, ot, mx) + [fs(r), fs(f2b(v)), gf(P + 0x28)])
    out['preheat'] = {'fields': ['preheatMinPerK', 'deficit', 'outside', 'maxPreheatMin', 'lead min', 'observed min/K', 'preheatMinPerK after'], 'rows': rows}
    return out
# ---- sequences for the whole algorithm
BASE = dict(out=8., room=20.5, sp=21., ret=30., mod=40.)
def seq_faults(o):
    """Reported faults and their control runs. The spec's defect table refers to these names."""
    out = []; add = lambda q: out.append(q.end())
    def lock(name, about, burn, dhw, tail, after=lambda s: {}, water=lambda s: 60., cfg={}):
        q = Seq(o, name, about, cfg=cfg); q.run(120, flow=30., chActive=1, **BASE); q.run(burn, 1000, flow=36., flame=1)
        for s in range(0, tail):
            if s >= 900 and s % 10 and not s % 3600 < 20: continue
            d = int(s < dhw); ms = 1000 if s <= 900 or s % 3600 < 20 or s % 3600 == 20 else 10000
            kw = dict(flame=d, dhwActive=d, chActive=int(not d and q.st != 3), flow=65. if d else water(s)); kw.update(after(s)); q.step(ms, **kw)
        add(q)
    fall = lambda s: max(25., 60 - round(35 * s / 7200))
    lock('K20 hot water 40 s into a burn', 'hot water for 300 s; the water falls 60 -> 25 degC in 2 h: off-lock until dm <= -30', 40, 300, 7200, water=fall)
    lock('K20 water stays warm', 'as before but the water stays at 60 degC: off-lock never ends', 40, 300, 6 * 3600)
    lock('K20 control: hot water after the minimum burn time', '200 s into the burn: no lock', 200, 300, 1800, water=fall)
    lock('K20 control: hot water without a burn before', 'dm reaches +50 as well, no lock', 0, 300, 1800, water=fall)
    lock('K20 burner goes out by itself after 40 s', 'no hot water, water 36 degC: the lock works as meant', 40, 0, 1200, water=lambda s: 36.)
    lock('K20 released by heating off and on', 'heating off for 10 s after 1 h', 40, 300, 3700, after=lambda s: dict(enabled=int(not 3600 <= s < 3610)))
    lock('K20 not released by a higher setpoint', 'setpoint 21 -> 24 after 1 h', 40, 300, 5400, after=lambda s: dict(sp=24. if s >= 3600 else 21.))
    q = Seq(o, 'K20 variant: idle with dm at +50', 'the room cools from 21.3 to 19.7 degC in 2 h: demand starts at once at +0.1 K although dm is +50'); q.run(3600, out=8., room=21.3, sp=20., flow=60.)
    for k in range(720): q.step(10000, room=F(round(21.3 - 1.6 * k / 720, 2)))
    add(q)
    e = o.e; C = e.R + 0x4008; e.put(C, bytes(0x100))
    def window(name, about, raw, secs, chact=None, **k):
        e.wr(C + 0x70, 0, 1); e.wr(C + 0x74, f2b(.00833), 4); q = Seq(o, name, about + '. The room values have passed the original room filter (0.00833)')
        for s in range(secs):
            e.call(0x42120cd0, C, f2b(raw(s))); ca = (q.out['ch'] if q.out else 0) if chact is None else chact
            q.step(1000, room=b2f(e.rd(C + 0x6c, 4)), out=2., flow=40., ret=35., mod=50., flame=ca, chActive=ca, **dict(dict(sp=23.), **{n: v(s) for n, v in k.items()}))
        add(q)
    window('K21 one step of -0.2 K', 'detected 85 s after the step, ends after 30 min', lambda s: 22.4 if s < 600 else 22.2, 2700)
    window('K21 control: one step of -0.18 K', 'not detected', lambda s: 22.4 if s < 600 else 22.22, 1200)
    window('K21 ended by a rise', '-0.2 K, 15 min later +0.1 K', lambda s: 22.4 if s < 600 else 22.2 if s < 1500 else 22.3, 1900)
    window('K21 setpoint and off/on do not end it', 'setpoint 23 -> 23.5 after 5 min, heating off for 60 s after 10 min', lambda s: 22.4 if s < 600 else 22.2, 1500, sp=lambda s: 23.5 if s >= 900 else 23., enabled=lambda s: int(not 1200 <= s < 1260))
    window('K21 steps of -0.2 K every 15 min, boiler keeps the CH bit', 'every step extends the state, it does not end', lambda s: 22.4 if s < 600 else 22.2 - .2 * ((s - 600) // 900), 6000, chact=1)
    window('K21 same steps, CH bit follows the request', 'ends after 30 min and is detected again at the next step', lambda s: 22.4 if s < 600 else 22.2 - .2 * ((s - 600) // 900), 6000)
    Z = dict(trimAuth=10., kpBase=3., flowAtDesign=52., emitExp=1.3)
    q = Seq(o, 'K22 night setback, then a setpoint rise', 'the trim integrates down to about -8.7 while no heat is requested; next morning it takes 8.6 K off the curve', cfg=Z); q.run(1800, out=8., room=22.6, sp=22., flow=30.)
    for k in range(48): q.run(600, 10000, sp=21., room=F(max(22.6 - k / 30, 21.1)))
    q.run(4 * 3600, sp=22., room=21.8); add(q)
    q = Seq(o, 'K22 control: same rise without the night', 'trim about 0', cfg=Z); q.run(3600, out=8., room=21., sp=21., flow=30.); q.run(4 * 3600, sp=22., room=21.8); add(q)
    q = Seq(o, 'K22 setpoint rise of 4 K in one step', 'cold house, outside 0: the preset takes the integral to -trimAuth, the error is above 1.5 K, so it stays there'); q.run(3600, out=0., room=17., sp=17., flow=35.); q.run(4 * 3600, sp=21.); add(q)
    q = Seq(o, 'K22 control: the same rise in steps of 0.9 K', 'one step per minute: no preset, the trim reaches +8 at once'); q.run(3600, out=0., room=17., sp=17., flow=35.)
    for sp in (17.9, 18.8, 19.7, 20.6, 21.): q.run(60, sp=sp)
    q.run(4 * 3600); add(q)
    for d in (0, 1):
        q = Seq(o, 'K06 outside lost' + (', hot water active all the time' if d else ''), 'curve for 4 more hours, then the fallback; it integrates 0.2 K error up to the CH maximum of 50' + (' also during hot water (defect D2)' if d else ''), cfg=dict(chMax=50.))
        q.run(600, out=5., room=19.8, flow=35.); q.run(4 * 3600 + 60, out=NAN); q.run(5 * 3600, dhwActive=d); q.run(1800, out=5., dhwActive=0); add(q)
    q = Seq(o, 'K07 outside starts at 0.0', 'one minute of 0.0, then the real 12.0 degC'); q.run(60, 1000, out=0., room=20., flow=30.); q.run(9 * 3600, out=12.); add(q)
    q = Seq(o, 'K07 control: outside starts as NaN', 'no value for one minute, then 12.0 degC'); q.run(60, 1000, out=NAN, room=20., flow=30.); q.run(3600, out=12.); add(q)
    q = Seq(o, 'defrost state returns after 24.9 days', 'heat pump; one defrost at the start; 25 days later the state is entered again and ignores a warm room', cfg=dict(applType=2, flowAtDesign=45.), inner=10 ** 9)
    q.run(1200, 5000, out=2., room=20., sp=21., flow=35., ret=30., mod=50., flame=1, chActive=1); q.step(1000, flow=29.); q.run(24.9 * 86400, 60000, flow=35.); q.run(86400, 60000, room=23.); add(q)
    q = Seq(o, 'statistics never roll', 'one burn of 10 min per hour for 30 h; read the counters from "stats"'); 
    for h in range(30): q.run(600, out=8., room=20.5, sp=21., flow=40., ret=30., mod=40., flame=1, chActive=1); q.run(3000, flame=0)
    s = o.state(); q.d['stats'] = dict(bin=struct.unpack_from('<I', s, 0x220)[0], starts=struct.unpack_from('<24H', s, 0x1c0), minutes=struct.unpack_from('<24H', s, 0x1f0)); add(q)
    return out
def seq_normal(o):
    """Ordinary operation, one subject each."""
    out = []; add = lambda q: out.append(q.end())
    q = Seq(o, 'cold start', '1 s steps, one hour, simple boiler and house', hour=7); p = Plant(q, 19., 25., 2.); p.go(n=3600, out=2., sp=20.5); add(q)
    q = Seq(o, 'winter day', '26 hours in 10 s steps: outside wave, setpoint 17/21, hot water three times a day, clock running, night learner', cfg=dict(trimAuth=8.), restore=dict(I=2., learnedFlow=NAN, demandHours=100.)); p = Plant(q, 19.5, 35., 0., load=.06)
    for k in range(9360):
        h = k / 360 % 24; T = round(2 + 5 * math.sin((h - 9) / 24 * 2 * math.pi), 1); p.o = T; p.go(10000, int(h % 8 < .1), out=T, sp=17. if h < 6 or h >= 22 else 21., hour=int(h))
    add(q)
    q = Seq(o, 'pulsing at low load', 'steady flow 45 known, low demand; includes hot water and the end of pulsing by higher load', cfg=dict(flowAtDesign=45.), restore=dict(steadyFlow=45., opv=41., demandHours=60.)); p = Plant(q, 20.4, 30., 12., power=20., load=.05)
    p.go(5000, n=1500, out=12., sp=21.); p.go(5000, 1, n=60); p.go(5000, n=700); p.o = -15.; p.go(5000, n=3500, out=-15.); add(q)
    q = Seq(o, 'pulsing with maxCyclesH 0 and 2', 'configuration changed while running', cfg=dict(flowAtDesign=45., maxCyclesH=2, minBurnSec=300), restore=dict(steadyFlow=45., opv=NAN, demandHours=60.)); p = Plant(q, 20.4, 30., 12., power=20., load=.05)
    p.go(5000, n=2000, out=12., sp=21.); q.config(maxCyclesH=0); p.go(5000, n=1000); q.config(maxCyclesH=6, pwmLowLoad=0); p.go(5000, n=300); q.run(300, lowLoadOk=0); add(q)
    for name, c, seg in (
        ('condensing guard', dict(flowAtDesign=80.), [(4 * 3600, dict(ret=58., room=21.)), (2 * 3600, dict(ret=45.)), (1800, dict(ret=58., room=20.))]),
        ('limits', dict(flowAtDesign=80., emitterCap=48., boilerFloor=40., chMax=70.), [(1800, {}), (1800, dict(out=14.)), (1800, dict(out=-8.))]),
        ('heating limit', dict(bldTimeConstH=5.), [(600, dict(out=12.)), (36000, dict(out=21.)), (600, dict(room=19.9)), (600, dict(room=21.)), (36000, dict(out=5.))]),
        ('quick setback and coasting', {}, [(3600, dict(room=21.)), (3600, dict(sp=18.)), (600, dict(room=18.2)), (600, dict(room=18.)), (1800, dict(sp=21., room=19.))]),
        ('room 0.5 K too warm for 10 min', {}, [(600, {}), (700, dict(room=21.6)), (600, dict(room=21.05)), (600, dict(room=21.1))]),
        ('frost protection', {}, [(600, dict(enabled=0, room=8.)), (600, dict(room=5.9)), (600, dict(room=6.9)), (300, dict(room=7.1)), (300, dict(room=5.5, enabled=1, sp=NAN)), (300, dict(room=7.2)), (600, dict(room=5.5, sp=15.)), (600, dict(room=7.5)), (300, dict(room=5.)), (300, dict(room=NAN))]),
        ('sensors lost', {}, [(1200, {}), (900, dict(room=NAN)), (900, dict(room=20.5)), (900, dict(flow=NAN, ret=NAN)), (900, dict(sp=NAN)), (900, dict(sp=21., sensorBad=1)), (900, dict(sensorBad=0))]),
        ('heating off and on', {}, [(1200, {}), (3600, dict(enabled=0, flame=0, chActive=0, room=20.)), (1200, dict(enabled=1, flame=1, chActive=1))])):
        q = Seq(o, name, 'constant inputs in segments', cfg=c, restore=dict(demandHours=60.)); q.run(300, 1000, **dict(BASE, flow=40., minMod=15., flame=1, chActive=1))
        for sec, k in seg: q.run(sec, 10000 if sec > 30000 else 5000, **k)
        add(q)
    q = Seq(o, 'reach assist', 'trim at its limit, room does not warm up: the curve is raised', cfg=dict(trimAuth=3.), restore=dict(I=3., demandHours=60.)); q.run(5400, 10000, **dict(BASE, room=19.5, flow=50., flame=1, chActive=1)); q.run(3600, 10000, dhwActive=1); q.run(3600, dhwActive=0); q.run(1200, room=20.4); add(q)
    q = Seq(o, 'heat pump', 'applType 2: ramp also in pulsing, defrost', cfg=dict(applType=2, flowAtDesign=40.), restore=dict(steadyFlow=38.), hpLikely=1); p = Plant(q, 20., 28., 4., power=6., load=.05, minp=.4)
    p.go(5000, n=1500, out=4., sp=21.); p.flow -= 7; p.go(5000, n=600); add(q)
    q = Seq(o, 'clock wrap', 'the millisecond counter overflows after 10 min', now=2 ** 32 - 600000, restore=dict(I=1.)); p = Plant(q, 20., 35., 5.); p.go(5000, n=240, out=5., sp=20.5); p.go(5000, 1, n=12); p.go(5000, n=240); add(q)
    q = Seq(o, 'irregular steps', 'zero, tiny, long and backward time steps'); q.run(60, 1000, **dict(BASE, flow=35.))
    for ms in (0, 1, 9999, 10000, 10001, 60000, 3600000, 5000, 0, 86400000, 1000, 9000, -500, 1000, 2 ** 31, 1000): q.step(ms, room=F(q.i['room'] + .01))
    add(q); return out
def seq_random(o, n=60, steps=160):
    """Random configurations and inputs that jump often. No physical meaning; covers odd combinations."""
    out = []; rnd = random.Random(44); U = rnd.uniform; Ch = rnd.choice
    for j in range(n):
        c = dict(flowAtDesign=Ch([30., 45., 55., 75.]), emitExp=Ch([.4, 1., 1.25, 1.4]), outFilterH=Ch([0., .5, 2.]), bldTimeConstH=Ch([5., 25.]), trimAuth=Ch([0., 3., 8., 15.]), kpBase=Ch([1., 2.5, 5.]), minBurnSec=Ch([60, 180, 900]), minOffSec=Ch([60, 300]), maxCyclesH=Ch([0, 2, 6, 12]), dmRelease=Ch([0., 30., 120.]),
                 rampLimit=Ch([.3, 1.5, 3.]), condTarget=Ch([0., 35., 52.]), heatLimitD=Ch([0., 3., 8.]), emitterCap=Ch([0., 0., 40., 58.]), boilerFloor=Ch([0., 0., 45.]), quickSetback=Ch([0, 1]), frostProt=Ch([0, 1, 1]), pwmLowLoad=Ch([0, 1, 1]), adaptCurve=Ch([0, 1]), applType=Ch([0, 0, 1, 2, 3]), chMax=Ch([25., 60., 80.]))
        c['emitBase'] = 20. if 0 < c['emitterCap'] <= 55 else 27.
        r = dict(learnedFlow=Ch([NAN, 50.]), I=U(-8, 8), steadyFlow=Ch([NAN, 40., 55.]), opv=Ch([NAN, 38.]), demandHours=Ch([0., 47.99, 200.])) if rnd.random() < .7 else None
        q = Seq(o, f'random {j}', 'random', cfg=c, restore=r, now=Ch([0, 1, 5000, 2 ** 32 - 200000]), inner=10)
        i = dict(room=20., sp=20., out=5., flow=40., ret=33., mod=50.); fl = 1; dh = 0
        for k in range(steps):
            if rnd.random() < .06: i['sp'] = Ch([NAN, 15., 18., 20., 21.5, 23.])
            if rnd.random() < .05: i['out'] = Ch([NAN, U(-15, 22), 0.])
            i['room'] = F(U(19, 22)) if rnd.random() < .04 else NAN if rnd.random() < .01 else 5. if rnd.random() < .01 else F((i['room'] if i['room'] == i['room'] else 20.) + U(-.03, .03))
            i['flow'] = NAN if rnd.random() < .02 else F(U(20, 75)) if rnd.random() < .1 else F((i['flow'] if i['flow'] == i['flow'] else 40.) + U(-1, 1)); i['ret'] = Ch([NAN, F(i['flow'] - 7), F(i['flow'] - 7), 54.]); i['mod'] = Ch([NAN, 20., 50., 96.])
            if rnd.random() < .12: fl ^= 1
            if rnd.random() < .06: dh ^= 1
            q.step(Ch([1000, 1000, 5000, 10000, 10000, 60000, 600000, 1049]), **i, minMod=Ch([NAN, 15., 15.]), hour=Ch([-1, 2, 3, 23, 12]) if rnd.random() < .1 else q.i['hour'], flame=fl, dhwActive=dh, chActive=Ch([1, 1, 1, 0]), sensorBad=int(rnd.random() < .02), enabled=int(rnd.random() > .03), hpLikely=int(rnd.random() < .05), lowLoadOk=int(rnd.random() > .1))
            if rnd.random() < .01: q.config(trimAuth=Ch([2., 10.]), chMax=Ch([50., 80.]))
        out.append(q.end())
    return out
# ---- services around the core (spec 04b)
IDS = [28, 27, 15, 17, 18, 33, 26, 32, 116, 120, 14, 56, 57, 127, 125, 9, 100, 7]; ST = 'PSUQ'
def services(o):
    e = o.e; R = e.R; A = R + 0x4000; C = A + 8; S0 = R + 0x5800; rnd = random.Random(5); U = rnd.uniform; Ch = rnd.choice; out = {}
    e.stub(0x42013188, 0); e.stub(0x4211c9a4, 0); assert list(e.get(0x3c16fb3c, 18)) == IDS
    B = lambda a, v: e.wr(C + a, v & 255, 1); b = lambda a: e.rd(C + a, 1); W = lambda a, v: e.wr(C + a, v, 4); w = lambda a: e.rd(C + a, 4); Fl = lambda a, v: e.wr(C + a, f2b(v), 4)
    def reset(): e.put(A, bytes(0x7b0)); e.put(S0, bytes(0x2000)); e.wr(A, S0, 4); e.call(0x4201fd3c, C)
    caps = lambda: ' '.join(f'{i}:{ST[b(0xde + k)]}' for k, i in enumerate(IDS))
    # input sample
    rows = []; e.stub(0x420376b0, 0)
    for k in range(150):
        reset(); v = dict(flow=F(Ch([.5, .51, 110., 109.9, U(20, 80), 0., -3.])), ret=F(Ch([5., 5.1, 95., 94.9, U(10, 70), 0.])), retStatus=rnd.randrange(4), modulation=Ch([0, 50, 100, 101, 255]), capacity=Ch([0, 24]), minMod=Ch([0, 15, 30]), hour=Ch([255, 3, 12]), id3bit4=rnd.randrange(2), flame=rnd.randrange(2), ch=rnd.randrange(2), dhw=rnd.randrange(2))
        Fl(0x10, v['flow']); Fl(0x24, v['ret']); B(0xde, v['retStatus']); B(0x2a, v['modulation']); B(0x32, v['capacity']); B(0x33, v['minMod']); B(0x45a, v['hour']); B(0x3c, v['id3bit4']); B(0xc, v['flame']); B(0xa, v['ch']); B(0xb, v['dhw']); Fl(0x68, 20.)
        n = len(e.calls()); e.now(5000); e.call(0x42020e28, C, f2b(20.5), f2b(4.), 1); a = [c for c in e.calls() if c[0] == 0x420376b0][-1][1]; raw = e.get(a[2], 0x2c); g = dict(zip([n for n, _, _ in INP], struct.unpack('<' + ''.join(t for _, t, _ in INP), raw)))
        rows.append([fs(f2b(x)) if isinstance(x, float) else x for x in v.values()] + [fs(f2b(g[x])) if isinstance(g[x], float) else g[x] for x in ('flow', 'ret', 'mod', 'minMod', 'hour', 'flame', 'chActive', 'dhwActive', 'lowLoadOk')])
    out['input sample'] = {'fields': list(v) + ['-> flow', 'ret', 'mod', 'minMod', 'hour', 'flame', 'chActive', 'dhwActive', 'lowLoadOk'], 'note': 'left: boiler data as received; retStatus 0 P, 1 S, 2 U, 3 Q', 'rows': rows}
    e = o.e = Fast(FW); e.stub(0x42013188, 0); e.stub(0x4211c9a4, 0)
    # outside source
    rows = []
    for src in (1, 6):
        for st in range(4):
            for v, off in ((5., 0), (0., 0), (-0.5, 10), (-40., 0), (-39.9, 0), (49.9, 0), (50., 0), (4., -10), (NAN, 0), (1., -20)):
                reset(); e.wr(S0 + 0x105, src, 1); e.wr(S0 + 0x1c5, off & 255, 1); B(0xdf, st); Fl(0x20, v); e.call(0x4202bfd4, A); rows.append([src, ST[st], fs(f2b(v)), off, fs(e.rd(A + 0x7a8, 4))])
    out['outside from the boiler'] = {'fields': ['outsideSource', 'status of ID 27', 'ID 27 value', 'offset setting (x 0.05)', 'outside temperature used'], 'rows': rows}
    rows = []
    for src, off, ctor in ((3, 0x6d4, 0x42037d6c), (5, 0x71c, 0x42038864), (4, 0x760, 0x42038d84)):
        for p in (0, 1): e.put(A, b'\xa5' * 0x7b0); e.put(S0, bytes(0x400)); e.wr(A, S0, 4); e.wr(S0 + 0x105, src, 1); e.wr(S0 + 0xa5, p, 1); e.call(ctor, A + off, R + 0x5f00, R + 0x5f00); e.call(0x4202bfd4, A); rows.append([src, p, fs(e.rd(A + 0x7a8, 4))])
    out['K07 outside before the first value'] = {'fields': ['outsideSource', 'use perceived temperature', 'outside temperature used'], 'rows': rows}
    # plausibility
    runs = []
    def plaus(name, secs, ms, f, status=1, first=1000, **k):
        reset(); [B(0xde + i, status) for i in range(18)]; t = first; B(0x81, k.get('maxMod', 100)); B(0x2e, k.get('dhwUb', 0)); B(0x39, k.get('cooling', 0)); rows = []; p = {}; q = {}
        for n in range(int(secs * 1000 / ms)):
            t += ms; e.now(t); v = dict(flame=1, ch=1, dhw=0, flow=50., ret=40., out=5., starts=7, mod=30, calibrating=0); v.update(f(n * ms / 1000)); B(0xc, v['flame']); B(0xa, v['ch']); B(0xb, v['dhw']); Fl(0x10, v['flow']); Fl(0x24, v['ret']); Fl(0x20, v['out']); e.wr(C + 0x34, v['starts'], 2); B(0x2a, v['mod']); B(0x148, v['calibrating']); e.call(0x4201ffd8, C)
            r = dict(cap=caps(), id14Ignored=b(0x128), hpLikely=b(0x10c)); v = {x: fs(f2b(y)) if isinstance(y, float) else y for x, y in v.items()}; row = {'ms': ms}; d = {x: y for x, y in v.items() if p.get(x) != y}; x = {x: y for x, y in r.items() if q.get(x) != y}; p = v; q = r
            if d: row['in'] = d
            if x: row['out'] = x
            z = rows[-1] if rows else {}
            if len(row) == 1 and set(z) <= {'ms', 'n'} and z: z['n'] = z.get('n', 1) + 1
            else: rows.append(row)
        runs.append(dict(name=name, first=first, status=ST[status], **k, steps=rows))
    plaus('K06 outside constant', 7300, 1000, lambda s: dict(out=5. if s < 3700 else 5. + int(s // 600) % 4)); plaus('K06 control: 5.0 and 5.2 in turn', 7300, 1000, lambda s: dict(out=5. + .2 * (int(s // 1200) % 2)))
    plaus('return mirrors the flow, then is right', 11000, 1000, lambda s: dict(ret=50.4 if s < 3600 else 42., out=float(int(s // 600) % 9))); plaus('return 0', 3700, 1000, lambda s: dict(ret=0., out=float(int(s // 600) % 9)))
    plaus('burner starts counter does not count', 3700, 10000, lambda s: dict(flame=int(s % 600 < 300), out=float(int(s // 600) % 9))); plaus('counter counts', 3700, 10000, lambda s: dict(flame=int(s % 600 < 300), starts=7 + int(s // 600), out=float(int(s // 600) % 9)))
    plaus('modulation limit ignored', 30, 1000, lambda s: dict(mod=60 if s % 10 < 6 else 50), maxMod=50); plaus('status P is not judged', 3700, 1000, lambda s: dict(ret=0.), status=0); plaus('heat pump by DHW bound 60', 3, 1000, lambda s: {}, dhwUb=60); plaus('heat pump by cooling bit', 3, 1000, lambda s: {}, cooling=1); plaus('DHW bound 61', 3, 1000, lambda s: {}, dhwUb=61)
    out['plausibility'] = runs
    # saving the map
    rows = []
    for k in range(40):
        reset(); st = [rnd.randrange(4) for _ in IDS]; [B(0xde + i, x) for i, x in enumerate(st)]; B(8, m := Ch([0, 11, 27])); B(0x38, p := Ch([0, 3])); P = R + 0x700; e.call(0x42120c64, C, P, P + 4, P + 8); sv = [e.rd(P + 4 * i, 4) for i in range(3)]
        reset(); B(8, m2 := Ch([0, m, m, 40])); B(0x38, p); e.call(0x4201ff04, C, *sv); rows.append([''.join(ST[x] for x in st), m, p, *sv, m2, ''.join(ST[b(0xde + i)] for i in range(18))])
    out['capability map save and restore'] = {'fields': ['status by index', 'member id', 'ID 3 LB', 'capUnsup', 'capQuar', 'capKey', 'member id at restore', 'status after restore'], 'rows': rows}
    # calibration
    runs = []
    for name, f in (('good', lambda s, x: (1, 10, x + .01 * (48 - x))), ('no flame', lambda s, x: (0, 0, x)), ('modulation limit ignored', lambda s, x: (1, 90, x)), ('never settles', lambda s, x: (1, 10, 45. + (s % 60) / 10)), ('link lost after 100 s', lambda s, x: (1, 10, x)), ('settles at 25', lambda s, x: (1, 10, 25.))):
        reset(); t = 1000; e.now(t); W(0x90, t); B(0x81, 90); B(0x83, 0); W(0x160 + 0x15c, 0x7fc00000); x = 40.; Fl(0x10, x); ok = e.call(0x420210c4, C); rows = [dict(started=ok, maxMod=b(0x81), alwaysId14=b(0x83))]; p = {}
        for s in range(1, 1300):
            t += 1000; e.now(t); fl, mod, x = f(s, x); x = F(x)
            if not (name.startswith('link') and s > 100): W(0x90, t)
            Fl(0x10, x); B(0xc, fl); B(0x2a, mod); e.call(0x42021148, C); v = dict(flame=fl, mod=mod, flow=fs(f2b(x))); d = {a: c for a, c in v.items() if p.get(a) != c}; p = v; row = {'ms': 1000, **({'in': d} if d else {})}
            if len(row) == 1 and len(rows) > 1 and set(rows[-1]) <= {'ms', 'n'}: rows[-1]['n'] = rows[-1].get('n', 1) + 1
            else: rows.append(row)
            if not b(0x148): break
        runs.append(dict(name=name, steps=rows, end=dict(after_s=s, opv=fs(w(0x160 + 0x15c)), id14Ignored=b(0x128), maxMod=b(0x81), alwaysId14=b(0x83))))
    for name, k in (('refused: ID 14 ignored', dict(ign=1)), ('refused: link lost', dict(age=60001)), ('not refused', dict(age=60000))): reset(); e.now(100000); W(0x90, 100000 - k.get('age', 0)); B(0x128, k.get('ign', 0)); runs.append(dict(name=name, started=e.call(0x420210c4, C)))
    out['calibration'] = runs
    rows = []; reset(); B(0x2d, 80); B(0x2e, 70); B(0x80, 60); B(0x81, 90)
    for k in range(60):
        want = rnd.randrange(2); ch = None
        if rnd.random() < .15: ch = [rnd.randrange(101), rnd.randrange(2)]; B(0x81, ch[0]); B(0x83, ch[1])
        e.wr(R + 0x600, f2b(44.), 4); e.call(0x42020d54, C, want, R + 0x600); rows.append([ch, want, fs(e.rd(R + 0x600, 4)), b(0x81), b(0x83), b(0x145)])
    out['maximum modulation 0 while pulsing'] = {'fields': ['settings written before the call [max modulation, always send ID 14]', 'wanted', 'flow (44 before)', 'max modulation', 'always send ID 14', 'pwmId14Hold'], 'note': 'effective CH maximum 60', 'rows': rows}
    rows = []
    for k in range(30):
        reset(); now = Ch([1000, rnd.randrange(1, 2 ** 32), 2 ** 32 - 60000]); mi = Ch([1, 60, 299]); e.now(now); e.call(0x42020c74, C, mi, f2b(60.)); r = []
        for d in (0, mi * 60000 - 1, mi * 60000, mi * 60000 + 2 ** 31 + 1): e.now((now + d) & 0xffffffff); r.append(e.call(0x42020cbc, C))
        rows.append([now, mi, w(0x120)] + r)
    out['DHW boost'] = {'fields': ['now', 'minutes', 'until', 'active at once', 'active 1 ms before the end', 'at the end', '2^31 + 1 ms after the end'], 'rows': rows}
    # integral through the settings, K26
    rows = []
    for alg in (0, 1, 2, 3):
        for x in (0., 5., -15., 15., 15.01, 30., -16.): reset(); B(0x458, alg); e.call(0x42020de0, C, f2b(x)); rows.append([alg, fs(f2b(x)), fs(w(0x210)), fs(w(0xb0)), fs(e.call(0x42120e34, C))])
    out['integral set and reported'] = {'fields': ['heatingAlgorithm', 'value set', 'trim integral', 'PID integral', 'reported integral'], 'rows': rows}
    rows = []; H = C + 0x160; L = R + 0x700; K = ('learnedFlow', 'I', 'preheatMinPerK', 'steadyFlow', 'opv', 'demandHours'); now6 = lambda: [fs(e.rd(H + a, 4)) for a in (0x88, 0xb0, 0x278, 0x154, 0x15c, 0x160)]
    for k in range(12):
        reset(); e.put(R + 0x200, pack(CFG, {n: d for n, _, d in CFG})); e.call(0x420375bc, H, R + 0x200); B(0x128, 1); a = []
        for j in range(2):
            v = [Ch([NAN, 50.]), Ch([0., 5., -20.]), Ch([9.9, 10., 45., 120., 121.]), Ch([NAN, 44.]), Ch([NAN, 30., 41., 90.]), Ch([0., 12.5, -1., 1e6])]; e.put(L, struct.pack('<6I', *map(f2b, v))); e.call(0x42037604, H, L); a += [[fs(f2b(x)) for x in v], now6()]
        e.call(0x42020cd4, C); rows.append(a + [now6(), b(0x128)])
    out['learned values: restore and reset'] = {'fields': ['first restore of ' + ' '.join(K), 'values then', 'second restore on top', 'values then', 'values after "reset"', 'id14Ignored after "reset" (1 before)'], 'note': 'trimAuth 8', 'rows': rows}
    rows = []; ob = R + 0x6000; vt = R + 0x6100; e.stub(0x42021488, 0); [e.wr(vt + 4 * i, 0x421214e8, 4) for i in range(8)]
    for alg in (0, 3):
        for en in (1, 0):
            reset(); e.wr(ob, vt, 4); W(4, ob); e.put(R + 0x200, pack(CFG, {n: d for n, _, d in CFG})); e.call(0x420375bc, C + 0x160, R + 0x200); B(0x64, en); p0 = e.get(C + 0xa4, 0x20); t = 1000; r = []
            for s in range(1, 4 * 3600 + 1):
                t += 1000; e.now(t); W(0x90, t); Fl(0x10, 30.)
                try: e.call(0x420215d0, C, f2b(20.), f2b(21.), alg, f2b(5.))
                except Exception: pass          # stops in the RTOS calls after the control part
                if s in (1, 1800, 7200, 14400): r.append(fs(e.call(0x42120e34, C)))
            rows.append([alg, en] + r + [int(e.get(C + 0xa4, 0x20) != p0)])
    out['K26 integral while heating is off'] = {'fields': ['heatingAlgorithm', 'heating enabled', 'reported integral after 1 s', '30 min', '2 h', '4 h', 'PID state touched'], 'note': 'original control step once per second, setpoint 20, room 21, outside 5', 'rows': rows}
    out['optimum start'] = optstart(e, rnd); return out
def optstart(e, rnd):
    R = e.R; A = R + 0x6000; S = R + 0x8000; O = R + 0xa000; e.stub(0x4200ee68, 0); U = rnd.uniform; Ch = rnd.choice; T0 = 1790000000; runs = []
    for j in range(30):
        for a in (A, S, O): e.put(a, bytes(0x1000))
        mx = Ch([30, 180, 360]); M = F(U(10, 120)); now = T0; nxt = now + rnd.randrange(600, 30000); tgt = Ch([19., 21., 22.5]); sp = Ch([16., 18., 21.]); room = F(U(15, 21)); ot = F(Ch([NAN, U(-10, 18)])); en = int(j != 0)
        e.wr(O + 0x44, A, 4); e.wr(O + 8, S, 4); e.wr(S + 0xccd, en, 1); e.wr(S + 0xce8, mx, 4); e.wr(A + 0x3e0, f2b(M), 4); e.wr(O + 0x20, nxt, 4); e.wr(O + 0x28, f2b(tgt), 4); e.wr(S + 0x314, f2b(sp), 4); rise = U(0, .02); pend = 0
        d = dict(optStart=en, maxPreheatMin=mx, preheatMinPerK=fs(f2b(M)), nextPoint=nxt - T0, target=fs(f2b(tgt)), setpoint=fs(f2b(sp)), outside=fs(f2b(ot)), steps=[]); p = q = None
        for k in range(1600):
            now += 20; room = F(room + rise) if pend else room
            if pend and rnd.random() < .002: sp = F(sp - 1); e.wr(S + 0x314, f2b(sp), 4)
            e.wr(A + 0x7a4, f2b(room), 4); e.wr(A + 0x7a8, f2b(ot), 4); e.call(0x42026214, O, 0, now, 0); st = int(any(c[0] == 0x4200ee68 for c in e.calls())); pend = e.rd(O + 0x4c, 1)
            if st: sp = tgt; e.wr(S + 0x314, f2b(sp), 4)
            i = [fs(f2b(room)), fs(f2b(sp)) if not st else None]; r = [st, pend, fs(e.rd(A + 0x3e0, 4))]
            if i != p or r != q: d['steps'].append([now - T0] + i + r)
            p, q = i, r
            if now > nxt + 60: break
        runs.append(d)
    return {'fields': ['s', 'room', 'setpoint before the call (null: just raised by the function)', 'raises the setpoint to the target', 'pending', 'preheatMinPerK'], 'note': 'called every 20 s; only calls where something changed are listed', 'runs': runs}
def write(d, name, about, body):
    p = os.path.join(d, name); head = dict(about=about, firmware='3.0.0', made_by='tools/re/gen_vectors_04.py, original machine code in the emulator', floats='"hex bits=value", the bits count')
    with open(p, 'w') as f:
        f.write('{\n' + ',\n'.join(json.dumps(k) + ': ' + json.dumps(v) for k, v in head.items()) + ',\n"data": ' + ('[\n' + ',\n'.join(json.dumps(x, separators=(',', ':')) for x in body) + '\n]' if isinstance(body, list) else '{\n' + ',\n'.join(json.dumps(k) + ': ' + json.dumps(v, separators=(',', ':')) for k, v in body.items()) + '\n}') + '\n}\n')
    print(p, os.path.getsize(p) // 1000, 'kB')
if __name__ == '__main__':
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '../../specs/vectors'); o = Orig(); T = 'Whole algorithm, step by step. Format: spec 04, "Test vectors".'
    write(d, '04-stages.json', 'Single stages of the Hybrid algorithm', stages(o)); write(d, '04-sequences-normal.json', T, seq_normal(o)); write(d, '04-sequences-faults.json', T + ' Reported faults with control runs.', seq_faults(o)); write(d, '04-sequences-random.json', T, seq_random(o))
    write(d, '04-services.json', 'Functions around the algorithm (spec 04b)', services(Orig()))
