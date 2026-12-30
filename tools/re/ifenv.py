#!/usr/bin/env python3
"""Runs the interfaces of the original 3.0.0 on a PC: settings object with its storage, HTTP handlers, MQTT integration, schedule and hold,
all built by the original's own start-up code, with virtual clock, storage (NVS) and network. Used by gen_vectors_03.py.

    from ifenv import If
    k = If()                                   # static objects constructed, settings loaded from the (empty) k.nvs, web routes registered
    k.http('POST','/save-config',{'chMin':35}) # -> (status, headers, body)
    k.get('/config-state')                     # -> decoded JSON
    k.val('chMin'), k.vals(), k.dirty()        # stored value by storage key; items waiting to be saved
    k.save(); k.nvs['ot-thermostat']           # write out; {key: (type, value)}
    k.unix = 1767225600; k.s.now += 20000; k.schedule(); k.hold()    # one pass of the main loop's calls
    k.mqtt('/mode','heat'); k.pub              # command below .../cmnd/things/thermostat/properties; published (topic, payload, qos, retain)
Nothing here talks to a network. Builds on xtsim.py.
"""
import os, sys, struct, json, hashlib, re, math
sys.dont_write_bytecode=True; sys.tracebacklimit=4
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from xtsim import Sim, f2b, b2f, sx, M, p2d, d2p
FW=os.path.join(H,'../../reference/firmware/3.0.0-stock.bin')
PREFS=0x3fca5f7c; WEB=0x3fca4dd0; APP=0x3fca5530; HOLD=0x3fca5cf0; SCHED=0x3fca5d30; HAMQTT=0x3fca4f70; MQTT=0x3fca5d98; TIME=0x3fca5f60; IDS=0x3fca5eec; RETAIN=0x3fca53ec
MAC='A1B2C3D4E5F6'
ERR={0:'500 Internal Server Error',3:'400 Bad Request',8:'408 Request Timeout'}
class S2(Sim):
    def _len(s,a): return len(s.cstr(a).encode('latin1'))
    ur={}
    def decode(s,pc):
        w=int.from_bytes(s.rb(pc,3).ljust(3,b'\0'),'little')
        if w&0xff000f==0xe30000: r=w>>12&15; return (3,lambda a:a.__setitem__(r,s.ur.get(w>>4&255,0)))      # rur
        if w&0xff000f==0xf30000: return (3,lambda a:s.ur.__setitem__(w>>8&255,a[w>>4&15]))                   # wur
        return super().decode(pc)
class If:
    def __init__(k,nvs=None,fw=None):
        s=k.s=S2(fw or open(FW,'rb').read()); s.heap=0x3fcb0000; s.now=5000; s.ur={0xe7:0x3fcaf000}; k.size={}; k.free={}; s.malloc=k.alloc; k.unix=0; k.nvs=nvs if nvs is not None else {}; k.handles=[]; k.log=[]; k.pub=[]; k.sub=[]
        k.routes={}; k.req=None; k.tasks=[]; k.rnd=0; k.restarts=0
        h=s.hooks; ok=lambda s,a:0
        def die(n):
            def f(s,a): raise Exception(n)
            return f
        h[0x40377540]=h[0x4038a528]=lambda s,a:s.now&M; h[0x40377320]=lambda s,a:((s.now*1000)&M,(s.now*1000)>>32)
        def log(s,a): s._va=1; k.log.append(s.printf(s.cstr(a[0]),a[1:6],s.cursp).strip()); return 0
        h[0x42013188]=log; h[0x4038a450]=lambda s,a:(setattr(s,'_va',3),k.log.append(s.printf(s.cstr(a[2]),a[3:6],s.cursp).strip()))and 0
        def snp(s,a):
            s._va=3; b=k.fmt(s.cstr(a[2]),a[3:6]).encode('latin1','replace')
            if a[1]: s.wb(a[0],b[:a[1]-1]+b'\0')
            return len(b)
        h[0x4211c9a4]=snp
        def spr(s,a): s._va=2; b=k.fmt(s.cstr(a[1]),a[2:6]).encode('latin1'); s.wb(a[0],b+b'\0'); return len(b)
        h[0x4211ca08]=spr
        def ssc(s,a):                                                                             # sscanf: %d %hu %n %[..], width
            t=s.cstr(a[0]); f=s.cstr(a[1]); ptr=lambda i:a[2+i] if i<4 else s.rd(s.cursp+4*(i-4)); i=j=n=p=0
            while i<len(f):
                if f[i]!='%':
                    if t[j:j+1]!=f[i]: break
                    i+=1; j+=1; continue
                m=re.compile(r'%(\d*)(hh|h|l)?(\[\^?\]?[^\]]*\]|[dun])').match(f,i); assert m,f; i=m.end(); w=int(m[1] or 999); c=m[3]; z={'hh':1,'h':2}.get(m[2],4)
                if c=='n': s.wr(ptr(p),j,z); p+=1; continue
                x=re.compile(r'\s*([+-]?\d{1,%d})'%w if c in 'du' else '((?:%s){1,%d})'%(c,w)).match(t,j)
                if not x: return n if n or t[j:] else M
                j=x.end(); s.wr(ptr(p),int(x[1])&(1<<8*z)-1,z) if c in 'du' else s.wb(ptr(p),x[1].encode()+b'\0'); p+=1; n+=1
            return n
        h[0x4211ca5c]=ssc
        def stf(s,a):                                                                             # strtof
            t=s.cstr(a[0]); m=re.match(r'\s*[+-]?(?:0x[0-9a-f]+|inf(?:inity)?|nan|(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)',t,re.I)
            if a[1]: s.wr(a[1],a[0]+(m.end() if m else 0))
            if not m: return 0
            v=float(int(m.group(),16) if 'x' in m.group().lower() else m.group())
            if abs(v)>3.4028235e38 and v-v==0: s.wr(s.ur[0xe7]+8,34); v=math.inf
            return f2b(v)
        h[0x4211caa4]=stf
        for x,n in((0x40383a8c,'stack check'),(0x403839e4,'ESP_ERROR_CHECK'),(0x42112074,'bad_function_call'),(0x42111f8c,'logic_error'),(0x42111fc4,'length_error')): h[x]=die(n)
        h[0x4200a488]=lambda s,a:0 if s.rd(a[0],1) else 1; h[0x4200a5bc]=lambda s,a:s.wr(a[0],1,1)
        h[0x4211a6dc]=ok                                                                          # atexit
        h[0x403841fc]=lambda s,a:s.malloc(8); h[0x40383f84]=lambda s,a:s.malloc(8)
        for x in(0x40384434,0x40384084,0x4038422c): h[x]=lambda s,a:1
        for x in(0x4038436c,0x40384580,0x403845f4,0x4038479c,0x403847e0,0x40384928,0x403865cc,0x403772c4,0x4037722c): h[x]=ok
        h[0x4201a844]=h[0x4201a838]=ok                                                            # hold mutex
        h[0x42111cb4]=h[0x4038a780]=lambda s,a:k.alloc(a[0]); h[0x42111c84]=h[0x4038a7a0]=lambda s,a:k.release(a[0])
        h[0x4038a7ac]=lambda s,a:(lambda p:(s.wb(p,b'\0'*(a[0]*a[1])),p)[1])(k.alloc(a[0]*a[1]))
        def rea(s,a):
            p=k.alloc(a[1])
            if a[0]: s.wb(p,s.rb(a[0],min(a[1],k.size[a[0]]))); k.release(a[0])
            return p
        h[0x4038a78c]=rea
        h[0x4000120c]=lambda s,a:(lambda x,y:(x>y)-(x<y))(s.rb(a[0],a[2]),s.rb(a[1],a[2])) if a[2] else 0
        h[0x40001200]=lambda s,a:(s.wb(a[0],s.rb(a[1],a[2]) if a[2] else b''),a[0])[1]            # memmove
        h[0x400013f8]=lambda s,a:min(len(s.rb(a[0],a[1]).split(b'\0')[0]),a[1])
        h[0x40001344]=lambda s,a:(lambda i:a[0]+i if i>=0 else 0)(s.rb(a[0],a[2]).find(bytes([a[1]&255])) if a[2] else -1)   # memchr
        h[0x400021b4]=lambda s,a:(lambda q:(q&M,q>>32&M))((a[1]<<32|a[0])<<(a[2]&63))
        h[0x400023d0]=lambda s,a:(lambda q:(q&M,q>>32))((a[1]<<32|a[0])>>(a[2]&63))
        h[0x4000123c]=lambda s,a:(lambda x,y:(x>y)-(x<y))(*((s.rb(p,a[2]).split(b'\0')[0]) for p in a[:2]))                     # strncmp
        h[0x40001254]=lambda s,a:(lambda i:a[0]+i if i>=0 else 0)(s.cstr(a[0]).find(s.cstr(a[1])))                            # strstr
        h[0x4000138c]=lambda s,a:(lambda i:a[0]+i if i>=0 else 0)((s.cstr(a[0])+'\0').find(chr(a[1]&255)))                      # strchr
        h[0x40001464]=lambda s,a:(lambda x,y:(lambda q:(q&M,(x-q*y)&M))(abs(x)//abs(y)*(1 if (x<0)==(y<0) else -1)))(sx(a[0],32),sx(a[1],32))   # div
        h[0x40001218]=lambda s,a:(s.wb(a[0],s.cstr(a[1]).encode('latin1')+b'\0'),a[0])[1]                                       # strcpy
        h[0x4211bcbc]=lambda s,a:(s.wb(a[0],b'<time>\0'),6)[1]                                                                 # strftime, log only
        h[0x4000225c]=lambda s,a:(lambda x,y:(lambda q:(q&M,q>>32&M))(int(abs(x)//abs(y))*(1 if (x<0)==(y<0) else -1)&(1<<64)-1))(sx(a[1]<<32|a[0],64),sx(a[3]<<32|a[2],64))
        h[0x40002328]=lambda s,a:f2b(float(sx(a[1]<<32|a[0],64))); h[0x40002358]=lambda s,a:f2b(float(a[1]<<32|a[0]))
        q=lambda v:(v&M,v>>32&M); D=lambda a:p2d(a[0],a[1]); S64=lambda a,i=0:sx(a[i+1]<<32|a[i],64); U64=lambda a,i=0:a[i+1]<<32|a[i]
        h.update({0x400022d4:lambda s,a:int(D(a)),0x400022f8:lambda s,a:int(D(a)),0x400022c8:lambda s,a:q(int(D(a))),0x4000231c:lambda s,a:d2p(float(S64(a))),0x4000234c:lambda s,a:d2p(float(U64(a))),
          0x40002574:lambda s,a:q(U64(a)%U64(a,2)),0x400023f4:lambda s,a:q(int(abs(S64(a))%abs(S64(a,2)))*(-1 if S64(a)<0 else 1)),0x40002424:lambda s,a:q(U64(a)*U64(a,2)),
          0x40002478:lambda s,a:(a[0],a[1]^1<<31),0x400021c0:lambda s,a:q(S64(a)>>(a[2]&63))})                # libgcc in ROM
        def fa(n,sg):
            def f(s,a): o=s.rd(a[0],n); s.wr(a[0],(o+sg*a[1])&(1<<8*n)-1,n); return o
            return f
        h[0x4038a890]=fa(1,1); h[0x4038a978]=fa(4,1); h[0x4038a9c4]=fa(4,-1); h[0x4038a930]=lambda s,a:(s.rd(a[0]),s.wr(a[0],a[1]))[0]
        h[0x4038a7d8]=lambda s,a:(s.rd(a[0],1),s.wr(a[0],a[1]&255,1))[0]                          # atomic_exchange_1
        h[0x4038aa10]=lambda s,a:None; h[0x4038aaf8]=lambda s,a:(s.rd(a[0]),s.rd(a[0]+4))
        h[0x4211bcd4]=lambda s,a:(s.wr(a[0],k.unix&M) or s.wr(a[0]+4,k.unix>>32) if a[0] else None,(k.unix&M,k.unix>>32))[1]
        h[0x40387094]=lambda s,a:k.tasks.append(s.cstr(a[1])) or 1
        # ---- NVS
        def opn(s,a):
            if a[1]==0 and s.cstr(a[0]) not in k.nvs: return 0x1102
            k.nvs.setdefault(s.cstr(a[0]),{}); k.handles.append(s.cstr(a[0])); s.wr(a[2],len(k.handles)); return 0
        sp=lambda a:k.nvs[k.handles[a[0]-1]]
        h[0x420a2a6c]=opn; h[0x420a2bfc]=ok; h[0x420a2a84]=lambda s,a:0 if sp(a).pop(s.cstr(a[1]),None) else 0x1102
        def st(t,f): 
            def g(s,a): n=s.cstr(a[1]); assert len(n)<16,n; sp(a)[n]=(t,f(s,a)); return 0
            return g
        def ge(t,n):
            def g(s,a):
                v=sp(a).get(s.cstr(a[1]))
                if v is None or v[0]!=t: return 0x1102
                s.wb(a[2],(v[1]&(1<<8*n)-1).to_bytes(n,'little')); return 0
            return g
        for t,n,w,r in(('i8',1,0x420a2ab4,0x420a2c8c),('u8',1,0x420a2aec,0x420a2cc0),('i32',4,0x420a2b5c,0x420a2d5c),('u32',4,0x420a2b90,0x420a2d90)):
            h[w]=st(t,lambda s,a,n=n,t=t:sx(a[2]&(1<<8*n)-1,8*n) if t[0]=='i' else a[2]&(1<<8*n)-1); h[r]=ge(t,n)
        h[0x420a2bc4]=st('i64',lambda s,a:sx(a[3]<<32|a[2],64)); h[0x420a2dc4]=ge('i64',8)
        h[0x420a2cf4]=ge('i16',2); h[0x420a2d28]=ge('u16',2); h[0x420a2df8]=ge('u64',8)
        sstr=st('str',lambda s,a:s.cstr(a[2])); h[0x420a2c28]=lambda s,a:0x110e if len(s.cstr(a[2]))>=4000 else sstr(s,a)      # limit checked in 420a334c
        h[0x420a2c58]=st('blob',lambda s,a:s.rb(a[2],a[3]).hex())
        def gets(t,enc):
            def g(s,a):
                v=sp(a).get(s.cstr(a[1]))
                if v is None or v[0]!=t: return 0x1102
                b=enc(v[1])
                if a[2]:
                    if s.rd(a[3])<len(b): return 0x110c
                    s.wb(a[2],b)
                s.wr(a[3],len(b)); return 0
            return g
        h[0x420a2e2c]=gets('str',lambda v:v.encode('latin1')+b'\0'); h[0x420a2e40]=gets('blob',bytes.fromhex)
        # ---- HTTP server
        def reg(s,a):
            u,m,f,c,ws,ctl=struct.unpack('<IIIIBB',s.rb(a[1],18)); k.routes[(s.cstr(u),{1:'GET',3:'POST'}.get(m,m),bool(ws))]=(f,c); return 0
        h[0x420c31b4]=reg; h[0x420c15d8]=lambda s,a:s.wr(a[0],0x3fcaff00) or 0
        def hdr(s,a):
            v=k.req['h'].get(s.cstr(a[1]).lower())
            if v is None: return 0x105
            s.wb(a[2],v.encode()[:a[3]-1]+b'\0'); return 0 if len(v)<a[3] else 0x8004
        h[0x420c2318]=hdr
        def cook(s,a):
            v=dict(x.strip().split('=',1) for x in k.req['h'].get('cookie','').split(';') if '=' in x).get(s.cstr(a[1]))
            if v is None: return 0x105
            if len(v)>=s.rd(a[3]): return 0x8004
            s.wb(a[2],v.encode()+b'\0'); s.wr(a[3],len(v)); return 0
        h[0x420c253c]=cook
        def recv(s,a): b=k.req['b'][:a[2]]; k.req['b']=k.req['b'][a[2]:]; s.wb(a[1],b); return len(b)
        h[0x420c3080]=recv
        h[0x420c2cbc]=lambda s,a:k.res.__setitem__('status',s.cstr(a[1])) or 0
        h[0x420c2d08]=lambda s,a:k.res['h'].append(('Content-Type',s.cstr(a[1]))) or 0
        h[0x420c2c44]=lambda s,a:k.res['h'].append((s.cstr(a[1]),s.cstr(a[2]))) or 0
        h[0x420c2d54]=lambda s,a:k.res.__setitem__('body',(s.cstr(a[1]).encode('latin1') if a[2]==M else s.rb(a[1],a[2])) if a[1] else b'') or 0
        h[0x420c2eb8]=lambda s,a:(k.res.update(status=ERR.get(a[1],f'err {a[1]}'),err=True,body=s.cstr(a[2]).encode('latin1') if a[2] else None),0)[1]
        def rnd(s,a):
            for i in range(a[1]): k.rnd+=1; s.wr(a[0]+i,k.rnd*37&255,1)
        h[0x42006864]=rnd
        sha=k.sha={}
        h[0x420d2e30]=h[0x42128464]=ok; h[0x420d2e58]=lambda s,a:sha.__setitem__(a[0],hashlib.sha256()) or 0
        h[0x420d2e78]=lambda s,a:sha[a[0]].update(s.rb(a[1],a[2])) or 0; h[0x420d2f80]=lambda s,a:s.wb(a[1],sha[a[0]].digest()) or 0
        # ---- MQTT, Wi-Fi, BLE, display, tasks
        h[0x42048ecc]=lambda s,a:k.alloc(8)
        for x in(0x42048d90,0x42048e68,0x4204928c,0x42048c40,0x42048d08,0x42013284,0x4203b35c,0x4203aff0,0x4203b0d0,0x42013208): h[x]=ok
        h[0x4204912c]=lambda s,a:(k.pub.append((s.cstr(a[1]),(s.rb(a[2],a[3]) if sx(a[3],32)>0 else s.rb(a[2],s._len(a[2])) if a[2] else b'').decode('utf-8','replace'),a[4],a[5])),1)[1]
        h[0x42049118]=lambda s,a:(k.sub.append((s.cstr(a[1]),a[2])),1)[1]
        h[0x42013228]=lambda s,a:1; h[0x420eda70]=lambda s,a:M

        h[0x42005e3c]=lambda s,a:0x3c16a5ed
        s.call(0x42011e30)
        def setstr(p,t): b=t.encode(); q=k.alloc(len(b)+1); s.wb(q,b+b'\0'); s.wr(p,q); s.wr(p+4,len(b)); s.wr(p+8,len(b))
        setstr(IDS,':'.join(MAC[i:i+2] for i in range(0,12,2))); setstr(IDS+24,MAC)
        s.call(0x42013a9c,PREFS)
        s.call(0x4202d93c,WEB)
        s.wr(MQTT+4,k.alloc(8)); s.wr(MQTT+0x99,1,1)                                              # connected
        s.wr(WEB+0x20,HOLD); s.wr(HOLD+8,SCHED); s.wr(SCHED+0x48,HOLD); s.wr(SCHED+0x44,APP); s.call(0x42026420,SCHED); s.call(0x4201a858,HOLD); s.call(0x4201b7b0,HAMQTT)
        k.heap0=s.heap
    def alloc(k,n):                                                                               # exact-size free lists; the heap stays below the scratch area
        n=(n+23)&~15; l=k.free.get(n); p=l.pop() if l else k.s.heap
        if not l and p==k.s.heap: k.s.heap+=n; assert k.s.heap<0x3fcd0000,'heap full'
        k.size[p]=n; return p
    def release(k,p):
        if p in k.size: k.free.setdefault(k.size.pop(p),[]).append(p)
    def fmt(k,f,regs):                                                                            # adds %.*f to the simulator's printf
        s=k.s
        if '%.*f' in f:
            vals=list(regs)+[s.rd(s.cursp+4*i) for i in range(4)]; i=1
            if (i+s._va)%2: i+=1
            return f.replace('%.*f','%.*f')%(vals[0],p2d(vals[i],vals[i+1]))
        return s.printf(f,regs,s.cursp)
    def cpp(k,t):
        b=t.encode('latin1'); p=k.alloc(24); q=k.alloc(len(b)+1) if len(b)>15 else p+8; k.s.wb(q,b+b'\0'); k.s.wr(p,q); k.s.wr(p+4,len(b))
        if len(b)>15: k.s.wr(p+8,len(b))
        return p
    def tz(k,t):                                                                                  # what the original does with a new time zone
        k.s.call(0x4211a5a0,*(k.cs(x) for x in('TZ',t)),1); k.s.call(0x4211c274)
    def local(k,u): p=k.alloc(8); q=k.alloc(36); k.s.wr(p,u&M); k.s.wr(p+4,u>>32); k.s.call(0x4211ac28,p,q); return [sx(k.s.rd(q+4*i),32) for i in range(9)]
    def cs(k,t): b=t.encode('latin1')+b'\0'; p=k.alloc(len(b)); k.s.wb(p,b); return p
    def snap(k): return bytes(k.s.ram),k.s.heap,k.s.now,k.unix,json.dumps(k.nvs),dict(k.size),{n:list(l) for n,l in k.free.items()}
    def restore(k,x): k.s.ram[:]=x[0]; k.s.heap,k.s.now,k.unix=x[1:4]; k.nvs.clear(); k.nvs.update({a:{c:tuple(d) for c,d in b.items()} for a,b in json.loads(x[4]).items()}); k.size=dict(x[5]); k.free={n:list(l) for n,l in x[6].items()}; k.log.clear(); k.pub.clear(); k.sub.clear()
    # ---- settings
    def items(k):
        s=k.s; v,e=s.rd(PREFS+0xc),s.rd(PREFS+0x10); return [s.rd(p) for p in range(v,e,4)]
    def layout(k):                                                                                # {storage key: (type, address of the value)}
        s=k.s; it={s.cstr(s.rd(p+0xc)):p for p in k.items()}
        vt={s.rd(it[n]):t for n,t in(('sleepDisable','bool'),('HaStatePeriod','u8'),('mqttPort','i32'),('chLimit','float'),('chMode','str'))}
        return {n:(vt[s.rd(p)],p+{'bool':0x15,'u8':0x15,'i32':0x18,'float':0x18,'str':0x2c}[vt[s.rd(p)]]) for n,p in it.items()}
    def read(k,t,p):
        s=k.s
        if t=='bool': return bool(s.rd(p,1))
        if t=='u8': return s.rd(p,1)
        if t=='i32': return sx(s.rd(p),32)
        if t=='float': v=s.rf(p); return float('%.7g'%v) if v==v else None
        return s.rb(s.rd(p),s.rd(p+4)).decode('latin1')
    def vals(k):
        if not hasattr(k,'lay'): k.lay=k.layout()
        return {n:k.read(*x) for n,x in k.lay.items()}
    def val(k,n): k.vals(); return k.read(*k.lay[n])
    def dirty(k): return [k.s.cstr(k.s.rd(p+0xc)) for p in k.items() if k.s.rd(p+5,1)]
    def save(k): k.s.call(0x42013734,PREFS)
    # ---- interfaces
    def http(k,method,url,body=None,headers=None,ctype='application/json'):
        s=k.s; f,c=k.routes[(url,method,False)]; b=body if isinstance(body,bytes) else b'' if body is None else body.encode('latin1') if isinstance(body,str) else json.dumps(body).encode()
        hd={a.lower():v for a,v in(headers or {}).items()}
        if ctype and 'content-type' not in hd and method=='POST': hd['content-type']=ctype
        k.req={'h':hd,'b':b}; k.res={'status':'200 OK','h':[],'body':None}
        r=k.alloc(0x240); s.wb(r,b'\0'*0x240); s.wr(r+0x20c,len(b)); s.wr(r+0x214,c); s.wb(r+8,url.encode()+b'\0')
        s.call(f,r); x=k.res; return x['status'],x['h'],x['body']
    def get(k,url): return json.loads(k.http('GET',url)[2])
    def mqtt(k,sub,payload): 
        s=k.s; t='diyless_thermostat_'+MAC+'/cmnd/things/thermostat/properties'+sub; b=payload.encode('latin1'); p=k.alloc(len(b)+1); s.wb(p,b+b'\0'); q=k.cpp(t); s.call(0x4201e19c,HAMQTT,s.rd(q),p,len(b))
    def ws(k,m): k.s.call(0x4202e290,WEB,k.cpp(m))
    def mqttloop(k): k.s.call(0x4201de5c,HAMQTT,1)
    def schedule(k): k.s.call(0x42026bc4,SCHED)
    def hold(k): k.s.call(0x4201aadc,HOLD)
if __name__=='__main__':
    k=If(); print(len(k.items()),'settings;',len(k.routes),'routes;',k.s.count,'instructions'); print(k.log[-3:])
