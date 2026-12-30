#!/usr/bin/env python3
"""Runs the heating control of the original 3.0.0 on a PC: settings object, thermostat manager (sensor choice, apply_settings) and
OpenTherm manager, all built by the original's own constructors, with a virtual clock. Used by gen_vectors_01.py.

    from ctlenv import Ctl
    c = Ctl()                       # constructors have run; c.s is the simulator, c.s.now the clock in ms
    c.set(roomSp=21.0, pidKp=30.0); c.mode('heat'); c.apply()    # settings -> controller, as the main loop does
    c.step()                        # one pass of the OpenTherm task body, with the arguments the original task would pass
    c.link_ready=True; c.answer(typ, id, data)                   # boiler answer through the original's response handler
The OpenTherm link (vtable of 4 functions) is replaced by hooks: requests are recorded in c.sent. No network, no I2C, no tasks.
"""
import os, re, sys, struct, time
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from xtsim import Sim, f2b, b2f, p2d, sx, M
FW=os.path.join(H,'../../reference/firmware/3.0.0-stock.bin')
APP=0x3fca5530; OT=APP+8; PREFS=0x3fca5f7c; NAN=float('nan')
FAKE=0x4ff00000
F32={'chMax':0x26c,'chMin':0x288,'manualSp':0x2a4,'roomTempFilter':0x2c0,'pidKi':0x2dc,'pidKp':0x2f8,'roomSp':0x314,'dhwSp':0x330,'sensorFailSp':0x34c,
     'hysteresisTop':0x3a0,'hysteresisBot':0x3bc,'curveOffset':0x3d8,'curveSlope':0x3f4,'faultThreshold':0x1e0}
U8={'heatOnSensorFail':0x5d,'feelsLike':0xa5,'algo':0xed,'outSource':0x105,'legionella':0xd01,'intOffset':0x1ad,'extOffset':0x1c5}
I32={'faultCount':0x1fc,'roomSource':0x218,'legionellaDay':0xd1c}
AHT=APP+0x61c; EXT=APP+0x63c; PUSH=APP+0x65c; PUSHOUT=APP+0x698; BLE=APP+0x4a0
def parity(x): return bin(x).count('1')&1
def ot(typ,id,data=0):
    v=typ<<28|id<<16|data&0xffff; return v|parity(v)<<31
class CSim(Sim):
    """Sim plus 16 bytes of RTC slow memory at 0x50000000 and a thread area for errno"""
    def __init__(s,fw): s.rtc=bytearray(16); super().__init__(fw)
    def rb(s,a,n): return bytes(s.rtc[a-0x50000000:a-0x50000000+n]) if 0<=a-0x50000000<16 else super().rb(a,n)
    def wr(s,a,v,n=4):
        if 0<=a-0x50000000<16: s.rtc[a-0x50000000:a-0x50000000+n]=(v&((1<<8*n)-1)).to_bytes(n,'little')
        else: super().wr(a,v,n)
    def decode(s,pc):
        w=int.from_bytes(s.rb(pc,3).ljust(3,b'\0'),'little')
        if w&0xff000f==0xe30000: r=w>>12&15; return 3,lambda a:a.__setitem__(r,s.R+0x17000)                     # rur THREADPTR
        return super().decode(pc)
def strtof(t):
    """C strtof for the texts used here: returns (value, characters used)"""
    m=re.match(r'[ \t\n\v\f\r]*([-+]?(?:(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?|inf(?:inity)?|nan))',t,re.I)
    return (b2f(f2b(float(m.group(1)))),m.end()) if m else (0.0,0)
class Ctl:
    def __init__(k,fw=None,now=1000,ctor=True):
        s=k.s=CSim(fw or open(FW,'rb').read()); s.now=now; k.log=[]; k.sent=[]; k.delays=[]; k.link_ready=False; k.busy=0; k.aht=None; k.time=0; k.tasks=[]; k.queues=0
        h=s.hooks; ok=lambda s,a:0
        h[0x40377540]=h[0x4038a528]=lambda s,a:s.now&M; h[0x40377320]=lambda s,a:((s.now*1000)&M,(s.now*1000)>>32)
        def log(s,a): s._va=1; k.log.append((s.now,s.printf(s.cstr(a[0]),a[1:6],s.cursp).replace('\x1b[0;','').replace('\x1b[0m','').strip())); return 0
        h[0x42013188]=log
        def snp(s,a):
            s._va=3; f=s.cstr(a[2]); b=('%.*f'%(a[3],p2d(a[4],a[5])) if f=='%.*f' else s.printf(f,a[3:6],s.cursp)).encode('latin1','replace')
            if a[1]: s.wb(a[0],b[:a[1]-1]+b'\0')
            return len(b)
        h[0x4211c9a4]=snp; h[0x4211c8b0]=ok
        def inc(s,a): v=(s.rd(a[0])|s.rd(a[0]+4)<<32)+(a[2]|a[3]<<32); s.wr(a[0],v); s.wr(a[0]+4,v>>32); return None
        h[0x4038aa10]=inc; h[0x4038aaf8]=lambda s,a:(s.rd(a[0]),s.rd(a[0]+4))
        h[0x403865cc]=lambda s,a:k.delays.append(a[0]) or 0
        def die(n):
            def f(s,a): raise Exception(n)
            return f
        h[0x40383a8c]=die('stack check'); h[0x403839e4]=die('ESP_ERROR_CHECK'); h[0x42112074]=die('bad_function_call')
        h[0x4200a488]=lambda s,a:0 if s.rd(a[0],1) else 1; h[0x4200a5bc]=lambda s,a:s.wr(a[0],1,1)          # static-init guards
        h[0x40383f84]=lambda s,a:s.malloc(8); h[0x40384084]=h[0x4038422c]=lambda s,a:1; h[0x4038436c]=h[0x40384580]=ok; h[0x403845f4]=ok
        h[0x403841fc]=lambda s,a:s.malloc(8); h[0x40384434]=lambda s,a:1
        for x in(0x4038479c,0x403847e0,0x40384928): h[x]=ok
        h[0x42111cb4]=lambda s,a:s.malloc(a[0]); h[0x42111c84]=ok
        h[0x40387094]=lambda s,a:k.tasks.append(s.cstr(a[1])) or 1
        h[0x4211bcd4]=lambda s,a:(s.wr(a[0],k.time) or s.wr(a[0]+4,0) if a[0] else None,(k.time&M,k.time>>32))[1]                       # time()
        def lt(s,a): g=time.gmtime(s.rd(a[0])); s.wb(a[1],struct.pack('<9i',g.tm_sec,g.tm_min,g.tm_hour,g.tm_mday,g.tm_mon-1,g.tm_year-1900,(g.tm_wday+1)%7,g.tm_yday-1,0)); return a[1]
        h[0x4211ac28]=lt                                                                                  # localtime_r, time zone UTC
        h[0x4203b35c]=ok; h[0x4203aff0]=ok; h[0x4203b0d0]=ok                                              # BLE radio: values are written directly
        h[0x4201f7e0]=ok                                                                                 # MQTT topic name
        h[0x400023d0]=lambda s,a:(lambda q:(q&M,q>>32))((a[1]<<32|a[0])>>(a[2]&63))                       # __lshrdi3
        h[0x40001200]=lambda s,a:s.wb(a[0],s.rb(a[1],a[2]) if a[2] else b'') or a[0]                       # memmove
        h[0x4000120c]=lambda s,a:(lambda x,y:(x>y)-(x<y))(s.rb(a[0],a[2]),s.rb(a[1],a[2])) if a[2] else 0   # memcmp
        def fa(n,sg):                                                                                    # atomic fetch-add
            def f(s,a): o=s.rd(a[0],n); s.wr(a[0],(o+sg*a[1])&(1<<8*n)-1,n); return o
            return f
        h[0x4038a890]=fa(1,1); h[0x4038a978]=fa(4,1); h[0x4038a9c4]=fa(4,-1)
        h[0x4038a930]=lambda s,a:(s.rd(a[0]),s.wr(a[0],a[1]))[0]
        h[0x400013f8]=lambda s,a:min(len(s.cstr(a[0])),a[1])                                               # strnlen
        # AHT20 at the I2C level: k.aht = None (absent), 'fail' (every transfer fails), (temperature, humidity) or [raw temperature, raw humidity]
        h[0x420132e8]=lambda s,a:1; h[0x42131508]=lambda s,a:s.wr(a[2],1) or 0
        h[0x42131a20]=lambda s,a:0 if k.aht is not None else 0x107
        def tx(s,a):
            if k.aht is None or k.aht=='fail': return 0x107
            if s.rb(a[1],1)==b'\xac':
                v=k.aht if isinstance(k.aht,list) else [round((k.aht[0]+50)/200*(1<<20)),round(k.aht[1]/100*(1<<20))]
                k.meas=(s.now,v)
            return 0
        def rx(s,a):
            if k.aht is None or k.aht=='fail': return 0x107
            st,v=k.meas; T,H=v; b=bytes([0x18|(0x80 if 0<=s.now-st<80 and not k.instant else 0),H>>12&255,H>>4&255,(H&15)<<4|T>>16&15,T>>8&255,T&255]); c=0xff
            for x in b:
                c^=x
                for _ in range(8): c=(c<<1^0x31 if c&0x80 else c<<1)&255
            s.wb(a[1],(b+bytes([c]))[:a[2]]); return 0
        k.meas=(-1000,[0,0]); k.instant=False; h[0x4213180c]=tx; h[0x42131978]=rx
        def stf(s,a): v,n=strtof(s.cstr(a[0])); a[1] and s.wr(a[1],a[0]+n); return f2b(v)
        def stl(s,a): t=s.cstr(a[0]); m=re.match(r'\s*[-+]?\d+',t); a[1] and s.wr(a[1],a[0]+(m.end() if m else 0)); return max(-1<<31,min((1<<31)-1,int(m.group()))) if m else 0
        h[0x4211caa4]=stf; h[0x4211cde8]=stl
        h[0x40001344]=lambda s,a:(lambda i:a[0]+i if i>=0 else 0)(s.rb(a[0],a[2]).find(a[1]&255))             # memchr
        k.pub=None; h[0x42019a64]=lambda s,a:setattr(k,'pub',s.cstr(a[2])) or 0
        v=FAKE; h[v]=ok; h[v+4]=lambda s,a:int(k.link_ready); h[v+8]=lambda s,a:k.sent.append((s.now,a[1])) or 0; h[v+12]=lambda s,a:k.busy; h[v+16]=ok
        k.vt=s.malloc(64); [s.wr(k.vt+4*i,v+4*min(i,4)) for i in range(16)]
        k.vt2=s.malloc(64); [s.wr(k.vt2+4*i,v+16) for i in range(16)]
        k.link=s.malloc(64); s.wr(k.link,k.vt); k.mqtt=s.malloc(64); s.wr(k.mqtt,k.vt2); k.net=s.malloc(64)
        if ctor:
            s.call(0x4200f974,PREFS); s.call(0x4202bdd8,APP,PREFS,k.mqtt,k.net)
            s.call(0x42020488,OT,k.link)
    # settings
    def set(k,**kw):
        s=k.s
        for n,v in kw.items():
            if n in F32: s.wf(PREFS+F32[n],v)
            elif n in U8: s.wr(PREFS+U8[n],v,1)
            else: s.wr(PREFS+I32[n],v)
        s.wr(PREFS+0xe08,s.rd(PREFS+0xe08)+1)
    def cppstr(k,t):
        p=k.s.malloc(24); b=t.encode(); q=p+8 if len(b)<16 else k.s.malloc(len(b)+1); k.s.wb(q,b+b'\0'); k.s.wr(p,q); k.s.wr(p+4,len(b)); 
        if q!=p+8: k.s.wr(p+8,len(b))
        return p
    def mode(k,m): k.s.call(0x42013cc0,PREFS,k.cppstr(m))
    def dhwmode(k,m): k.s.call(0x42013d54,PREFS,k.cppstr(m))
    def apply(k): k.s.call(0x4202c34c,APP,0)
    def poll_sensor(k): k.s.call(0x4202c100,APP)
    # one pass of the OpenTherm task: same argument preparation as the task at 0x4202bd18
    def step(k):
        s=k.s; P=PREFS; n=len(k.delays)
        s.call(0x42120f64,APP+0xc0,s.rd(P+0x3d8),s.rd(P+0x3f4),s.rd(P+0x3bc),s.rd(P+0x3a0))
        s.call(0x420215d0,OT,s.rd(P+0x314),s.rd(APP+0x7a4) if s.rd(APP+0x7ac,1) else 0x7fc00000,s.rd(P+0xed,1),s.rd(APP+0x7a8))
        return sx(k.delays[-1],32) if len(k.delays)>n else None
    def raw(k,sp,room,algo,outside=NAN):
        n=len(k.delays); k.s.call(0x420215d0,OT,f2b(sp),f2b(room),algo,f2b(outside)); return sx(k.delays[-1],32) if len(k.delays)>n else None
    def answer(k,typ,id,data=0): k.s.call(0x420206a4,OT,ot(typ,id,data))
    # stored PID integral (RTC memory and retained MQTT message)
    def rtc_set(k,v): k.s.wr(0x50000000,f2b(v))
    def rtc_get(k): return k.s.rd(0x50000000)
    def retainer(k):
        s=k.s; R=s.malloc(80); t=s.malloc(40); s.wb(t,b'diyless_thermostat_x/iterm\0'); tag=s.malloc(16); s.wb(tag,b'retainer\0')
        s.wb(R,bytes(80)); s.wr(R+4,k.mqtt); s.wr(R+0xc,APP); s.wr(R+0x10,s.now+10000); s.wr(R+0x18,t); s.wr(R+0x1c,26); s.wr(R+0x40,tag); k.topic=t; return R
    def retained(k,R,text): s=k.s; p=s.malloc(len(text)+1); s.wb(p,text.encode()+b'\0'); s.call(0x42021cc4,R,k.topic,p,len(text))
    def b(k,o): return k.s.rd(OT+o,1)
    def w(k,o): return k.s.rd(OT+o)
    def f(k,o): return k.s.rf(OT+o)
    def ab(k,o): return k.s.rd(APP+o,1)
    def af(k,o): return k.s.rf(APP+o)
