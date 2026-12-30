#!/usr/bin/env python3
"""Writes specs/vectors/01-*.json (heating control) by running the original 3.0.0 machine code. Usage: python3 gen_vectors_01.py [OUTDIR]
Every float is stored as [hex bits, readable value]; the hex bits count. Random parts use fixed seeds, so the output is reproducible."""
import json, math, os, random, sys, time
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from ctlenv import *
OUT=sys.argv[1] if len(sys.argv)>1 else os.path.join(H,'../../specs/vectors')
INF=float('inf'); SUB=b2f(1)
def F(x):
    b=x if isinstance(x,int) else f2b(x); v=b2f(b)
    return ['%08x'%b,'nan' if v!=v else 'inf' if v==INF else '-inf' if v==-INF else float('%.7g'%v)]
def r32(v): return b2f(f2b(v))
def save(name,about,**kw):
    def fmt(o,ind=0):
        # one row per line keeps the files readable and diffs small
        p=' '*ind
        if isinstance(o,dict): return '{\n'+',\n'.join(f'{p} {json.dumps(k)}: {fmt(v,ind+1)}' for k,v in o.items())+f'\n{p}}}'
        if isinstance(o,list) and o and isinstance(o[0],(list,dict)) and not (len(o[0])==2 and isinstance(o[0],list) and isinstance(o[0][0],str) and len(o[0][0])==8 and len(o)<4):
            return '[\n'+',\n'.join(p+' '+(json.dumps(x) if not (isinstance(x,dict) and any(isinstance(v,list) and v and isinstance(v[0],(list,dict)) and len(v)>3 for v in x.values())) else fmt(x,ind+1)) for x in o)+f'\n{p}]'
        return json.dumps(o)
    d=dict(source='3.0.0-stock.bin, machine code run in tools/re/xtsim.py by tools/re/gen_vectors_01.py',spec='specs/01-heating-control.md',about=about,floats='[hex bits of the IEEE single, readable value]'); d.update(kw)
    p=os.path.join(OUT,f'01-{name}.json'); open(p,'w').write(fmt(d)+'\n'); print(p,os.path.getsize(p))
EDGE=[NAN,INF,-INF,0.0,-0.0,1e30,-1e30,3.4028235e38,1e-40]

# ---------------------------------------------------------------- PID
def pid():
    c=Ctl(); s=c.s; P=OT+0xa4; seqs=[]
    def new(name,kp,ki,lo,hi,i0):
        s.wf(P,kp); s.wf(P+4,ki); s.wf(P+0xc,i0); s.wr(P+8,lo,1); s.wr(P+9,hi,1)
        q=dict(name=name,kp=F(kp),ki=F(ki),lo=lo,hi=hi,integral=F(i0),steps=[]); seqs.append(q); return q
    def st(q,T,R): o=s.call(0x42022524,P,f2b(T),f2b(R)); q['steps'].append(['step',F(T),F(R),F(o),F(s.rd(P+0xc))])
    def bd(q,lo,hi): s.call(0x4202250c,P,lo,hi); q['steps'].append(['bounds',lo,hi,None,F(s.rd(P+0xc))])
    def si(q,v): s.call(0x42120ea0,P,f2b(v)); q['steps'].append(['integral',F(v),None,None,F(s.rd(P+0xc))])
    q=new('defaults, constant error',30.0,b2f(0x3c23d70a),10,80,30.0)
    for i in range(60): st(q,21.0,20.5)
    q=new('defaults, falling and rising room',30.0,b2f(0x3c23d70a),10,80,30.0)
    for i in range(400): st(q,21.0,21.0+1.7*math.sin(i/23))
    q=new('single steps with edge values',30.0,b2f(0x3c23d70a),10,80,30.0)
    for T in (21.0,NAN,INF,-INF,0.0,1e30,-1e30):
        for R in (20.0,NAN,INF,-INF,1e30,-1e30):
            si(q,30.0); st(q,T,R)
    q=new('NaN integral',30.0,b2f(0x3c23d70a),10,80,30.0)
    si(q,NAN); st(q,21.0,20.0); st(q,21.0,20.0); bd(q,10,70); st(q,20.0,21.0); si(q,25.0); st(q,21.0,20.0)
    for v in EDGE+[9.99,10.0,80.0,80.01]: si(q,v); st(q,21.0,20.9)
    q=new('zero gains',0.0,0.0,10,80,30.0)
    for i in range(6): st(q,21.0,18.0+i)
    q=new('zero Kp',0.0,0.5,10,80,30.0)
    for i in range(30): st(q,21.0,18.0+i*0.3)
    q=new('zero Ki',30.0,0.0,10,80,30.0)
    for i in range(30): st(q,21.0,18.0+i*0.2)
    q=new('negative gains',-10.0,-0.25,10,80,30.0)
    for i in range(30): st(q,21.0,18.0+i*0.2)
    q=new('infinite Kp',INF,0.01,10,80,30.0)
    for R in (20.0,21.0,22.0): st(q,21.0,R)
    q=new('bounds changing',30.0,0.05,10,80,75.0)
    for lo,hi in ((10,60),(10,80),(10,11),(10,100),(10,10),(10,5),(10,0),(10,255),(35,80),(80,35)):
        bd(q,lo,hi)
        for R in (20.0,20.9,21.0,21.4,23.0): st(q,21.0,R)
    rnd=random.Random(101)
    for n in range(12):
        kp=r32(rnd.choice([30,rnd.uniform(0,100),rnd.uniform(0,5)])); ki=r32(rnd.choice([0.01,rnd.uniform(0,0.1),rnd.uniform(0,2)])); hi=rnd.choice([80,80,60,100,45,rnd.randint(11,100)])
        q=new(f'random {n}',kp,ki,10,hi,r32(rnd.uniform(10,hi))); T=21.0; R=20.0
        for i in range(300):
            if rnd.random()<.02: T=r32(round(rnd.uniform(5,30)*2)/2)
            if rnd.random()<.01: bd(q,10,rnd.randint(11,100))
            if rnd.random()<.01: si(q,r32(rnd.uniform(0,100)))
            R+=rnd.gauss(0,.05)+(T-R)*.01; st(q,T,r32(R))
    save('pid','Section 4.5. Steps in order on one PID object. ["step", target, room, output, integral after]; ["bounds", lo, hi, null, integral after]; ["integral", value, null, null, integral after].',sequences=seqs)

# ---------------------------------------------------------------- on/off, constant flow, curve
def onoff():
    c=Ctl(); s=c.s; O=OT+0xb8; seqs=[]
    def new(name,off,sl,bot,top,st=0):
        s.wr(O+0x10,st,1); s.call(0x42120f64,O,f2b(off),f2b(sl),f2b(bot),f2b(top))
        q=dict(name=name,offset=F(off),slope=F(sl),bottom=F(bot),top=F(top),heating=st,steps=[]); seqs.append(q); return q
    def st(q,T,R,X): o=s.call(0x42120f0c,O,f2b(T),f2b(R),f2b(X)); q['steps'].append([F(T),F(R),F(X),F(o),s.rd(O+0x10,1)])
    A,B=b2f(0xbf99999a),b2f(0xbe19999a); C=b2f(0x3e19999a)
    q=new('defaults, room up and down',54.0,A,B,C)
    for i in range(200): st(q,21.0,21.0+.4*math.sin(i/11),5.0)
    q=new('exact thresholds',54.0,A,-0.5,0.5)
    for R in (20.5,20.499998,20.5,21.5,21.500002,21.5,20.5,20.49999): st(q,21.0,R,0.0)
    q=new('NaN and infinities',54.0,A,B,C)
    for T in (21.0,NAN,INF,-INF):
        for R in (20.0,22.0,NAN,INF,-INF):
            for X in (5.0,NAN): st(q,T,R,X)
    for X in (INF,-INF,-20.0,60.0,0.0,-0.0): st(q,21.0,20.0,X)
    q=new('swapped hysteresis',54.0,A,C,B)
    for i in range(80): st(q,21.0,21.0+.4*math.sin(i/7),-3.0)
    q=new('starts while heating',45.0,-1.0,B,C,1)
    for R in (21.1,21.2,21.1,20.9,20.8): st(q,21.0,R,2.0)
    rnd=random.Random(102)
    for n in range(8):
        q=new(f'random {n}',r32(rnd.uniform(20,90)),r32(rnd.uniform(-3,0.5)),r32(-rnd.uniform(0,1)),r32(rnd.uniform(0,1))); T=21.0; R=20.0; X=5.0; d=1
        for i in range(150):
            if rnd.random()<.03: T=r32(rnd.uniform(15,25))
            if rnd.random()<.02: X=NAN if X==X else r32(rnd.uniform(-20,20))
            R+=rnd.gauss(0.03 if s.rd(O+0x10,1) else -0.03,.05); X+=rnd.gauss(0,.1); st(q,T,r32(R),r32(X))
    save('onoff','Section 4.6. Steps [target, room, outside, output, heating state after]. Constant flow is the same with outside = 0.',sequences=seqs)

# ---------------------------------------------------------------- room filter
def filt():
    c=Ctl(); s=c.s; seqs=[]; rnd=random.Random(103)
    def new(name,k): s.wr(OT+0x70,0,1); s.wf(OT+0x6c,0.0); s.wf(OT+0x74,k); q=dict(name=name,coefficient=F(k),samples=[]); seqs.append(q); return q
    def st(q,R): s.call(0x42120cd0,OT,f2b(R)); q['samples'].append([F(R),F(s.rd(OT+0x6c))])
    d=b2f(0x3c087a8d)
    q=new('default coefficient, step from 20 to 21',d); st(q,20.0); [st(q,21.0) for _ in range(300)]
    q=new('coefficient 1',1.0); [st(q,r32(rnd.uniform(15,25))) for _ in range(20)]
    for k in (d,0.1,0.5,1e-6):
        q=new(f'random, {k:.4g}',r32(k)); R=20.0
        for _ in range(150): R+=rnd.gauss(0,.1); st(q,r32(R))
    q=new('first sample 0, as after a start with the built-in sensor',d); st(q,0.0); [st(q,20.0) for _ in range(300)]
    save('filter','Section 4.3. Samples [room, filtered room after]; the first sample of a sequence is the first after start-up.',sequences=seqs)

# ---------------------------------------------------------------- limits
def limits():
    c=Ctl(); s=c.s; rows=[]; setc=[]
    for v in (NAN,INF,-INF,-1.0,0.0,5.0,9.99,10.0,10.9,11.0,35.0,55.5,80.0,80.99,99.0,100.0,127.0,128.0,200.0,255.0,256.0,300.0):
        s.call(0x42120d2c,OT,f2b(v)); a=c.b(0x80); s.call(0x42120e14,OT,f2b(v)); setc.append([F(v),a-256 if a>127 else a,F(c.w(0x60))])
    rnd=random.Random(104)
    def row(mx,mn,hb57,hb49,v):
        s.call(0x42120d2c,OT,f2b(mx)); s.call(0x42120e14,OT,f2b(mn)); s.wr(OT+0x2d,hb57,1); s.wr(OT+0x2e,hb49,1)
        cap=sx(s.call(0x42120cf8,OT)&255,8) if True else 0; s.call(0x42020654,OT,f2b(v)); rows.append([F(mx),F(mn),hb57,hb49,F(v),cap,F(c.w(0x78))])
    for mx,mn,a,b in ((0,0,80,80),(60,0,80,80),(60,35,80,80),(35,60,80,80),(0,90,80,80),(10,0,80,80),(11,0,80,80),(80,0,80,80),(79,0,80,80),(90,0,100,100),(0,0,100,95),(70,0,60,80),(70,0,80,60),(0,0,11,80),(0,20,11,80)):
        for v in (NAN,INF,-INF,0.0,9.99,10.0,10.01,34.9,35.0,55.55,60.0,80.0,80.01,120.0): row(float(mx),float(mn),a,b,v)
    for _ in range(300): row(r32(rnd.choice([0,rnd.uniform(0,100)])),r32(rnd.choice([0,rnd.uniform(0,100)])),rnd.choice([80,rnd.randint(11,100)]),rnd.choice([80,rnd.randint(11,100)]),r32(rnd.uniform(-20,130)))
    seqs=[]   # answers 49 and 57 change the limits and the PID bounds
    c=Ctl(); s=c.s; c.set(chMax=0.0); c.apply(); steps=[]
    def note(op): steps.append([op,c.b(0x2d),c.b(0x2e),c.b(0x2f),c.b(0xac),c.b(0xad),F(c.w(0xb0)),sx(s.call(0x42120cf8,OT)&255,8)])
    note(['start']); s.wf(OT+0xb0,78.0); note(['integral',F(78.0)])
    for op in (['chMax',F(60.0)],['answer',4,49,0x501e],['chMax',F(0.0)],['answer',4,49,0x4b1e],['answer',5,49,0x461e],['answer',4,49,0x0a1e],['answer',4,49,0x0b0a],['answer',4,49,0x651e],['answer',4,49,0x641e],['answer',4,57,0x5a00],
               ['answer',5,57,0x3c00],['answer',4,57,0x0a00],['answer',4,57,0x0b00],['answer',4,57,0x6400],['answer',4,57,0x6500],['answer',4,57,0x32ff],['answer',6,49,0x1e1e],['answer',7,57,0x1e00],['chMax',F(45.0)],['answer',4,57,0x5000]):
        if op[0]=='chMax': c.set(chMax=b2f(int(op[1][0],16))); c.apply()
        else: c.answer(*op[1:])
        note(op)
    save('limits','Section 4.8. settings: [value set, chMax as used, chMin as used]. flow: [chMax set, chMin set, boiler limit from ID 57, boiler limit from ID 49, wanted flow, cap, resulting flow]. boiler_limits: [operation, ID 57 limit, ID 49 upper, ID 49 lower, PID lo, PID hi, integral, cap] after each operation, in order; an answer is [type 4 READ_ACK, 5 WRITE_ACK, 6 DATA_INVALID, 7 UNKNOWN_DATAID, id, data word].',settings=setc,flow=rows,boiler_limits=steps)

# ---------------------------------------------------------------- mode table
def modes():
    rows=[]
    for m in ('off','heat','manual','cool'):
        for dhw in ('off','water'):
            for err in (0,1):
                for fail in (0,1):
                    for algo in (0,1,2,4):
                        c=Ctl(); s=c.s; c.set(roomSource=1,heatOnSensorFail=fail,algo=algo,manualSp=47.5,sensorFailSp=38.5,dhwSp=52.0,outSource=2,roomSp=22.0); c.mode(m); c.dhwmode(dhw); c.apply(); s.call(0x4201f5bc,PUSH,f2b(20.0)); s.call(0x4201f5bc,PUSHOUT,f2b(4.0))
                        c.answer(4,3,0x0500)                                             # DHW present, cooling supported
                        s.now+=130000 if err else 1000; c.answer(4,25,0x1900); c.apply(); c.step()
                        s.call(0x420212d8,OT,0); st=c.w(0xa0)>>8&255
                        rows.append([m,dhw,err,fail,algo,c.b(0x64),c.b(0x84),F(c.w(0x88)),c.b(0x66),c.b(0x65),F(c.w(0x7c)),F(c.w(0x78)),s.call(0x42021274,OT),st])
    save('modes','Section 4.1. Settings of every row: room setpoint 22, manual setpoint 47.5, sensor failure setpoint 38.5, DHW setpoint 52, room 20 (pushed), outside 4 (pushed); boiler has DHW and cooling. One settings pass and one control step.',
        columns=['mode','dhw mode','sensor error','heatOnSensorFail','algorithm','CH enabled','manual','manual setpoint','cooling allowed','DHW enabled','DHW setpoint','flow setpoint','CH bit','ID 0 master status byte'],rows=rows)

# ---------------------------------------------------------------- whole loop
OUTC=['room used','room valid','room ready','room error','outside','target','filtered room','integral','on/off state','flow setpoint','CH bit','ID 0 master status byte','DHW setpoint','wait ms']
def state(c,w):
    s=c.s; s.call(0x420212d8,OT,0)
    return [F(s.rd(APP+0x7a4)),c.ab(0x7ac),c.ab(0x7ad),c.ab(0x7ae),F(s.rd(APP+0x7a8)),F(c.w(0x68)),F(c.w(0x6c)),F(c.w(0xb0)),c.b(0xc8),F(c.w(0x78)),s.call(0x42021274,OT),c.w(0xa0)>>8&255,F(c.w(0x7c)),w]
FL=set(F32)
def do(c,ev):
    """events of one pass, in this order"""
    if 'set' in ev: c.set(**{k:(b2f(int(v[0],16)) if k in FL else v) for k,v in ev['set'].items()})
    if 'mode' in ev: c.mode(ev['mode'])
    if 'dhw' in ev: c.dhwmode(ev['dhw'])
    for a in ev.get('answers',[]): c.answer(*a)
    if 'room' in ev: c.s.call(0x4201f5bc,PUSH,int(ev['room'][0],16))
    if 'outside' in ev: c.s.call(0x4201f5bc,PUSHOUT,int(ev['outside'][0],16))
    if 'external' in ev: c.s.call(0x4202a5b4,EXT,int(ev['external'][0],16),0)
    if 'integral' in ev: c.s.call(0x42020de0,OT,int(ev['integral'][0],16))
    if 'aht' in ev: c.aht=tuple(ev['aht']) if isinstance(ev['aht'],list) else ev['aht']
def run(c,name,evs):
    rows=[]
    for ev in evs: c.s.now+=ev.get('dt',1000); do(c,ev); c.apply(); rows.append([ev,state(c,c.step())])
    return dict(name=name,passes=rows)
ALIVE=[4,25,0x2d00]
def rndseq(seed,n):
    rnd=random.Random(seed); R=20.0; X=5.0; lost=0; quiet=0; evs=[]
    evs.append(dict(set=dict(roomSource=1,outSource=rnd.choice([1,2,6])),mode='heat',dhw='water',answers=[ALIVE,[4,3,rnd.choice([0x0100,0x0500])]]))
    ovr=0
    for i in range(n):
        e={}; dt=rnd.choice([1000]*8+[1001,500,50,250,1999,2500]); e['dt']=dt; st={}
        if rnd.random()<.03: st['roomSp']=F(r32(round(rnd.uniform(15,25)*10)/10))
        if rnd.random()<.01: st['algo']=rnd.choice([0,0,1,2,4])
        if rnd.random()<.008: st['pidKp']=F(r32(rnd.uniform(0,60))); st['pidKi']=F(r32(rnd.uniform(0,.05)))
        if rnd.random()<.008: st['chMax']=F(rnd.choice([0.0,r32(rnd.uniform(20,90))]))
        if rnd.random()<.008: st['chMin']=F(rnd.choice([0.0,0.0,r32(rnd.uniform(10,60))]))
        if rnd.random()<.004: st['roomTempFilter']=F(r32(rnd.choice([1.0,b2f(0x3c087a8d),rnd.uniform(.001,.3)])))
        if rnd.random()<.006: st['hysteresisTop']=F(r32(rnd.uniform(0,.5))); st['hysteresisBot']=F(r32(-rnd.uniform(0,.5)))
        if rnd.random()<.006: st['curveOffset']=F(r32(rnd.uniform(30,70))); st['curveSlope']=F(r32(-rnd.uniform(0,2.5)))
        if rnd.random()<.006: st['heatOnSensorFail']=rnd.randint(0,1); st['sensorFailSp']=F(r32(rnd.uniform(20,60)))
        if rnd.random()<.006: st['manualSp']=F(r32(rnd.uniform(5,85)))
        if rnd.random()<.006: st['dhwSp']=F(r32(rnd.uniform(35,65)))
        if rnd.random()<.003: st['extOffset']=rnd.randint(-126,126)&255
        if st: e['set']=st
        if rnd.random()<.012: e['mode']=rnd.choice(['heat','heat','off','manual','cool'])
        if rnd.random()<.006: e['dhw']=rnd.choice(['water','off'])
        a=[]
        if quiet: quiet-=1
        elif rnd.random()<.003: quiet=80
        else:
            if rnd.random()<.7: a.append([4,25,rnd.randint(20<<8,70<<8)])
            if rnd.random()<.03: a.append([4,49,rnd.choice([80,75,60,100,5,rnd.randint(11,100)])<<8|30])
            if rnd.random()<.02: a.append([4,57,rnd.choice([80,75,60,100,0,rnd.randint(11,100)])<<8])
            if rnd.random()<.1: X+=rnd.gauss(0,.5); a.append([4,27,round(X*256)&0xffff])
            if rnd.random()<.01: a.append([4,27,0])
            if rnd.random()<.01: ovr=rnd.choice([0,0,rnd.randint(5<<8,31<<8)]); a.append([4,100,rnd.choice([0,1,2,3])])
            if rnd.random()<.3: a.append([4,9,ovr])
        if a: e['answers']=a
        if lost: lost-=1
        elif rnd.random()<.004: lost=140
        elif rnd.random()<.3: R+=rnd.gauss(0,.12)+(20.5-R)*.02; e['room']=F(r32(R))
        elif rnd.random()<.005: e['room']=F(rnd.choice([NAN,INF,45.0,0.5,-3.0]))
        if rnd.random()<.05: e['outside']=F(r32(X))
        if rnd.random()<.002: e['integral']=F(rnd.choice([12.0,14.9,40.0,-3.0,99.0]))
        evs.append(e)
    return evs
def loop():
    seqs=[]
    for k in range(10): seqs.append(run(Ctl(now=5000),f'random {k}',rndseq(200+k,700)))
    save('loop','Section 4, all parts together. Each pass: advance the clock by dt (default 1000 ms), apply the events in the order set, mode, dhw, answers, room, outside, integral; then one settings pass; then one control step. The clock starts at 5000. set = settings in the units of section 6 (extOffset as unsigned byte); room/outside = value pushed over MQTT/REST; answers = OpenTherm answers [type, id, data word]; integral = value restored by the persistence part. No request is sent (link not ready), so "wait" is the time to the next pass.',
        columns=OUTC,sequences=seqs)

# ---------------------------------------------------------------- sensors
def sensors():
    rnd=random.Random(105); c=Ctl(now=5000); s=c.s; c.set(roomSource=1); c.apply()
    push=[]
    def p(dt,v=None):
        s.now+=dt; r=None
        if v is not None: r=s.call(0x4201f5bc,PUSH,f2b(v))&1
        c.apply(); push.append([s.now,None if v is None else F(v),r]+[F(s.rd(APP+0x7a4)),c.ab(0x7ac),c.ab(0x7ad),c.ab(0x7ae)])
    p(0); p(60000); p(59999); p(1); p(1); p(4000)
    for v in (20.0,20.5,31.0,31.0,46.4,46.6,20.0,20.0,NAN,20.5,INF,INF,20.0,20.0,0.5,0.5,20.0,-5.0,-5.0,40.0,-60.0,10.0,15.0,15.1,15.1): p(1000,v)
    p(119999); p(1); p(1); p(1000); p(1000,15.0); p(120000); p(1)
    v=15.0
    for _ in range(150): v=r32(rnd.choice([v+rnd.gauss(0,1),v*rnd.uniform(.3,1.8)])); p(rnd.choice([1000,10000,60000,130000]),v)
    # external sensor: message handler, then the poll
    c=Ctl(now=5000); s=c.s; c.set(roomSource=3,intOffset=0); c.apply(); ext=[]
    def e(v,hum=0):
        if v is not None: s.call(0x4202a5b4,EXT,f2b(v),hum)
        s.call(0x4202c100,APP); ext.append([None if v is None else F(v)]+[c.ab(0x7ac),c.ab(0x7ad),c.ab(0x7ae),F(s.rd(APP+0x7a4))])
    e(None)
    for v in (NAN,20.0,-55.0,-55.01,21.0,125.0,125.01,85.0,INF,-INF,0.0,19.5): e(v)
    off=[]
    for o in (0,1,-1,20,-20,126,-126,127,-128):
        for src in (3,0): 
            for x in (6,0):
                c=Ctl(now=5000); s=c.s; c.set(roomSource=src,intOffset=o&255,extOffset=(-2*o)&255 if abs(o)<60 else 10,outSource=x); c.aht=[0x5999a,0x80000]; c.apply(); s.now+=5050; s.call(0x4202a5b4,EXT,f2b(20.3),0); c.apply()
                off.append([src,x,o,sx(s.rd(PREFS+U8['extOffset'],1),8),F(s.rd(APP+0x7a4)),F(s.rd(EXT+0x18)),F(s.rd(AHT+0x18))])
    # built-in sensor
    conv=[]; D=0x3fca82dc
    for raw in [0,1,2,0xfffff,0x80000,0x40000]+[rnd.randint(0x50000,0x68000) for _ in range(40)]:
        s.wr(D+0x10,raw); s.wr(D+0x14,0,1); conv.append([raw,F(s.call(0x42043d6c,D))])
    c=Ctl(now=1000); s=c.s; c.set(roomSource=0); aht=[]
    plan={1000:None,8000:[0x5999a,0x80000],40000:'fail',90000:[0x5a000,0x80000],120000:[0x0,0x80000],150000:[0x5b000,0x80000],180000:[0x5c000,0xfffff]}
    for t in range(1000,240001,50):
        s.now=t
        if t in plan: c.aht=plan[t]
        s.call(0x4203a07c,AHT); s.call(0x4202c100,APP); r=[F(s.rd(APP+0x7a4)),c.ab(0x7ac),c.ab(0x7ad),c.ab(0x7ae)]
        if not aht or aht[-1][2:]!=r or t in plan: aht.append([t,plan.get(t,'same'),*r])
        if t==1000: c.apply()
    # outside temperature selection
    outs=[]
    for src in range(8):
        for feels in (0,1):
            for t27 in (None,5.0,0.0,-39.996,-40.0,49.996,50.0):
                for o in (0,-10):
                    c=Ctl(now=5000); s=c.s; c.set(outSource=src,feelsLike=feels,extOffset=o&255); c.apply()
                    if t27 is not None: c.answer(4,27,round(t27*256)&0xffff)
                    s.call(0x4202a5b4,EXT,f2b(3.25),0); s.call(0x4201f5bc,PUSHOUT,f2b(7.5))
                    for a,v in ((0x700,11.0),(0x718,11.5),(0x748,12.0),(0x75c,12.5),(0x78c,13.0),(0x7a0,13.5)): s.wf(APP+a,v)
                    s.call(0x4202bfd4,APP); outs.append([src,feels,o,None if t27 is None else F(t27),F(s.rd(APP+0x7a8))])
    save('sensors','Section 4.2 and 4.4.',
        pushed=dict(columns=['clock ms','value pushed','accepted','room used','room valid','room ready','room error'],note='source MQTT/REST, enabled at clock 5000',rows=push),
        external=dict(columns=['value received','room valid','room ready','room error','room used'],rows=ext),
        offsets=dict(columns=['room source','outside source','intOffset','extOffset','room used','offset external sensor','offset built-in sensor'],note='external sensor reports 20.3, built-in sensor raw 0x5999a',rows=off),
        builtin_conversion=dict(columns=['raw 20 bit','temperature'],rows=conv),
        builtin=dict(columns=['clock ms','sensor behaviour from now on: null absent, "fail" no answer, [raw temperature, raw humidity]','room used','room valid','room ready','room error'],note='polled every 50 ms; only rows with a change are listed',rows=aht),
        outside=dict(columns=['source','feels like','extOffset','ID 27 answer','outside used'],note='external sensor 3.25 before offset, pushed 7.5, source 3 = 11 (feels like 11.5), source 5 = 12 (12.5), source 4 = 13 (13.5)',rows=outs))

# ---------------------------------------------------------------- cooling
def cooling():
    seqs=[]
    def seq(name,evs):
        c=Ctl(now=5000); s=c.s; c.set(roomSource=1,roomTempFilter=1.0,roomSp=22.0); c.mode('cool'); c.apply(); c.answer(4,3,0x0500); rows=[]
        for ev in evs:
            s.now+=ev.get('dt',1000); do(c,ev); c.apply(); c.step(); s.call(0x420212d8,OT,0); st=c.w(0xa0)>>8&255; s.call(0x420212d8,OT,7)
            rows.append([ev,F(c.w(0x6c)),c.b(0x10d),c.b(0x10e),st,'%08x'%c.w(0xa0)])
        seqs.append(dict(name=name,passes=rows))
    A=dict(answers=[ALIVE])
    seq('threshold and level',[dict(A,room=F(r32(22+d))) for d in (0,.29,.3,.31,.4,.5,1,1.5,2,2.5,.2,0,-.1)])
    t=[dict(A,dt=1000,room=F(23.0))]+[dict(A,dt=30000,room=F(21.0)) for _ in range(6)]+[dict(A,dt=1,room=F(21.0)),dict(A,dt=30000,room=F(23.0))]+[dict(A,dt=30000,room=F(23.0)) for _ in range(9)]+[dict(A,dt=500,room=F(23.0)),dict(A,dt=1000,room=F(23.0))]
    seq('minimum times',t)
    seq('exact minimum times',[dict(A,room=F(23.0)),dict(A,dt=179999,room=F(21.8)),dict(A,dt=1,room=F(21.8)),dict(A,dt=999,room=F(21.8)),dict(A,dt=299000,room=F(23.0)),dict(A,dt=999,room=F(23.0)),dict(A,dt=1,room=F(23.0)),dict(A,dt=1000,room=F(23.0))])
    for on,d in ((23.0,179999),(23.0,180000)): seq(f'call ends {d} ms after its start',[dict(A,room=F(on)),dict(A,dt=d,room=F(21.0))])
    for d in (299999,300000): seq(f'new call {d} ms after the end of the last',[dict(A,room=F(23.0)),dict(A,dt=180000,room=F(21.0)),dict(A,dt=d,room=F(23.0))])
    a,b=b2f(f2b(.3)),b2f(f2b(.2))
    seq('difference exactly 0.3f and one step below',[dict(A,set=dict(roomSp=F(a))),dict(A,room=F(b2f(f2b(2*a)-1))),dict(A,room=F(2*a))])
    seq('difference exactly -0.2f and one step above',[dict(A,room=F(23.0)),dict(A,set=dict(roomSp=F(2*b)),dt=200000,room=F(23.0)),dict(A,room=F(b2f(f2b(b)+1))),dict(A,room=F(b2f(f2b(b)+1))),dict(A,room=F(b))])
    seq('blocked',[dict(A,room=F(23.0)),dict(A,mode='off'),dict(A,mode='cool'),dict(A,dt=300000,room=F(23.0)),dict(A,answers=[[4,3,0x0100]]),dict(A,answers=[[4,3,0x0500]]),dict(A,dt=300000,room=F(23.0)),dict(dt=60000,room=F(23.0)),dict(dt=1000,room=F(23.0)),dict(A)])
    rnd=random.Random(106)
    for n in range(4):
        R=22.0; evs=[]; on=0
        for i in range(250): R+=rnd.gauss(0,.12)+(22-R)*.03; evs.append(dict(A,dt=rnd.choice([1000,5000,20000]),room=F(r32(R)))) if rnd.random()>.02 else evs.append(dict(A,set=dict(roomSp=F(r32(rnd.uniform(21,23))))))
        seq(f'random {n}',evs)
    save('cooling','Section 4.10. Room setpoint 22, filter coefficient 1, mode cool, boiler with cooling. Pass as in 01-loop.json; the clock starts at 5000 and one settings pass was done there. Rows [events, filtered room, cooling call, level %, ID 0 master status byte, ID 7 request].',sequences=seqs)

# ---------------------------------------------------------------- messages
def messages():
    c=Ctl(now=5000); s=c.s; rnd=random.Random(107); enc=[]
    def en(i): s.call(0x420212d8,OT,i); return '%08x'%c.w(0xa0)
    for v in [10.0,10.001953,10.00195,20.5,21.499,45.123,80.0,99.99,0.0,-1.5,127.999,NAN]+[r32(rnd.uniform(5,90)) for _ in range(40)]:
        s.wf(OT+0x78,v); s.wf(OT+0x68,v); s.wf(OT+0x6c,v); enc.append([F(v),en(1),en(16),en(24)])
    dhw=[]
    for w in (0,1):
        s.wr(OT+0x118,w,1)
        for v in (60.0,59.99,45.5,0.0,10.0,100.0,255.0,256.0,-1.0,NAN,INF): s.wf(OT+0x7c,v); dhw.append([w,F(v),en(56)])
    c57=[]; c=Ctl(now=5000); s=c.s
    for w in (0,1):
        for mx in (0.0,60.0,80.0,81.0,10.0):
            s.wr(OT+0x119,w,1); s.call(0x42120d2c,OT,f2b(mx)); c57.append([w,F(mx),en(57),en(57)])
    st=[]
    for che in (0,1):
        for flow in (10.0,10.01,45.0):
            for dh in (0,1):
                for pres in (0,1):
                    for alg in (0,1,2):
                        for man in (0,1):
                            s.wr(OT+0x64,che,1); s.wf(OT+0x78,flow); s.wr(OT+0x65,dh,1); s.wr(OT+0x3d,pres,1); s.wr(OT+0x458,alg,1); s.wr(OT+0x84,man,1); s.wr(OT+0x90,s.now); st.append([che,F(flow),dh,pres,alg,man,en(0)])
    # DHW boost against legionella
    bo=[]; W0=1790384400                                                                        # Saturday 2026-09-26 01:00 UTC
    for name,en_,day,sto,wr,ub,sp in (('January',1,6,1,1,65,50.0),('8 and 9 May',1,0,1,1,65,50.0),('normal',1,6,1,1,65,50.0),('setting off',0,6,1,1,65,50.0),('other weekday',1,5,1,1,65,50.0),('no storage tank',1,6,0,1,65,50.0),('setpoint not writable',1,6,1,0,65,50.0),('upper bound 59',1,6,1,1,59,50.0),('upper bound 60, setpoint 65',1,6,1,1,60,65.0)):
        c=Ctl(now=5000); s=c.s; c.set(legionella=en_,legionellaDay=day,dhwSp=sp); rows=[]; start={'January':1799456400,'8 and 9 May':1809738000}.get(name,W0)
        for t_ in range(0,7*86400+4*3600,60):
            c.time=start+t_; s.now=5000+t_*1000
            if t_==0: c.answer(4,3,0x0900 if sto else 0x0100); c.answer(4,6,0x0101 if wr else 0); c.answer(4,48,ub<<8|40)
            c.apply(); e=(s.call(0x420212d8,OT,56),'%08x'%c.w(0xa0))[1]
            if not rows or rows[-1][1]!=e: rows.append([t_//60,e])
        bo.append([name,time.strftime('%a %Y-%m-%d %H:%M',time.gmtime(start)),en_,day,sto,wr,ub,F(sp),rows])
    # remote override: ID 9 / ID 100
    ov=[]; c=Ctl(now=5000); s=c.s; c.set(roomSource=1,roomSp=20.0); c.mode('heat'); c.apply(); s.call(0x4201f5bc,PUSH,f2b(19.0))
    def pas(ev): s.now+=ev.get('dt',1000); do(c,ev); c.apply(); c.step(); ov.append([ev,F(c.w(0x68)),F(c.w(0x12c)),en(16)])
    a9=lambda t:[4,9,round(t*256)&0xffff]
    for ev in ([dict(answers=[a9(22.5)])]*4+[dict(answers=[a9(22.5),a9(23.0),a9(22.5)])]+[dict(set=dict(roomSp=F(18.0)))]+[dict(answers=[[4,100,1]])]+[dict(set=dict(roomSp=F(18.05)))]+[dict(set=dict(roomSp=F(r32(18.2))))]+[dict(answers=[a9(22.5)])]*4+[dict(answers=[a9(21.0)])]*3+[dict(answers=[a9(0)])]*3
               +[dict(answers=[a9(22.5)])]*3+[dict(answers=[a9(30.5)])]*3+[dict(answers=[a9(30.0)]*3)]+[dict(answers=[a9(-1.0)]*3)]+[dict(answers=[[4,100,2]]),dict(answers=[a9(19.0)]*3),dict(set=dict(roomSp=F(25.0))),dict(answers=[a9(0)]*3),dict(answers=[a9(19.0)]*3)]): pas(ev)
    save('messages','Section 4.11. Messages as 32-bit words incl. parity.',setpoints=dict(columns=['value','ID 1 flow setpoint','ID 16 room setpoint','ID 24 room temperature'],rows=enc),dhw=dict(columns=['ID 6 says DHW setpoint is writable','DHW setpoint','ID 56 request'],rows=dhw),
        max_ch=dict(columns=['ID 6 says max CH setpoint is writable','chMax','ID 57 request 1','ID 57 request 2'],note='ID 49 upper limit 80; in order on one controller',rows=c57),
        status=dict(columns=['CH enabled','flow setpoint','DHW enabled','boiler has DHW','algorithm last used','manual','ID 0 request'],rows=st),
        legionella=dict(columns=['case','wall clock at the start (local time)','boost setting on','weekday setting (0 = Sunday)','ID 3 storage tank','ID 6 DHW setpoint writable','ID 48 upper bound','DHW setpoint','[minutes after the start, ID 56 request from then on]'],note='one settings pass a minute for 7 days and 4 hours',rows=bo),
        remote_override=dict(note='Passes as in 01-loop.json, clock starts at 5000, room setpoint 20, room 19',columns=['events','target','remote setpoint','ID 16 request'],rows=ov))

# ---------------------------------------------------------------- integral persistence
def integral():
    rows=[]
    for algo in (0,1,2):
        for v in EDGE+[-15.0,-15.01,15.0,15.01,9.0,10.0,12.5,30.0,80.0,80.5]:
            c=Ctl(now=5000); c.set(roomSource=1,algo=algo); c.apply(); c.s.call(0x4201f5bc,PUSH,f2b(20.0)); c.s.now+=1000; c.apply(); c.step(); c.s.call(0x42020de0,OT,f2b(v)); rows.append([algo,F(v),F(c.w(0xb0)),F(c.w(0x210)),F(c.s.call(0x42120e34,OT))])
    seqs=[]
    def seq(name,rtc,evs,time0=0):
        c=Ctl(now=5000); s=c.s; c.time=time0; c.rtc_set(rtc); c.apply(); R=c.retainer(); rows=[]
        for ev in evs:
            s.now+=ev.get('dt',250); c.time+=ev.get('clock',0)
            if 'pid' in ev: s.wr(OT+0xb0,int(ev['pid'][0],16))
            if 'message' in ev: c.retained(R,ev['message'].replace('NOW',str(c.time)).replace('AGO12H1',str(c.time-43201)).replace('AGO12H',str(c.time-43200)))
            c.pub=None; s.call(0x42022018,R); rows.append([ev,s.now,F(c.w(0xb0)),F(c.rtc_get()),c.pub])
        seqs.append(dict(name=name,rtc_at_start=F(rtc),clock_at_start=time0,passes=rows))
    Q=dict; T=1790000000
    seq('nothing stored, no clock',0.0,[Q()]*3+[Q(dt=9000),Q(dt=750),Q(),Q(),Q(pid=F(30.05)),Q(pid=F(r32(30.11))),Q(pid=F(r32(30.2))),Q(pid=F(r32(30.22)))])
    seq('restored from RTC memory',42.5,[Q(),Q(dt=9499),Q(dt=500),Q(dt=1),Q(),Q(pid=F(50.0)),Q()])
    for v in (9.99,12.0,80.0,80.1,-4.0,NAN): seq(f'RTC memory {v}',v,[Q(),Q(dt=9999),Q(dt=1),Q(dt=1),Q()])
    seq('retained message in time',0.0,[Q(),Q(message='44.1234;NOW'),Q(),Q(dt=10000),Q()],T)
    seq('retained message wins over RTC',33.0,[Q(),Q(message='44.1234;NOW'),Q(dt=11000),Q()],T)
    for m in ('44.5;AGO12H','44.5;AGO12H1','44.5','44.5;','abc;NOW','nan;NOW','9.9;NOW','-20;NOW','14;NOW','80.5;NOW',' 44.5;NOW','44.5x;NOW','44.5;1790000100','1e1;NOW'): seq(f'message {m!r}',0.0,[Q(),Q(message=m),Q(),Q(dt=10000),Q()],T)
    seq('message just in time',0.0,[Q(),Q(dt=9749,message='44.5;NOW'),Q()],T); seq('message 10 s after the start',35.0,[Q(),Q(dt=9750,message='44.5;NOW'),Q()],T)
    seq('second message',0.0,[Q(),Q(message='44.5;NOW'),Q(message='50.5;NOW'),Q()],T); seq('unreadable, then good message',0.0,[Q(),Q(message='x;NOW'),Q(message='50.5;NOW'),Q()],T)
    seq('stale message cancels RTC memory',42.5,[Q(),Q(message='44.5;AGO12H1'),Q(dt=10000),Q()],T); seq('unreadable message leaves RTC memory',42.5,[Q(),Q(message='x;NOW'),Q(dt=10000),Q()],T)
    seq('clock arrives later',0.0,[Q(),Q(message='44.5;1790000000'),Q(dt=60000),Q(clock=T+100),Q(),Q()])
    seq('clock never arrives',0.0,[Q(),Q(message='44.5;1790000000'),Q(dt=119999),Q(dt=2),Q(clock=T+100),Q()])
    seq('publishing with a clock',30.0,[Q(),Q(dt=10001),Q(pid=F(31.0)),Q(pid=F(r32(31.1))),Q(pid=F(r32(31.11))),Q(pid=F(r32(30.9)),clock=7)],T)
    D=86400000
    seq('uptime beyond 24.8 and 49.7 days',0.0,[Q(),Q(dt=10001,pid=F(31.0)),Q(pid=F(32.0),dt=24*D),Q(pid=F(33.0),dt=2*D),Q(pid=F(34.0)),Q(message='44.5;NOW'),Q(pid=F(35.0)),Q(dt=24*D,pid=F(36.0))],T)
    save('integral','Section 4.12.',routing=dict(columns=['algorithm','restored value','PID integral after','Hybrid trim after','value that will be stored'],rows=rows),
        storage=dict(columns=['events','clock ms','PID integral after','RTC memory after','MQTT message published in this pass'],note='Object created at clock 5000. Events in order: advance the clock by dt (default 250) ms and the wall clock by clock s; pid = PID integral set by the controller; message = retained MQTT message received (NOW, AGO12H, AGO12H1 = wall clock, 43200 s earlier, 43201 s earlier); then one persistence pass.',sequences=seqs))

# ---------------------------------------------------------------- scenarios (defects)
def scenarios():
    seqs=[]; A=[ALIVE]
    def rep(n,**k): return [dict(k,answers=A) for _ in range(n)]
    def sc(name,evs,**k): seqs.append(run(Ctl(now=5000),name,evs))
    S=lambda **k: {a:(F(b) if a in FL else b) for a,b in k.items()}
    sc('mode off, room sensor lost, heatOnSensorFail on: heats',[dict(set=S(roomSource=1,heatOnSensorFail=1),mode='off',answers=A),dict(room=F(20.0),answers=A)]+rep(3)+rep(4,dt=30000)+rep(2))
    sc('no room temperature since start: neither fail-safe nor manual mode heats',[dict(set=S(roomSource=1,heatOnSensorFail=1),mode='heat',answers=A)]+rep(5,dt=30000)+[dict(mode='manual',answers=A)]+rep(2))
    sc('built-in sensor: start with 0 C',[dict(mode='heat',aht=[20.0,45.0],answers=A)]+rep(700))
    sc('built-in sensor fails after start: old value used for ever',[dict(mode='heat',aht=[20.0,45.0],answers=A)]+rep(20)+[dict(aht='fail',answers=A)]+rep(30,dt=5100))
    sc('outside temperature 0.0 from the boiler: curve switches off',[dict(set=S(roomSource=1,algo=1,outSource=1),mode='heat',answers=A)]+[dict(room=F(18.0),answers=[ALIVE,[4,27,d&0xffff]]) for d in (256,1,0,-1,-256)])
    sc('chMax lowered: PID integral follows only after the next ID 49 or 57 answer',[dict(set=S(roomSource=1,roomSp=25.0),mode='heat',answers=A),dict(room=F(20.0),integral=F(70.0),answers=A)]+rep(2)+[dict(set=S(chMax=50.0),answers=A)]+rep(3)+[dict(answers=[[4,49,0x501e]])]+rep(2))
    sc('boiler reports 100 C: flow setpoint above 80',[dict(set=S(roomSource=1,roomSp=30.0),mode='heat',answers=[[4,49,0x641e],[4,57,0x6400]]),dict(room=F(20.0),answers=A)]+rep(2))
    sc('chMin 35: CH never off with the PID',[dict(set=S(roomSource=1,roomSp=18.0,chMin=35.0),mode='heat',answers=A),dict(room=F(24.0),answers=A)]+rep(3)+[dict(set=S(algo=2),answers=A)]+rep(2)+[dict(mode='off',answers=A)]+rep(2))
    sc('NaN integral stays',[dict(set=S(roomSource=1),mode='heat',answers=A),dict(room=F(20.0),integral=F(NAN),answers=A)]+rep(2)+[dict(answers=[[4,49,0x461e]])]+rep(2))
    sc('target change gives an extra integration step',[dict(set=S(roomSource=1),mode='heat',answers=A),dict(room=F(20.0),answers=A)]+rep(2)+[dict(dt=50,set=S(roomSp=r32(21+.5*(i%2))),answers=A) for i in range(6)]+[dict(dt=50,set=S(roomSp=r32(21.55)),answers=A),dict(dt=50,set=S(roomSp=r32(21.6)),answers=A)]+rep(2))
    sc('target change of exactly 0.1f counts as changed',[dict(set=S(roomSource=1,roomSp=b2f(f2b(.1))),mode='heat',answers=A),dict(room=F(-1.0),answers=A)]+rep(1)+[dict(dt=50,set=S(roomSp=b2f(f2b(.2))),answers=A),dict(dt=50,set=S(roomSp=b2f(f2b(.1)+1)),answers=A),dict(dt=50,set=S(roomSp=b2f(f2b(.2))),answers=A)]+rep(1))
    sc('room sensor lost and back: filter and integral',[dict(set=S(roomSource=1,heatOnSensorFail=1),mode='heat',answers=A),dict(room=F(20.0),answers=A)]+rep(2)+[dict(room=F(20.4),answers=A)]+rep(3)+rep(1,dt=113000)+rep(8)+[dict(room=F(17.0),answers=A)]+rep(5))
    sc('same with heatOnSensorFail off and the curve',[dict(set=S(roomSource=1,algo=1,outSource=2),mode='heat',answers=A),dict(room=F(20.0),outside=F(5.0),answers=A)]+rep(2)+rep(1,dt=116000)+rep(6)+[dict(room=F(17.0),answers=A)]+rep(3))
    sc('one reading of 0 C from the built-in sensor, room 1 K above target',[dict(set=S(roomSp=19.0,roomTempFilter=1.0),mode='heat',aht=[20.0,45.0],answers=A)]+rep(12)+[dict(set=S(roomTempFilter=b2f(0x3c087a8d)),integral=F(-99.0),answers=A)]+rep(4)+[dict(aht=[0.0,45.0],answers=A)]+rep(9)+[dict(aht=[20.0,45.0],answers=A)]+rep(150))
    for al in (0,1,2): sc(f'pushed values outside every limit, algorithm {al}',[dict(set=S(roomSource=1,algo=al,outSource=2,roomSp=18.0),mode='heat',outside=F(5.0),answers=A),dict(room=F(24.0),outside=F(5.0),answers=A)]+[dict(room=F(v),answers=A) for v in (3.4e38,3.4e38,-3.4e38,-3.4e38)]+rep(2)+[dict(room=F(24.0),answers=A)]*4)
    sc('the function for pushed values alone, without the text conversion',[dict(set=S(roomSource=1,algo=1,outSource=2),mode='heat',answers=A),dict(room=F(20.0),answers=A),dict(room=F(INF),answers=A)]+rep(1)+[dict(room=F(INF),answers=A)]+rep(1)+[dict(room=F(20.0),answers=A)]*4)
    for name,ans in (('DATA-INVALID',[6,27,0]),('UNKNOWN-DATAID',[7,27,0])):
        for off in (0,10): sc(f'curve, boiler answers ID 27 with {name}, offset {off*.05}',[dict(set=S(roomSource=1,algo=1,outSource=6,extOffset=off),mode='heat',answers=A),dict(room=F(20.0),answers=[[4,27,0x500]])]+rep(1)+[dict(answers=[ans])]*4)
    for src in (0,2,3): sc(f'curve after a restart, outside source {src}, no value yet',[dict(set=S(roomSource=1,algo=1,outSource=src),mode='heat',answers=A),dict(room=F(20.0),answers=A)]+rep(2))
    c=Ctl(now=5000); r=run(c,'Hybrid frost call survives an algorithm change: CH on in mode off',[dict(set=S(roomSource=1,algo=3),mode='off',answers=A),dict(room=F(3.0),answers=A)]+rep(3)+[dict(set=S(algo=0,chMin=35.0),answers=A)]+rep(2)+[dict(room=F(4.0),answers=A)]+[dict(set=S(chMin=0.0),answers=A)]+rep(1)); r['note']='uses Hybrid (spec 04) for the first passes'; seqs.append(r)
    save('scenarios','Section 8, defects of the original, as passes like in 01-loop.json (event aht = [temperature, humidity] measured by the built-in sensor, or "fail"). A replacement that fixes a defect must differ here on purpose.',columns=OUTC,sequences=seqs)
# ---------------------------------------------------------------- long runs: reported faults and the wrap of the millisecond counter
def longrun():
    seqs=[]; W=1<<32; S=lambda **k: {a:(F(b) if a in FL else b) for a,b in k.items()}
    def lr(name,start,n,dt,first,every=(),at={},algo_note=None):
        c=Ctl(now=start); rows=[]; last=None
        for i in range(n):
            ev=dict(first) if i==0 else {}
            for e in every:
                if i%e['each']==0:
                    for k,v in e.items():
                        if k=='answers': ev['answers']=ev.get('answers',[])+v
                        elif k!='each': ev[k]=v
            for k,v in at.get(i,{}).items(): ev[k]=v
            c.s.now+=dt; do(c,ev); c.apply(); o=state(c,c.step()); key=(o[1],o[2],o[3],o[4][0],o[10],o[11])
            if key!=last or i==n-1: rows.append([i]+o[:-1]); last=key
        seqs.append(dict(name=name,clock_at_start=start,dt=dt,passes=n,first=first,every=list(every),at=[[k,v] for k,v in at.items()],rows=rows))
    al=dict(each=1,answers=[ALIVE]); room=lambda v,e=30: dict(each=e,room=F(v))
    for a in (1,2): lr(f'K06: outside temperature from the boiler constant for an hour, algorithm {a}',5000,3700,1000,dict(set=S(roomSource=1,algo=a,outSource=6),mode='heat'),[dict(each=1,answers=[[4,27,0x500]]),room(20.0)])
    lr('built-in sensor: restart with the room 2 K above target',5000,1200,1000,dict(set=S(roomSp=18.0),mode='heat',aht=[20.0,45.0]),[al])
    lr('built-in sensor absent, heatOnSensorFail on',5000,600,1000,dict(set=S(heatOnSensorFail=1),mode='heat'),[al])
    lr('external sensor: one report, then silence for 24 h',5000,1440,60000,dict(set=S(roomSource=3),mode='heat',external=F(20.0)),[al])
    lr('K03: curve, chMin 15, room above target',5000,14400,1000,dict(set=S(roomSource=1,algo=1,outSource=2,chMin=15.0,roomSp=16.5),mode='heat',outside=F(8.0)),[al,room(19.9)])
    lr('K03: curve, chMin 15, room crosses the band',5000,6000,1000,dict(set=S(roomSource=1,algo=1,outSource=2,chMin=15.0,roomSp=18.0),mode='heat',outside=F(8.0)),[al,room(17.5)],{i:dict(room=F(r32(18+.6*math.cos(i/600)))) for i in range(0,6000,30)})
    lr('K05: PID, chMin 35, room 6 K above target, 24 h',5000,21600,4000,dict(set=S(roomSource=1,chMin=35.0,roomSp=18.0),mode='heat'),[al,room(24.0,20)])
    lr('K05: same with chMin 0',5000,3000,4000,dict(set=S(roomSource=1,roomSp=18.0),mode='heat'),[al,room(24.0,20)])
    lr('K12: sensor lost for 14 days with heatOnSensorFail',5000,20160,60000,dict(set=S(roomSource=1,heatOnSensorFail=1),mode='heat',room=F(20.0)),[al],{1:dict(room=F(20.0))})
    for a in (0,1,2): lr(f'link lost, algorithm {a}',5000,200,1000,dict(set=S(roomSource=1,algo=a,outSource=2),mode='heat',outside=F(5.0)),[room(19.0)],{**{i:dict(answers=[ALIVE]) for i in range(10)},150:dict(answers=[ALIVE])})
    lr('link lost, manual',5000,200,1000,dict(set=S(roomSource=1),mode='manual'),[room(19.0)],{**{i:dict(answers=[ALIVE]) for i in range(10)},150:dict(answers=[ALIVE])})
    lr('counter wrap: PID and link',W-200000,400,1000,dict(set=S(roomSource=1),mode='heat'),[room(20.0)],{i:dict(answers=[ALIVE]) for i in range(170)})
    lr('counter wrap: pushed value lost',W-60000,200,1000,dict(set=S(roomSource=1),mode='heat'),[al],{1:dict(room=F(20.0))})
    lr('counter wrap: cooling times',W-100000,700,1000,dict(set=S(roomSource=1,roomSp=22.0,roomTempFilter=1.0),mode='cool',answers=[[4,3,0x500]]),[al,room(23.0,1)],{i:dict(room=F(21.0)) for i in range(3,300)})
    for ph in (204,255): lr(f'counter wrap: built-in sensor, 51 ms passes, phase {ph}',W-20000-ph,2200,51,dict(mode='heat',aht=[20.0,45.0]),[al],{1200:dict(aht=[23.0,45.0])})
    c=Ctl(now=5000); c.answer(4,6,0x0101); bo=[]
    c.s.call(0x42020c74,OT,60,f2b(65.0)); T0=c.s.now
    for ms in (0,3599999,3600000,86400000,2151083647,2151083648,2151083649,2592000000,4294967295,4294967296+3599999,4294967296+3600000): c.s.now=T0+ms; c.s.call(0x420212d8,OT,56); bo.append([ms,'%08x'%c.w(0xa0)])
    save('longruns','Reported faults (K numbers of docs/research/known-bugs.md) and the wrap of the 32-bit millisecond counter. Passes as in 01-loop.json with a constant dt. Events of pass i: "first" (only pass 0), then every entry of "every" whose "each" divides i, then the entry of "at" for i (it replaces a key of the same name). Event external = value reported by the external sensor. Rows: [pass, columns...], listed only when validity, ready, error, outside, CH bit or status byte change, and for the last pass.',
        columns=['pass']+OUTC[:-1],sequences=seqs,boost=dict(columns=['ms since a DHW boost of 60 min at 65 C was started','ID 56 request'],note='DHW setpoint 60, ID 6 allows writing',rows=bo))
if __name__=='__main__':
    for f in (pid,onoff,filt,limits,modes,loop,sensors,cooling,messages,integral,scenarios,longrun): f()
