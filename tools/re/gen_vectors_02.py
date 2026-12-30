#!/usr/bin/env python3
"""Writes specs/vectors/02-*.json by running the original STM32 link and OpenTherm manager of 3.0.0 in the emulator (otenv.py, xtsim.py).

    python3 -I tools/re/gen_vectors_02.py [output directory]      (about one minute, most of it for 02-wrap)
Every expected value is read back from the original's memory or from the bytes it passed to the UART driver. Only library functions (clock,
UART driver, queues, locks, soft-float, log) are replaced. The state names are explained in specs/02-stm32-and-opentherm.md, section 3.
"""
import sys, os, json, struct, math
H_DIR=os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode=True
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from otenv import *
TOGGLE=0x3fca76d4
F=dict(member_id=(8,'b'),fault=(9,'b'),ch_active=(0xa,'b'),dhw_active=(0xb,'b'),flame=(0xc,'b'),cooling_active=(0xd,'b'),ch2_active=(0xe,'b'),diagnostic=(0xf,'b'),
 t_boiler=(0x10,'f'),pressure=(0x14,'f'),t_dhw=(0x18,'f'),t_dhw2=(0x1c,'f'),t_outside=(0x20,'f'),t_return=(0x24,'f'),t_exhaust=(0x28,'s'),modulation=(0x2a,'b'),
 oem_fault=(0x2b,'b'),fault_flags=(0x2c,'b'),max_tset=(0x2d,'b'),ch_upper=(0x2e,'b'),ch_lower=(0x2f,'b'),dhw_upper=(0x30,'b'),dhw_lower=(0x31,'b'),capacity=(0x32,'b'),
 min_modulation=(0x33,'b'),burner_starts=(0x34,'h'),burner_hours=(0x36,'h'),product_type=(0x38,'b'),cooling_supported=(0x39,'b'),dhw_config=(0x3a,'b'),control_type=(0x3b,'b'),
 low_load=(0x3c,'b'),dhw_present=(0x3d,'b'),ot_version=(0x40,'f'),master_id=(0x5c,'b'),ch_enable=(0x64,'b'),dhw_enable=(0x65,'b'),cooling_mode=(0x66,'b'),room_target=(0x68,'f'),
 room_filtered=(0x6c,'f'),room_known=(0x70,'b'),flow=(0x78,'f'),dhw_setpoint=(0x7c,'f'),ch_max=(0x80,'b'),max_modulation=(0x81,'b'),id14_sent=(0x82,'b'),id14_loop=(0x83,'b'),
 manual=(0x84,'b'),manual_setpoint=(0x88,'f'),seen=(0x8c,'b'),last_valid=(0x90,'w'),pid_min=(0xac,'b'),pid_max=(0xad,'b'),pid_integral=(0xb0,'f'),
 tret_samples=(0xf0,'h'),tret_mirror=(0xf2,'h'),tret_zero=(0xf4,'h'),outside_samples=(0x100,'h'),flame_rises=(0x10a,'b'),hp_likely=(0x10c,'b'),
 cooling_call=(0x10d,'b'),cooling_level=(0x10e,'b'),cooling_level_sent=(0x10f,'b'),cooling_changed=(0x110,'w'),hybrid_ch=(0x114,'b'),last_status=(0x116,'s'),
 dhw_writable=(0x118,'b'),max_writable=(0x119,'b'),repeat=(0x11a,'b'),first_failure=(0x11c,'w'),boost_end=(0x120,'w'),boost_temp=(0x124,'f'),id14_ignored=(0x128,'b'),
 id14_ignored_count=(0x129,'b'),override=(0x12c,'f'),override_last=(0x130,'f'),override_count=(0x134,'b'),override_cancelled=(0x138,'f'),override_function=(0x13c,'b'),
 calibrating=(0x148,'b'),hybrid_feedback=(0x428,'b'),hybrid_heating_limit=(0x429,'b'),algorithm=(0x458,'b'),sent=(0x470,'w'),parity_errors=(0x478,'w'),other_invalid=(0x480,'w'),
 timeouts=(0x488,'w'),not_initialised=(0x490,'w'))
SZ=dict(b=1,h=2,s=2,w=4,f=4)
CAPS=[28,27,15,17,18,33,26,32,116,120,14,56,57,127,125,9,100,7]
def num(x):
    if isinstance(x,float): return None if x!=x else x
    return x
class T(Link):
    def __init__(k):
        super().__init__(); k.got=[]; k.boot()
        s=k.s; k.vers=k.rx()
        k.snap=bytes(s.ram); k.t0=s.now; k.heap=s.heap; k.qs=dict(k.queues)
    def reset(k): k.s.ram[:]=k.snap; k.s.now=k.t0; k.s.heap=k.heap; k.rxq=b''; k.tx.clear(); k.log.clear(); k.delays.clear(); k.out.clear(); k.calls.clear(); return k
    def get(k,n):
        if n=='caps': return ''.join('PSUQ'[k.b(0xde+i)] for i in range(18))
        o,t=F[n]; v=k.s.rd(OT+o,SZ[t]); return num(b2f(v)) if t=='f' else sx(v,16) if t=='s' else v
    def set(k,**kw):
        for n,v in kw.items():
            if n=='caps':
                for i,c in enumerate(v): k.sb(0xde+i,'PSUQ'.index(c))
            else: o,t=F[n]; k.s.wr(OT+o,f2b(NAN if v is None else v) if t=='f' else v&M,SZ[t])
        return k
    def diff(k,before,skip=()): return {n:v for n in list(F)+['caps'] if n not in skip and (v:=k.get(n))!=before[n]}
    def all(k): return {n:k.get(n) for n in list(F)+['caps']}
def h8(w): return '%08x'%w
out={}
def put(name,about,**kw): out[name]=dict(about=about,source='3.0.0 stock image, run in tools/re/xtsim.py by tools/re/gen_vectors_02.py',**kw)
k=T(); s=k.s; ERR=[]
# ------------------------------------------------------------------ 02-link
enc=[]
def cap(fn):
    k.reset(); fn(); return b''.join(b for _,b in k.tx).hex()
p=s.R
def ver(): s.wr(p,0,1); s.call(0x42029e98,STM,p)
enc.append(dict(message='status request',hex=cap(ver)))
WORDS=[0,0x80000000,0x00000300,0x80190000,0x10012D80,0x90014000,0xffffffff,0x12345678,0xA0600A06,0x900E6400,0x1038FF00,0x0F0F0F0F,0xF0F0F0F0]
for w in WORDS:
    enc.append(dict(message='opentherm request',word=h8(w),hex=cap(lambda:s.call(0x4202a63c,COMM,w))))
class Cap:
    """records what the original delivers to its handlers"""
    def __enter__(c):
        c.ev=[]; h=s.hooks
        def otr(s,a): c.ev.append(['opentherm response',h8(a[1]),a[2]&255]); return 0
        def st(s,a): c.ev.append(['status response']); return 0
        h[0x4202a694]=otr; h[0x42121448]=st; return c
    def __exit__(c,*a):
        for x in(0x4202a694,0x42121448): s.hooks.pop(x,None)
dec=[]
def D(name,data,chunks=None):
    k.reset()
    with Cap() as c:
        for part in (chunks or [data]):
            k.rxq+=part
            while k.rxq: k.rx()
    r=dict(name=name); r['hex']=[x.hex() for x in chunks] if chunks else data.hex(); r['delivers']=c.ev; dec.append(r)
g=resp(0x40190A80); g2=resp(0xC0000200,1)
D('good response',g); D('two responses back to back',g+g2); D('noise before the start byte',b'\x01\x55\xff\x60\x0f'+g); D('no start byte',g[1:])
D('split over several reads',b'',[g[:1],g[1:4],g[4:9],g[9:]]); D('stop byte missing, next frame follows',g[:-1]+g2); D('truncated frame, then a good one',g[:7]+b'\x60'+g2)
D('one nibble missing',g[:5]+g[6:]); D('one nibble too many',g[:5]+b'\x03'+g[5:]); D('one byte (two nibbles) too many',g[:5]+b'\x03\x04'+g[5:]); D('one byte (two nibbles) missing',g[:5]+g[7:])
for i,b in enumerate((0xA0,0x61,0x10,0xFF,0x60)): D(f'byte {b:02x} in the middle',g[:6]+bytes([b])+g[6:])
D('start byte repeated directly',b'\xa0\xa0\xa0'+g[1:]); D('byte in the middle replaced by ff, next frame good',g[:6]+b'\xff'+g[7:]+g2)
for cs in (b'\0\0\0\0',b'\x0f\x0f\x0f\x0f',b'\x01\x02\x03\x04'): D('checksum nibbles '+cs.hex(),g[:-5]+cs+b'\x60')
D('checksum nibbles left out',g[:-5]+b'\x60'); D('data bit flipped (parity of the OpenTherm word wrong)',g[:4]+bytes([g[4]^1])+g[5:])
for st in (0,1,2,3,4,255): D(f'status byte {st}',resp(0x40190A80,st))
D('empty frame',b'\xa0\x60'); D('only an identifier',b'\xa0\x00\x05\x60'); D('identifier and checksum, no payload',b'\xa0\x00\x05\0\0\0\0\x60')
for t in (0,1,4,6,7,99,255): D(f'unknown message {t}',frame(t,b'\x01\x02\x03\x04\x05')+g)
D('status response, 7 bytes',frame(2,bytes(range(7)))); D('status response, 6 bytes',frame(2,bytes(6))); D('status response, 8 bytes',frame(2,bytes(8)))
D('63 nibbles',b'\xa0'+b'\x01'*63+b'\x60'+g); D('64 nibbles (30 bytes payload of unknown message)',b'\xa0'+b'\x01'*64+b'\x60'+g); D('65 nibbles',b'\xa0'+b'\x01'*65+b'\x60'+g)
D('message 100 starts a stream; ends with the stop byte',b'\xa0\x06\x04\x04\x01\x04\x02\x60'+g); D('stream longer than 64 nibbles',b'\xa0\x06\x04'+b'\x04\x01'*60+b'\x60'+g)
sen=[]
def sensor(name,seq,off=0.0):
    k.reset(); s.call(0x4202a608,EXT,f2b(off)); st=[]
    for tt,l in seq:
        b=k.rx(frame(3,struct.pack('<IfH',0x11223344,tt,l))); st.append(dict(hex=frame(3,struct.pack('<IfH',0x11223344,tt,l)).hex(),temperature_in=num(tt) if not math.isinf(tt) else str(tt),light_in=l,
            valid=s.rd(EXT+9,1),temperature=s.rf(EXT+12),light=s.rd(EXT+16,2)))
    sen.append(dict(name=name,offset=num(off),steps=st))
sensor('normal',[(21.5,300),(21.75,0),(-10.25,65535)]); sensor('limits',[(-55.0,1),(-55.01,2),(125.0,3),(125.01,4)])
sensor('not a number and infinite',[(20.0,10),(NAN,11),(math.inf,12),(-math.inf,13),(20.5,14)])
sensor('offset 1.5',[(20.0,1)],1.5); sensor('offset 6.3',[(20.0,1)],6.3); sensor('offset 6.4 is refused, stays 0',[(20.0,1)],6.4); sensor('offset -6.3',[(20.0,1)],-6.3); sensor('offset NaN is refused',[(20.0,1)],NAN)
put('02-link','Frames between the ESP32 and the STM32. "hex" is the byte stream on the UART. "delivers" lists what the receiver hands on, in order (response word, status byte). "startup": driver calls in order, with the numbers of ESP-IDF 5.5. "rx_lock": falling edges on the receive line and passes of the receive loop, times in ms, with the effect on the light sleep lock.',
    encode=enc,decode=dec,sensor=sen)
st0=[[x[1]]+[('handler' if v>1000000 else v) for v in x[2:]] for x in k.gpio]
lk=[]
def L(name,steps):
    k.reset(); r=[]; t0=s.now
    for t_,what in steps:
        s.now=t0+t_; k.calls.clear()
        if what=='edge': s.call(0x40377558,STM)
        else: k.rx(bytes.fromhex(what))
        r.append([t_,what or 'loop']+[f'{c} {n}' for _,c,n in k.calls if c.startswith('lock')])
    lk.append(dict(name=name,steps=r))
L('taken on the first edge, released more than 10 ms later',[(0,'edge'),(5,'edge'),(9,''),(10,''),(11,''),(12,''),(20,'edge')])
L('released by a stop byte',[(0,'edge'),(3,g[:5].hex()),(4,g[5:].hex()),(5,''),(30,'')])
L('a stop byte without a lock does nothing',[(0,g.hex()),(20,'')])
out['02-link'].update(startup=st0,rx_lock=lk)
# ------------------------------------------------------------------ 02-ot-frames
bl=[]; pr=[]
for typ in range(8):
    for id,d in ((0,0),(0,0x0300),(1,0x3c80),(25,0xff80),(127,0xffff),(128,1),(255,0x8000)): bl.append([typ,id,d,h8(s.call(0x42046ea8,typ,id,d))])
for w in sorted({int(b[3],16) for b in bl}|{0,1,0x7fffffff,0x40190A80,0xC0190A81,0x40190A81}):
    pr.append(dict(word=h8(w),parity_ok=1-s.call(0x42124124,w),type=s.call(0x42124140,w),id=s.call(0x42124148,w),f88=b2f(s.call(0x42124150,w))))
put('02-ot-frames','OpenTherm words. "build" rows are [message type, data ID, data, word]. "parse" gives parity (1 = even number of ones), type, ID and the data as signed f8.8.',build=bl,parse=pr)
# ------------------------------------------------------------------ 02-requests
rq=[]
def req(id,toggle=None,**kw):
    k.reset().set(**kw)
    if toggle is not None: s.wr(TOGGLE,toggle,1)
    b=k.all(); s.call(0x420212d8,OT,id); w=k.request(); r=dict(id=id,state=kw,word=h8(w))
    c=k.diff(b,('last_valid',))
    if c: r['changes']=c
    if toggle is not None: r['state']=dict(kw,id57_toggle=toggle); r['id57_toggle_after']=s.rd(TOGGLE,1)
    rq.append(r)
for v in (10.0,10.00390625,10.001,20.0,35.0,40.123,55.998,55.99805,64.99,80.0,90.0,100.0): req(1,flow=v)
for v in (0,1,8,131,255): req(2,master_id=v)
for v in (0,1,20,55,100): req(7,cooling_level=v)
for v in (0,1,50,99,100):
    for l in (0,1): req(14,max_modulation=v,id14_loop=l,id14_sent=1)
for v in (5.0,18.5,20.3,21.0,21.049,30.0,35.0): req(16,room_target=v)
for v in (-5.0,-0.05,0.0,18.123,19.98,21.349,29.999,40.0): req(24,room_filtered=v)
for w in (0,1):
    for v in (30.0,50.0,55.4,55.6,60.0,65.0): req(56,dhw_writable=w,dhw_setpoint=v)
    req(56,dhw_writable=w,dhw_setpoint=50.0,boost_end=k.t0+1,boost_temp=60.0); req(56,dhw_writable=w,dhw_setpoint=50.0,boost_end=k.t0,boost_temp=60.0)
for tg in (0,1):
    for cm,up,wr_ in ((0,80,1),(60,80,1),(80,80,1),(81,80,1),(5,80,1),(60,80,0),(60,55,1)): req(57,toggle=tg,ch_max=cm,ch_upper=up,max_writable=wr_)
req(124); req(126)
for i in (3,5,6,9,15,17,18,25,26,27,28,32,33,48,49,100,116,120,125,127): req(i)
put('02-requests','The word the thermostat sends for each data ID in a given state. States not listed have their start-up value (see the spec).',cases=rq)
# ------------------------------------------------------------------ 02-status-flags
cols=['ch_enable','flow','dhw_enable','dhw_present','cooling_mode','cooling_call','cooling_supported','manual','algorithm','hybrid_feedback','hybrid_heating_limit','hybrid_ch','lost']
rows=[]
def st(v):
    d=dict(zip(cols,v)); lost=d.pop('lost'); k.reset().set(**d); s.now=k.t0+(60001 if lost else 60000); s.call(0x420212d8,OT,0); return v+[h8(k.request())]
base=[1,40.0,1,1,0,0,0,0,0,0,0,0,0]
import itertools
for ch,dhw,pres,mode,call,sup,lost in itertools.product((0,1),repeat=7): rows.append(st([ch,40.0,dhw,pres,mode,call,sup,0,0,0,0,0,lost]))
for ch,fl,man,al,fb,hl,hc in itertools.product((0,1),(10.0,10.01,40.0),(0,1),(0,1,2,3),(0,1),(0,1),(0,1)): rows.append(st([ch,fl,1,1,0,0,0,man,al,fb,hl,hc,0]))
put('02-status-flags','Data ID 0 request for combinations of the state. "lost" = 1: more than 60000 ms since the last valid answer (exactly 60001; 0 = exactly 60000).',columns=cols+['word'],rows=rows)
# ------------------------------------------------------------------ 02-responses
rs=[]
def feed(w,status=1): k.rx(resp(w,status))
def R(name,frames,**kw):
    k.reset().set(**kw); k.set(repeat=0); s.now=k.t0+100; steps=[]
    for f in frames:
        w,st_=f if isinstance(f,tuple) else (f,1); b=k.all(); feed(w,st_); steps.append(dict(word=h8(w),status=st_,changes=k.diff(b,('last_valid',)),valid=int(k.get('last_valid')==s.now)))
        s.now+=500
        k.set(last_valid=0)
    rs.append(dict(name=name,state=kw,steps=steps))
PRE=dict(t_boiler=1.0,pressure=2.0,t_dhw=3.0,t_dhw2=4.0,t_outside=5.0,t_return=6.0,t_exhaust=7,modulation=8,oem_fault=9,fault_flags=3,capacity=24,min_modulation=12,burner_starts=13,burner_hours=14,product_type=15,ot_version=2.5,
    ch_upper=75,ch_lower=25,dhw_upper=65,dhw_lower=35,max_tset=70,dhw_setpoint=50.0,override_function=1)
for hb in (0,0xff):
    for lb in (0,1,2,4,8,16,32,64,128,0x0a,0x0e,0xff): R(f'status {lb:02x}, two equal answers',[ot(4,0,hb<<8|lb)]*2)
R('status changes need two equal answers in a row',[ot(4,0,x) for x in (0x0a,0x0a,0x02,0x0a,0x0a,0x00,0x00,0x01,0x02,0x01,0x01)])
for d in (0x0000,0x0100,0x0200,0x0400,0x0800,0x1000,0x3f0b,0x0183,0xffff): R('slave configuration',[ot(4,3,d)])
for d in (0x0000,0x0100,0x2104,0x3fff,0xff00): R('fault flags',[ot(4,5,d)],fault_flags=1,oem_fault=1)
for d in (0x0000,0x0101,0x0202,0x0303,0x0300,0x0003,0x0301,0x0103,0xffff,0xfcfc): R('remote parameter flags',[ot(4,6,d)])
for seq in ([20.0]*4,[20.0,20.0,21.0,21.0,21.0],[20.0]*3+[0.0]*3,[30.0]*3,[30.00390625]*3,[-1.0]*3,[0.0]*3): R('remote override '+','.join(map(str,seq)),[ot(4,9,f88(x)) for x in seq])
R('cancelled override is ignored until another value arrives',[ot(4,9,f88(x)) for x in [20.0]*3+[21.0]*3+[20.0]*3],override_cancelled=20.0)
for d in (0x0000,0x0300,0x0400,0x180a,0x6450,0x6451,0x6500,0xff00,0x18ff): R('capacity and minimum modulation',[ot(4,15,d)])
F88=(0x0000,0x0080,0x0100,0x2d40,0x7fff,0x8000,0xff80,0xffff,0xf600)
for i in (18,25,26,27,28,32):
    for d in F88: R(f'ID {i} f8.8',[ot(4,i,d)])
for d in (0x0000,0x00ff,0x2880,0x6400,0x64ff,0x6500,0xff00): R('modulation',[ot(4,17,d)])
for d in (0,70,0x7fff,0x8000,0xffff): R('exhaust temperature',[ot(4,33,d)])
for d in (0x0000,0x3c23,0x410a,0xffff,0x0a0a): R('DHW bounds',[ot(4,48,d)])
for d in (0x0000,0x0a0a,0x0b0b,0x5014,0x6414,0x6565,0x6564,0x3c65,0xffff,0x1e1e): R('CH bounds',[ot(4,49,d)])
for d in (0x5014,0x3214): R('CH bounds with own maximum 55',[ot(4,49,d)],ch_max=55)
for t in (4,5):
    for d in (0x3700,0x37ff,0x0000,0xff00): R('DHW setpoint',[ot(t,56,d)])
    for d in (0x0a00,0x0b00,0x4b00,0x4bff,0x6400,0x6500,0x0000): R('maximum CH setpoint',[ot(t,57,d)])
for d in (0x3c00,0x3200): R('maximum CH setpoint with own maximum 55',[ot(4,57,d)],ch_max=55)
for i,ds in ((100,(0,1,2,3,0xff00)),(116,(0,1,65535)),(120,(0,1,65535)),(125,(0x0202,0x0220,0x0400,0xffff)),(127,(0x1105,0x00ff,0xff00))):
    for d in ds: R(f'ID {i}',[ot(4,i,d)])
for t in (6,7):
    for i in sorted(set(CAPS)|{0,1,2,3,5,6,16,24,25,48,49,124,126}): R(f'{"DATA-INVALID" if t==6 else "UNKNOWN-DATAID"} for ID {i}',[ot(t,i,0x0000 if t==7 else 0x1234)],**PRE)
for i in range(4): R(f'request type {i} is not an answer',[ot(i,25,0x2800)],**PRE)
R('wrong parity',[ot(4,25,0x2800)^0x80000000],**PRE); R('wrong parity, status invalid',[(ot(4,25,0x2800)^0x80000000,2)],**PRE)
for st_ in (0,2,3,4): R(f'good word with status {st_}',[(ot(4,25,0x2800),st_)],**PRE)
R('DATA-INVALID word with status 2',[(ot(6,25,0),2)],**PRE); R('UNKNOWN word with status 2',[(ot(7,25,0),2)],**PRE); R('timeout, word 0',[(0,3)],**PRE); R('not initialised, word 0',[(0,0)],**PRE); R('invalid, word 0',[(0,2)],**PRE)
for i in (7,117,118,119,121,122,123,200): R(f'answer to ID {i}, which is not evaluated',[ot(4,i,0x1234)],**PRE)
put('02-responses','Answers from the boiler, fed as link messages. "changes" lists every state that changed; "valid" = 1 if the answer counts as a sign of life. Steps are 500 ms apart.',cases=rs)
# ------------------------------------------------------------------ 02-capability
cp=[]
def caprow(): return k.get('caps')
def C(name,frames,**kw):
    k.reset().set(**kw); st_=[]
    for f in frames: feed(f); st_.append([h8(f),caprow()])
    cp.append(dict(name=name,state=kw,steps=st_))
a=ot(4,28,0x2000); u=ot(7,28); d=ot(6,28)
C('acknowledged once: supported',[a]); C('three times unknown: unsupported',[u]*4); C('an acknowledge resets the counter',[u,u,a,u,u,u]); C('data invalid changes nothing',[u,u,d,u]); C('write acknowledge counts too',[ot(5,14,0x6400),ot(5,56,0x3700)])
C('unsupported stays unsupported on acknowledge',[a],caps='U'+'P'*17); C('quarantined stays quarantined on acknowledge',[a],caps='Q'+'P'*17); C('quarantined can become unsupported',[u,u,u],caps='Q'+'P'*17); C('IDs outside the list are not tracked',[ot(7,25)]*4+[ot(7,48)]*4)
C('all IDs unknown three times',[ot(7,i) for i in CAPS for _ in range(3)]); C('all IDs acknowledged',[ot(4,i,0) for i in CAPS])
sv=[]
for um,qm,ident,mem,prod in ((0,0,0,0,0),(1,2,0,0,0),(0x3ffff,0,0x0b11,0,0),(5,7,0x0b11,11,17),(5,7,0x0b11,12,17),(5,7,0,12,17),(5,7,0x0b11,0,17),(0x40000,0,0,0,0)):
    k.reset().set(member_id=mem,product_type=prod); s.call(0x4201ff04,OT,um,qm,ident); r=caprow(); q=p; s.call(0x42120c64,OT,q,q+4,q+8)
    sv.append(dict(unsupported=um,quarantined=qm,identity=ident,member_id=mem,product_type=prod,caps=r,packed=[s.rd(q),s.rd(q+4),s.rd(q+8)]))
hc=[]
HN=('tret_samples','tret_mirror','tret_zero','outside_samples','flame_rises','hp_likely','id14_ignored','id14_ignored_count','caps')
def H(name,calls,**kw):
    k.reset().set(**dict(kw)); k.set(last_valid=k.t0); t0=s.now; b={x:k.get(x) for x in HN}; st_=[]
    for dt,n,ch in calls:
        k.set(**ch)
        for _ in range(n): s.call(0x4201ffd8,OT); s.now+=dt
        n_={x:k.get(x) for x in HN}; st_.append(dict(set=ch,passes=n,ms_per_pass=dt,changes={x:v for x,v in n_.items() if v!=b[x]})); b=n_
    hc.append(dict(name=name,state=kw,steps=st_))
S='S'*18; on=dict(caps=S,flame=1,ch_active=1,dhw_active=0,t_boiler=50.0,burner_starts=7,ch_upper=80)
last=dict(); hour=3600000
H('return temperature always 0',[(1000,58,{}),(hour,1,{}),(1000,1,{})],t_return=0.0,**on); H('too few samples',[(1000,57,{}),(hour,1,{}),(1000,1,{})],t_return=0.0,**on)
H('return equals flow',[(1000,100,{}),(hour,1,{}),(1000,1,{})],t_return=49.6,**on); H('return 0.5 below flow is fine',[(1000,100,{}),(hour,1,{}),(1000,1,{})],t_return=49.5,**on)
H('90 % bad: quarantined',[(1000,90,{}),(1000,8,dict(t_return=40.0)),(hour,1,{}),(1000,1,{})],t_return=0.0,**on); H('89 % bad: fine',[(1000,89,{}),(1000,9,dict(t_return=40.0)),(hour,1,{}),(1000,1,{})],t_return=0.0,**on)
H('recovers',[(1000,100,{}),(hour,1,{}),(1000,1,{})],t_return=40.0,**dict(on,caps='Q'+S[1:])); H('probing is not quarantined',[(1000,100,{}),(hour,1,{}),(1000,1,{})],t_return=0.0,**dict(on,caps='P'+S[1:]))
for kk in (dict(flame=0),dict(ch_active=0),dict(dhw_active=1),dict(caps='U'+S[1:])): H('not counted: '+json.dumps(kk),[(1000,3,{})],t_return=0.0,**dict(on,**kk))
H('outside temperature stuck',[(1000,18,{}),(hour,1,{}),(1000,1,{})],t_outside=7.0,t_return=30.0,**on); H('outside temperature stuck, 19 samples',[(1000,17,{}),(hour,1,{}),(1000,1,{})],t_outside=7.0,t_return=30.0,**on)
H('outside temperature moves by 0.125',[(1000,20,{}),(1000,20,dict(t_outside=7.125)),(hour,1,{}),(1000,1,{})],t_outside=7.0,t_return=30.0,**on); H('quarantined outside temperature does not recover, although it moves',[(1000,20,dict(t_outside=4.0)),(1000,20,dict(t_outside=9.0)),(hour,1,{}),(1000,1,{})],t_return=30.0,**dict(on,caps='SQ'+S[2:])); H('outside temperature out of range',[(1000,3,dict(t_outside=-40.0)),(1000,3,dict(t_outside=50.0)),(1000,3,dict(t_outside=-39.9))],t_return=30.0,**on)
H('burner starts never change',[x for _ in range(6) for x in ((1000,1,dict(flame=1)),(1000,1,dict(flame=0)))]+[(hour,1,{}),(1000,1,{})],t_return=30.0,**dict(on,burner_starts=0)); H('burner starts change',[x for n in range(6) for x in ((1000,1,dict(flame=1,burner_starts=8+n//4)),(1000,1,dict(flame=0)))],t_return=30.0,**on)
H('boiler ignores the modulation limit',[(1000,4,{}),(1000,1,{}),(1000,2,dict(modulation=50)),(1000,9,{})],t_return=30.0,max_modulation=50,modulation=56,**on); H('modulation 5 above the limit is accepted',[(1000,9,{})],t_return=30.0,max_modulation=50,modulation=55,**on)
H('modulation limit 100 is not checked',[(1000,9,{})],t_return=30.0,max_modulation=100,modulation=120,**on); H('not checked while calibrating',[(1000,9,{})],t_return=30.0,max_modulation=50,modulation=80,calibrating=1,**on)
for cs_,up in ((0,0),(0,1),(0,60),(0,61),(1,80)): H('heat pump guess',[(1000,1,{})],cooling_supported=cs_,**dict(on,ch_upper=up))
put('02-capability','Which data IDs the boiler supports. "caps" has one letter per ID in the order of "ids": P probing, S supported, U unsupported, Q quarantined. "learn": answers fed one by one. "restore": map loaded from the stored masks, then packed again '
    '(packed = unsupported, quarantined, identity). "health": the check that runs once per control pass; "set" is applied first, then each pass is followed by the clock advancing.',ids=CAPS,learn=cp,restore=sv,health=hc)
D_=sys.argv[1] if len(sys.argv)>1 else os.path.join(H_DIR,'../../specs/vectors')
# ------------------------------------------------------------------ 02-connection
cn={}
rows=[]
for seen,fault,age in ((0,0,0),(0,1,0),(1,0,0),(1,0,1149),(1,0,1150),(1,1,1149),(1,1,1150),(1,0,60000),(1,0,60001),(1,0,3000000000)):
    k.reset().set(seen=seen,fault=fault,last_valid=(k.t0-age)&M); rows.append([seen,fault,age,s.call(0x420218f0,OT)&255,s.call(0x420210a8,OT)&255])
cn['age']=dict(columns=['seen','fault','ms since last valid answer','connected','lost'],rows=rows)
rows=[]
for sent,a_ in ((0,(0,0,0,0)),(1,(1,0,0,0)),(3,(1,2,3,0)),(1000,(9,10,999,1000)),(10,(30,0,0,0)),(100000,(999,1000,1999,2000))):
    k.reset().set(sent=sent,parity_errors=a_[0],other_invalid=a_[1],timeouts=a_[2],not_initialised=a_[3])
    rows.append([sent]+list(a_)+[' / '.join(f"{s.call(0x42021918,sent,0,x,0)}%" for x in a_)])
cn['statistics']=dict(columns=['sent','parity_errors','other_invalid','timeouts','not_initialised','text'],rows=rows)
rows=[]
for start,mins in ((1000,60),(1000,0),(0,0),(4294967295,60),(1000,1),(1000,65535)):
    k.reset(); s.now=start; s.call(0x42020c74,OT,mins,f2b(60.0)); e=k.get('boost_end'); a_=[]
    for dt in (0,mins*60000-1,mins*60000,mins*60000+1): s.now=(start+dt)&M; a_.append(s.call(0x42020cbc,OT)&255)
    rows.append([start,mins,e]+a_)
cn['dhw_boost']=dict(columns=['start ms','minutes','boost_end','active at once','active 1 ms before the end','at the end','1 ms after'],rows=rows)
def P(name,steps,**kw):
    """one pass of the task body per step; manual flow control so that the PID plays no part"""
    k.reset().set(**dict(dict(manual=1,manual_setpoint=40.0),**kw)); r=[]
    for dt,ch,a_ in steps:
        s.now+=dt; k.set(**ch); b=k.all(); n=len(k.tx); d=k.step(**a_)
        r.append(dict(advance_ms=dt,set=ch,**{x:num(v) for x,v in a_.items()},sends=[h8(struct.unpack('<I',untx(x)[1])[0]) for _,x in k.tx[n:]],changes={x:v for x,v in k.diff(b).items() if x in ('flow','room_target','override','override_cancelled','cooling_call','cooling_level','repeat','cooling_changed')}))
    return dict(name=name,state=kw,steps=r)
N=NAN; v=lambda **a:dict(dict(room_sp=21.0,room=20.0),**a)
cn['override']=[P('override wins over the own setpoint; cancelled by a change of more than 0.1 when bit 0 or 1 of the function byte is set',
    [(1000,{},v()),(1000,dict(override=18.0),v()),(1000,{},v(room_sp=21.1)),(1000,{},v(room_sp=21.25)),(1000,{},v(room_sp=21.25))],override_function=fn) for fn in (0,1,2,3,4)]
cn['control']=[P('control pass once per second, at once on a new target, never without a room temperature',[(1000,{},v()),(500,dict(manual_setpoint=50.0),v()),(499,{},v()),(1,{},v()),(300,dict(manual_setpoint=60.0),v(room_sp=21.05)),(100,{},v(room_sp=21.3)),(1000,dict(manual_setpoint=45.0),v(room=N)),(1000,{},v(room_sp=22.0,room=N)),(1000,{},v(room=20.5))]),
    P('heating disabled gives 10',[(1000,{},v()),(1000,dict(ch_enable=0),v()),(1000,dict(ch_enable=1),v())]),
    P('no answer for more than 60 s gives 10; the setpoint returns with the first pass after an answer',[(1000,{},v()),(59000,{},v()),(1000,{},v()),(1000,dict(last_valid=62000),v())],last_valid=1000)]
warm=lambda r,**a:v(room_sp=21.0,room=r,**a)
rows=[]
for alg in (0,1,2,3):
    for man in (0,1):
        for che in (0,1):
            for cal in (0,1):
                for age in (60000,60001):
                    for rm in (20.0,N):
                        k.reset(); s.now=200000; k.set(algorithm=alg,manual=man,manual_setpoint=40.0,ch_enable=che,calibrating=cal,flow=45.0,room_filtered=20.0,room_known=1,last_valid=200000-age); s.wr(OT+0x94,100000); s.wr(OT+0x14c,190000)
                        if age==60000 and not man and not cal and che|(alg==3) and rm==rm: continue
                        k.step(room_sp=21.0,room=rm,algo=alg,outside=5.0); fl=k.get('flow'); s.call(0x420212d8,OT,0); rows.append([alg,man,che,cal,int(age>60000),num(rm),num(fl),h8(k.request())])
cn['lost']=dict(columns=['algorithm','manual','ch_enable','calibrating','lost','room','flow after the pass','word for ID 0'],note='flow was 45 before the pass, target 21, dhw_enable 1. Rows where a control algorithm of specs 01 or 04 decides are left out.',rows=rows)
cn['cooling']=[P('call on at +0.3, off at -0.2, waiting times',[(1000,{},warm(21.2)),(1000,dict(room_filtered=21.29),warm(21.29)),(1000,dict(room_filtered=21.5),warm(21.5)),(1000,dict(room_filtered=22.0),warm(22.0)),(1000,dict(room_filtered=24.0),warm(24.0)),(1000,dict(room_filtered=20.5),warm(20.5)),(176999,dict(room_filtered=20.5,last_valid=183000),warm(20.5)),(1000,dict(room_filtered=20.5),warm(20.5)),
    (1000,dict(room_filtered=22.0,last_valid=184000),warm(22.0)),(297999,dict(room_filtered=22.0,last_valid=480000),warm(22.0)),(1001,dict(room_filtered=22.0),warm(22.0)),(1000,dict(cooling_mode=0),warm(22.0))],cooling_mode=1,cooling_supported=1),
    P('needs the boiler to report cooling',[(1000,{},warm(23.0)),(1000,dict(room_filtered=23.0),warm(23.0))],cooling_mode=1,cooling_supported=0)]
put('02-connection','Connection state, statistics text, DHW boost time, remote override, control pass and cooling request. "steps": the clock advances, "set" is applied, then one pass of the OpenTherm task body runs; the link never answers here.',**cn)
# ------------------------------------------------------------------ 02-polling
def boiler(unsupported=(),status=0x0a,answers={}):
    Rr={0:status,3:0x0104,5:0x0000,6:0x0303,9:0,15:0x180a,17:f88(40.5),18:f88(1.5),25:f88(45.25),26:f88(50),27:f88(3.5),28:f88(35),32:f88(20),33:70,48:0x3c23,49:0x5014,56:f88(55),57:f88(75),100:0,116:1234,120:567,125:0x0202,127:0x1105}; Rr.update(answers)
    def f(w,now):
        i=w>>16&255; ty=w>>28&7
        if i in unsupported or ty==0 and i not in Rr: return ot(7,i),2
        return (ot(5,i,w&0xffff) if ty==1 else ot(4,i,Rr[i])),1
    return f
def run(name,b,T_,lat=100,compact=False,events=(),**kw):
    k.reset().set(**dict(dict(manual=1,manual_setpoint=40.0,last_valid=k.t0),**kw)); s.wr(TOGGLE,0,1); tn=s.now; end=k.t0+T_; pend=[]; ev=[]; evs=list(events); marks=[]; caps=k.get('caps'); room=20.0
    while True:
        nxt=min([tn]+[x[0] for x in pend]+[k.t0+x[0] for x in evs]); s.now=max(s.now,nxt)
        if s.now>=end: break
        while evs and k.t0+evs[0][0]<=s.now:
            _,kind,val=evs.pop(0); marks.append([s.now-k.t0,kind])
            if callable(val): b=val
            elif isinstance(val,float): room=val
            else: k.set(**val)
        while pend and pend[0][0]<=s.now: k.rx(pend.pop(0)[1])
        if k.get('caps')!=caps: caps=k.get('caps'); marks.append([s.now-k.t0,'caps '+caps])
        if s.now>=tn:
            n=len(k.tx); d=k.step(room_sp=21.0,room=room)
            for _,x in k.tx[n:]:
                w=struct.unpack('<I',untx(x)[1])[0]; ev.append([s.now-k.t0,h8(w)]); r=b(w,s.now-k.t0)
                if r: l=lat if len(r)<3 else r[2]; pend.append((s.now+l,resp(*r[:2]))); pend.sort(key=lambda x:x[0])
            tn=s.now+max(d,1)
    lab=lambda w:str(int(w,16)>>16&255)+('w' if int(w,16)>>28&7==1 else '')
    r=dict(name=name,answer_after_ms=lat,duration_ms=T_,state=kw)
    if marks: r['marks']=marks
    if compact: r['ids']=' '.join(lab(w) for _,w in ev)
    else: r['sent']=ev
    return r
full=boiler(answers={3:0x0504})
minimal=boiler(unsupported=(7,9,15,16,18,24,26,27,28,32,33,100,116,120,125,127))
no_stm=lambda w,t:None
no_boiler=lambda w,t:(0,3,1000)
def flaky(w,t): return (0,3,1000) if 10000<=t<14000 else full(w,t)
pl=[run('boiler that knows every data ID',full,70000),run('minimal boiler: after three UNKNOWN answers an ID is left out',minimal,480000,compact=True),run('answers after 20 ms',full,12000,lat=20),run('slow answers, 700 ms',full,20000,lat=700),run('very slow answers, 1200 ms',full,20000,lat=1200),
 run('STM32 silent from the start',no_stm,30000),run('STM32 falls silent for 90 s',full,130000,events=[(20000,'STM32 silent',no_stm),(110000,'STM32 answers again',full)]),
 run('no boiler: the STM32 reports a timeout after 1000 ms, always',no_boiler,150000),run('boiler lost for 4 s: the same word is repeated',flaky,20000),run('boiler lost for 90 s',full,140000,events=[(20000,'boiler lost',no_boiler),(110000,'boiler back',full)]),
 run('fault flag set: the special slot asks for ID 5',boiler(status=0x01),20000),run('cooling: the special slot sends ID 7',full,40000,cooling_mode=1,cooling_supported=1),run('modulation limit sent three times',full,200000,compact=True),run('modulation limit repeated for ever when asked to',full,200000,compact=True,id14_loop=1),
 run('answers after 239 ms, the median of the published log V22',full,70000,lat=239),run('hot water switched off (dhw_enable 0): ID 56 is still written',full,70000,dhw_enable=0),
 run('room temperature unknown from 20 s, boiler lost from 30 s to 130 s: the setpoint in ID 1 stays, CH enable in ID 0 goes',full,160000,events=[(20000,'room temperature unknown',NAN),(30000,'boiler lost',no_boiler),(130000,'boiler back',full)])]
put('02-polling','What the thermostat sends when, from the first pass of the OpenTherm task. Times in ms since then. "sent" rows are [time, word]; "ids" is the same without times, w = write. The simulated STM32 answers "answer_after_ms" after the request. Manual flow setpoint 40, room 20, setpoint 21.',cases=pl)
# ------------------------------------------------------------------ 02-wrap
W=1<<32; LAST=0x3fca76d8
def echo(w): i=w>>16&255; return resp(ot(5 if w>>28&1 else 4,i,0x0104 if i==3 else 0x0303 if i==6 else 0x5014 if i in(48,49) else 0x4b00 if i==57 else w&0xffff if w>>28&1 else 0x0a00))
def wrun(first,lat,kind,T_,wrap=True):
    """First pass of the task `first` ms before the 32-bit millisecond counter wraps (wrap=False: the same run far away from the wrap)."""
    k.reset().set(manual=1,manual_setpoint=40.0); s.wr(LAST,0); s.wr(TOGGLE,0,1); t0=W-first if wrap else 1000; k.set(last_valid=t0&M); s.wr(OT+0x94,t0&M); t=tn=t0; pend=[]; sent=[]; old=s.limit; s.limit=60000; end='runs'
    try:
        while t<t0+T_:
            t=max(t,min([tn]+[p[0] for p in pend])); s.now=t&M
            while pend and pend[0][0]<=t: k.rx(pend.pop(0)[1])
            if t>=tn:
                n=len(k.tx); d=k.step(room_sp=21.0,room=20.0)
                for _,x in k.tx[n:]:
                    w=struct.unpack('<I',untx(x)[1])[0]; sent.append([t-t0,h8(w)])
                    if kind=='boiler answers': pend.append((t+lat,echo(w)))
                    elif kind=='boiler silent': pend.append((t+1000,resp(0,3)))
                tn=t+max(d,1)
    except Exception as e:
        if 'runaway' not in str(e): raise
        end='time stamp loop'
    s.limit=old
    if wrap and end=='runs' and not [x for x in sent if x[0]>=first]: end='silent'
    return end,sent
ws=[]; sh=[]
for first,lat,kind in ((10000,100,'boiler answers'),(10400,100,'boiler answers'),(10110,100,'boiler answers'),(10000,20,'boiler answers'),(10060,239,'boiler answers'),(10000,700,'boiler answers'),(10000,0,'boiler silent'),(10000,0,'STM32 silent')):
    e,q=wrun(first,lat,kind,first+10000); _,q2=wrun(first,lat,kind,first+10000,False)
    ws.append(dict(first_pass_ms_before_wrap=first,link=kind,answer_after_ms=lat,original=e,original_sent=q[-3:],required_sent=q2))
for lat in (30,50,100,150,239,300,500,700,900):
    c=dict(silent=0)
    for ph in range(330): e,_=wrun(10000+10*ph,lat,'boiler answers',14000+10*ph); c[e]=c.get(e,0)+1
    assert sum(c.values())==330 and 'runs' not in c; sh.append([lat,c['silent'],c.get('time stamp loop',0)])
e,q=wrun(10000,100,'boiler answers',10000+6*3600000); assert e=='silent'
long_=dict(first_pass_ms_before_wrap=10000,answer_after_ms=100,observed_after_wrap_ms=6*3600000,words_after_wrap=0,last_words=q[-6:],adapter_state=s.rd(COMM+0x18,1),deadline=s.rd(COMM+0x1c),lost=s.call(0x420210a8,OT)&255,flow=k.get('flow'))
put('02-wrap','The 32-bit millisecond counter wraps after 49.7 days. "original": what 3.0.0 does: "silent" = no word is ever sent again, "time stamp loop" = it counts up one by one with interrupts masked. "original_sent": its last three words. "required_sent": what we do instead; it is what the original sends in the same run away from the wrap. Times in ms since the first pass. "share" counts the outcomes for 330 start times, 10 ms apart. The boiler echoes written data.',
    cases=ws,share=dict(columns=['answer_after_ms','silent','time stamp loop'],rows=sh),long_run=long_)
# ------------------------------------------------------------------ STM32 update without a boot loader answer: only the times of the pins and the UART
def update():
    k.reset(); ev=[]; keep=dict(s.hooks); H=s.hooks; b0=s.now
    def put_(*a): ev.append([s.now-b0,*a]); return 0
    def wait(s_,a): s.now+=a[0]; return 0
    H[0x42099bbc]=H[0x403774e8]=lambda s_,a:put_('gpio',a[0]&255,a[1]&1); H[0x403865cc]=wait; H[0x420a2440]=lambda s_,a:put_('uart closed'); H[0x420a1b08]=lambda s_,a:put_('uart open',s.rd(a[1]))
    for x in (0x420a22c0,0x420a1a70,0x420a1ec0,0x40001c38,0x42039484,0x420394ec,0x42039554,0x42039468): H[x]=lambda s_,a:0
    H[0x420a2248]=lambda s_,a:s.wr(a[1],0) or 0
    H[0x420a208c]=lambda s_,a:put_('sent',s.rb(a[1],a[2]).hex()) and 0 or a[2]
    p_=s.malloc(1000); s.call(0x42029e04,STM,p_,1000); s.hooks=keep; put_('traffic allowed again',1-s.rd(STM+0x115,1)); return ev
out['02-link']['update_without_answer']=dict(note='Update of the STM32 when its boot loader never answers: [ms, what, values]. gpio 13 = reset (0 = held in reset), gpio 44 = BOOT0.',events=update())
def dump(v,ind=0):
    if isinstance(v,dict) and ind<1: return '{\n'+',\n'.join(f'{json.dumps(a)}: {dump(b,ind+1)}' for a,b in v.items())+'\n}\n'
    if isinstance(v,list) and ind==1 and v and isinstance(v[0],(dict,list)): return '[\n'+',\n'.join(' '+json.dumps(x) for x in v)+'\n]'
    return json.dumps(v,allow_nan=False)
for n,v in out.items():
    open(os.path.join(D_,n+'.json'),'w').write(dump(v)); print(n,{a:len(b) for a,b in v.items() if isinstance(b,list)})
