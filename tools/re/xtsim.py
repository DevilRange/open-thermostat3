#!/usr/bin/env python3
"""ESP32-S3 (Xtensa LX7) interpreter for running whole modules of a firmware image, not just single functions.

Compared with xtemu.py: the image's initialised data is loaded into writable RAM, .bss is zero, zero-overhead loops, windowed and
call0 calls, integer/boolean/FPU instructions with single rounding (madd.s), Python hooks for library functions, ROM soft-float, a
virtual clock and a small heap.

    from xtsim import Sim, f2b, b2f
    s = Sim(open('reference/firmware/3.0.0-stock.bin','rb').read())
    s.call(0x42022524, obj, f2b(20.0), f2b(19.0))      # -> 32-bit int
    s.hooks[0x42013188] = lambda s,a: 0                # a = argument registers (a[0] first argument); return int, (lo,hi) or None
    s.now += 1000                                      # milliseconds, read by the hooked clock
An unknown instruction raises with its address: add it here with care.   Self-test: python3 -I tools/re/xtsim.py
"""
import struct, math, re, sys
M=0xffffffff
def sx(v,n): return v-(1<<n) if v>>(n-1)&1 else v
def b2f(b): return struct.unpack('<f',struct.pack('<I',b&M))[0]
def f32(x):
    if x!=x or x in(math.inf,-math.inf): return x
    try: return struct.unpack('<f',struct.pack('<f',x))[0]
    except OverflowError: return math.copysign(math.inf,x)
def f2b(f): return 0x7fc00000 if f!=f else struct.unpack('<I',struct.pack('<f',f32(f)))[0]
def d2p(d):
    v=struct.unpack('<Q',struct.pack('<d',d))[0]; return (v&M,v>>32)
def p2d(lo,hi): return struct.unpack('<d',struct.pack('<Q',(hi&M)<<32|lo&M))[0]
def fmadd(c,a,b):                       # c + a*b with one rounding to single
    p=a*b                               # exact in double
    s=c+p
    if s!=s or math.isinf(s) or p==0 or c==0: return f32(s)
    bb=s-c; e=(c-(s-bb))+(p-bb)          # two-sum error
    if e and not struct.unpack('<Q',struct.pack('<d',s))[0]&1: s=math.nextafter(s,math.inf if e>0 else -math.inf)   # to odd
    return f32(s)
def toint(v,lo,hi,nan):
    if v!=v: return nan
    if math.isinf(v): return hi if v>0 else lo
    return max(lo,min(hi,math.trunc(v)))
B4C=(-1,1,2,3,4,5,6,7,8,10,12,16,32,64,128,256); B4CU=(32768,65536)+B4C[2:]
class Sim:
    RAM=0x3fc88000; RAMEND=0x3fcf4000
    def __init__(s,fw):
        s.fw=fw; s.rom=[]; off=24; s.ram=bytearray(s.RAMEND-s.RAM)
        for _ in range(fw[1]):
            va,ln=struct.unpack_from('<II',fw,off); off+=8
            if s.RAM<=va<s.RAMEND: s.ram[va-s.RAM:va-s.RAM+ln]=fw[off:off+ln]
            else: s.rom.append((va,va+ln,off-va))
            off+=ln
        s.limit=20000000; s.now=0; s.f=[0.0]*16; s.b=0; s.sar=0; s.hooks={}; s.code={}; s.count=0; s.trace=False; s.log=[]
        s.heap=0x3fcc0000; s.sp=0x3fcf3f00; s.R=0x3fcd0000              # heap 64 KB, scratch from R (96 KB), stack at the top
        s._std()
    # ---- memory
    def rb(s,a,n):
        if s.RAM<=a<s.RAMEND: return bytes(s.ram[a-s.RAM:a-s.RAM+n])
        for v,e,o in s.rom:
            if v<=a<e: return s.fw[a+o:a+o+n]
        raise Exception(f'bad read {a:#x}')
    def rd(s,a,n=4):
        o=a-s.RAM
        if 0<=o<len(s.ram): return int.from_bytes(s.ram[o:o+n],'little')
        return int.from_bytes(s.rb(a,n),'little')
    def wr(s,a,v,n=4):
        o=a-s.RAM
        if not 0<=o<len(s.ram): raise Exception(f'bad write {a:#x}')
        if a%n: raise Exception(f'unaligned write {a:#x}')
        s.ram[o:o+n]=(v&((1<<8*n)-1)).to_bytes(n,'little')
    def wb(s,a,b): s.ram[a-s.RAM:a-s.RAM+len(b)]=b
    def cstr(s,a):
        r=b''
        while (c:=s.rb(a,1))!=b'\0': r+=c; a+=1
        return r.decode('latin1')
    def rf(s,a): return b2f(s.rd(a))
    def wf(s,a,v): s.wr(a,f2b(v))
    def malloc(s,n): r=s.heap; s.heap+=(n+7)&~7; return r
    # ---- library
    def _std(s):
        h=s.hooks
        def memset(s,a): s.wb(a[0],bytes([a[1]&255])*a[2]); return a[0]
        def memcpy(s,a): s.wb(a[0],s.rb(a[1],a[2]) if a[2] else b''); return a[0]
        def strncpy(s,a): b=s.cstr(a[1]).encode('latin1')[:a[2]]; s.wb(a[0],b.ljust(a[2],b'\0')); return a[0]
        def strcmp(s,a): x,y=s.cstr(a[0]),s.cstr(a[1]); return (x>y)-(x<y)
        d=lambda a,i=0: p2d(a[i],a[i+1])
        cmp=lambda op: lambda s,a: op(d(a),d(a,2))
        h.update({0x400011e8:memset,0x400011f4:memcpy,0x40001224:strncpy,0x40001230:strcmp,0x40001248:lambda s,a:len(s.cstr(a[0])),
          0x40002184:lambda s,a:d2p(d(a)+d(a,2)),0x400024fc:lambda s,a:d2p(d(a)-d(a,2)),0x40002418:lambda s,a:d2p(d(a)*d(a,2)),
          0x40002250:lambda s,a:d2p(d(a)/d(a,2)),0x400022a4:lambda s,a:d2p(b2f(a[0])),0x4000252c:lambda s,a:f2b(d(a)),
          0x40002334:lambda s,a:d2p(float(sx(a[0],32))),0x40002364:lambda s,a:d2p(float(a[0])),
          0x40002274:lambda s,a:f2b(b2f(a[0])/b2f(a[1])) if b2f(a[1]) else 0x7fc00000 if b2f(a[0])==0 or b2f(a[0])!=b2f(a[0]) else f2b(math.copysign(math.inf,b2f(a[0]))),
          0x400023a0:cmp(lambda x,y:1 if x>y else 0),0x400023dc:cmp(lambda x,y:-1 if x<y else 0),
          0x40002388:cmp(lambda x,y:0 if x>=y else -1),0x400023b8:cmp(lambda x,y:0 if x<=y else 1),
          0x4000228c:cmp(lambda x,y:0 if x==y else 1),0x4000246c:cmp(lambda x,y:0 if x==y else 1),
          0x4000258c:cmp(lambda x,y:1 if x!=x or y!=y else 0),
          0x40002544:lambda s,a:(lambda q:(q&M,q>>32))((a[1]<<32|a[0])//(a[3]<<32|a[2]))})
    def printf(s,fmt,regs,sp):          # varargs: remaining registers a2..a7, then the stack; doubles are 8-aligned
        it=[0]; vals=list(regs)
        def word():
            i=it[0]; it[0]+=1
            return vals[i] if i<len(vals) else s.rd(sp+4*(i-len(vals)))
        def rep(m):
            c=m.group(2)
            if c=='%': return '%'
            if c in 'fge':
                if (it[0]+s._va)%2: it[0]+=1
                lo=word(); return (m.group(1)+c)%p2d(lo,word())
            if m.group(0).endswith('llu') or 'll' in m.group(0):
                if (it[0]+s._va)%2: it[0]+=1
                lo=word(); return str(word()<<32|lo)
            v=word()
            if c=='s': return s.cstr(v) if v else '(null)'
            if c=='c': return chr(v&255)
            if c in 'di': v=sx(v,32); c='d'
            return (m.group(1)+c)%v
        return re.sub(r'(%[-+ 0#]*\d*(?:\.\d+)?)(?:ll|l|h|z)?([a-zA-Z%])',rep,fmt)
    # ---- execution
    def call(s,pc,*args,sp=None):
        a=[0]*16; a[1]=sp or s.sp
        for i,x in enumerate(args[:6]): a[2+i]=x&M
        for i,x in enumerate(args[6:]): s.wr(a[1]+4*i,x)
        return s._enter(pc,a)
    def _enter(s,pc,a):
        h=s.hooks.get(pc)
        if h is not None:
            s.cursp=a[1]
            r=h(s,a[2:8]) if callable(h) else h
            if isinstance(r,tuple): a[2]=r[0]&M; a[3]=r[1]&M
            elif r is not None: a[2]=int(r)&M
            return a[2]
        s.run(pc,a); return a[2]
    def run(s,pc,a):
        code=s.code; lend=lbeg=lcnt=0; n0=0
        while True:
            ins=code.get(pc)
            if ins is None:
                ins=code[pc]=s.decode(pc)
            n0+=1
            if n0>s.limit: raise Exception(f'runaway at {pc:#x}')
            if s.trace: print(f'{pc:#x}',[hex(x) for x in a[:16]])
            ln,fn=ins
            r=fn(a) if fn else None
            if r is None:
                pc+=ln
                if pc==lend and lcnt: lcnt-=1; pc=lbeg
            elif r.__class__ is int: pc=r
            elif r.__class__ is tuple:
                if r[0]=='loop':
                    _,cnt,end,skip=r
                    lbeg=pc+3; lend=end; lcnt=cnt-1 if not skip else 0
                    pc=end if skip else pc+3
                elif r[0]=='call': s._call(r[1],r[2],a,pc+ln); pc+=ln
                    # a call as the last instruction of a loop body is not allowed by the architecture
                else: s.count+=n0; return
    def _call(s,tgt,n,a,ret):
        n*=4
        c=[0]*16; c[0]=ret; c[1]=a[1]; k=16-n-2
        if n==0: raise Exception('call0')
        c[2:2+k]=a[n+2:16]
        s._enter(tgt,c)
        a[n+2:16]=c[2:2+k] if n<8 else c[2:2+k]
    def decode(s,pc):
        w=int.from_bytes(s.rb(pc,3).ljust(3,b'\0'),'little'); o=w&15; t=w>>4&15; S=w>>8&15; r=w>>12&15; o1=w>>16&15; o2=w>>20&15; i8=w>>16&255
        ln=2 if o>=8 else 3; f=s.f
        def bad(): raise Exception(f'unknown instruction {w:06x} at {pc:#x}')
        def I(fn): return (ln,fn)
        if o==0:
            if o1==0:
                if o2==0:
                    if r==0:
                        m,n=t>>2,t&3
                        if m==2: return I((lambda a:('ret',))) if n<2 else I(lambda a:a[S])
                        if m==3: return I(lambda a:('call',a[S],n))
                    if r in(2,): return I(None)
                    if r==1: return I(lambda a:a.__setitem__(t,a[S]))
                    if r==6: return I(lambda a:a.__setitem__(t,0))      # rsil
                    bad()
                if o2==4:
                    if r==0: return I(lambda a:setattr(s,'sar',a[S]&31))
                    if r==1: return I(lambda a:setattr(s,'sar',32-(a[S]&31)))
                    if r==2: return I(lambda a:setattr(s,'sar',(a[S]&3)*8))
                    if r==4: v=S|(t&1)<<4; return I(lambda a:setattr(s,'sar',v))
                    if r==14: return I(lambda a:a.__setitem__(t,(32-((a[S]^M) if a[S]>>31 else a[S]).bit_length())-1))
                    if r==15: return I(lambda a:a.__setitem__(t,32-a[S].bit_length()))
                    bad()
                if o2==6:
                    if S==0: return I(lambda a:a.__setitem__(r,-a[t]&M))
                    if S==1: return I(lambda a:a.__setitem__(r,abs(sx(a[t],32))&M))
                    bad()
                g={1:lambda x,y:x&y,2:lambda x,y:x|y,3:lambda x,y:x^y,8:lambda x,y:x+y,9:lambda x,y:2*x+y,10:lambda x,y:4*x+y,11:lambda x,y:8*x+y,
                   12:lambda x,y:x-y,13:lambda x,y:2*x-y,14:lambda x,y:4*x-y,15:lambda x,y:8*x-y}.get(o2) or bad()
                return I(lambda a:a.__setitem__(r,g(a[S],a[t])&M))
            if o1==1:
                if o2<2: n=32-(t|(o2&1)<<4); return I(lambda a:a.__setitem__(r,a[S]<<n&M))
                if o2<4: n=S|(o2&1)<<4; return I(lambda a:a.__setitem__(r,sx(a[t],32)>>n&M))
                if o2==4: return I(lambda a:a.__setitem__(r,a[t]>>S))
                if o2==8: return I(lambda a:a.__setitem__(r,(a[S]<<32|a[t])>>s.sar&M))
                if o2==9: return I(lambda a:a.__setitem__(r,a[t]>>s.sar))
                if o2==10: return I(lambda a:a.__setitem__(r,a[S]<<(32-s.sar)&M))
                if o2==11: return I(lambda a:a.__setitem__(r,sx(a[t],32)>>s.sar&M))
                if o2==12: return I(lambda a:a.__setitem__(r,(a[S]&0xffff)*(a[t]&0xffff)))
                if o2==13: return I(lambda a:a.__setitem__(r,sx(a[S]&0xffff,16)*sx(a[t]&0xffff,16)&M))
                bad()
            if o1==2:
                if o2==6: return I(lambda a:a.__setitem__(r,int(a[S]<a[t])))                      # saltu
                if o2==7: return I(lambda a:a.__setitem__(r,int(sx(a[S],32)<sx(a[t],32))))        # salt
                if o2==8: return I(lambda a:a.__setitem__(r,a[S]*a[t]&M))
                if o2==10: return I(lambda a:a.__setitem__(r,a[S]*a[t]>>32))
                if o2==11: return I(lambda a:a.__setitem__(r,sx(a[S],32)*sx(a[t],32)>>32&M))
                if o2==12: return I(lambda a:a.__setitem__(r,a[S]//a[t]))
                if o2==14: return I(lambda a:a.__setitem__(r,a[S]%a[t]))
                if o2 in(13,15):
                    def q(a):
                        x,y=sx(a[S],32),sx(a[t],32); d=abs(x)//abs(y); d=-d if (x<0)!=(y<0) else d
                        a[r]=(d if o2==13 else x-d*y)&M
                    return I(q)
                bad()
            if o1==3:
                if o2==0: return I(lambda a:a.__setitem__(t,0))                                    # rsr
                if o2==1: return I(None)                                                           # wsr
                if o2==2: return I(lambda a:a.__setitem__(r,sx(a[S]&((1<<t+8)-1),t+8)&M))
                if o2==3: hi=(1<<t+7)-1; return I(lambda a:a.__setitem__(r,max(-hi-1,min(hi,sx(a[S],32)))&M))
                if o2 in(4,5): g=min if o2==4 else max; return I(lambda a:a.__setitem__(r,g(sx(a[S],32),sx(a[t],32))&M))
                if o2 in(6,7): g=min if o2==6 else max; return I(lambda a:a.__setitem__(r,g(a[S],a[t])))
                if 8<=o2<12:
                    c={8:lambda v:v==0,9:lambda v:v!=0,10:lambda v:v>>31,11:lambda v:not v>>31}[o2]
                    return I(lambda a:a.__setitem__(r,a[S]) if c(a[t]) else None)
                if o2 in(12,13): return I(lambda a:a.__setitem__(r,a[S]) if (s.b>>t&1)==(o2==13) else None)
                return I(None) if o2==15 else bad()
            if o1 in(4,5): sh=S|(o1&1)<<4; m=(1<<o2+1)-1; return I(lambda a:a.__setitem__(r,a[t]>>sh&m))
            if o1==8:
                if o2==0: return I(lambda a:f.__setitem__(r,b2f(s.rd(a[S]+a[t]&M))))
                if o2==4: return I(lambda a:s.wr(a[S]+a[t]&M,f2b(f[r])))
                bad()
            if o1==10:
                P=lambda fn:I(lambda a:f.__setitem__(r,fn()))
                if o2==0: return P(lambda:f32(f[S]+f[t]))
                if o2==1: return P(lambda:f32(f[S]-f[t]))
                if o2==2: return P(lambda:f32(f[S]*f[t]))
                if o2==4: return P(lambda:fmadd(f[r],f[S],f[t]))
                if o2==5: return P(lambda:fmadd(f[r],-f[S],f[t]))
                k=1<<t
                if o2==9: return I(lambda a:a.__setitem__(r,toint(f[S]*k,-1<<31,(1<<31)-1,(1<<31)-1)&M))
                if o2==14: return I(lambda a:a.__setitem__(r,toint(f[S]*k,-1<<31,M,M)&M))
                if o2==8: return I(lambda a:a.__setitem__(r,toint(round(f[S]*k),-1<<31,(1<<31)-1,(1<<31)-1)&M))
                if o2==10: return I(lambda a:a.__setitem__(r,math.floor(f[S]*k)&M))
                if o2==11: return I(lambda a:a.__setitem__(r,math.ceil(f[S]*k)&M))
                if o2==12: return I(lambda a:f.__setitem__(r,f32(sx(a[S],32)/k)))
                if o2==13: return I(lambda a:f.__setitem__(r,f32(a[S]/k)))
                if o2==15:
                    if t==0: return P(lambda:f[S])
                    if t==1: return P(lambda:abs(f[S]))
                    if t==4: return I(lambda a:a.__setitem__(r,f2b(f[S])))
                    if t==5: return I(lambda a:f.__setitem__(r,b2f(a[S])))
                    if t==6: return P(lambda:-f[S])
                bad()
            if o1==11:
                if 1<=o2<=7:
                    def c(a):
                        x,y=f[S],f[t]; u=x!=x or y!=y
                        v=(u,u,x==y,x==y,x<y,x<y,x<=y,x<=y)[o2]
                        if u: v=o2&1
                        s.b=s.b&~(1<<r)|bool(v)<<r
                    return I(c)
                if 8<=o2<12:
                    c={8:lambda v:v==0,9:lambda v:v!=0,10:lambda v:v>>31,11:lambda v:not v>>31}[o2]
                    return I(lambda a:f.__setitem__(r,f[S]) if c(a[t]) else None)
                if o2 in(12,13): return I(lambda a:f.__setitem__(r,f[S]) if (s.b>>t&1)==(o2==13) else None)
            bad()
        if o==1: ad=((pc+3)&~3)+((0xffff0000|w>>8)<<2)-(1<<34)&M; return I(lambda a:a.__setitem__(t,s.rd(ad)))
        if o==2:
            if r==0: return I(lambda a:a.__setitem__(t,s.rd(a[S]+i8,1)))
            if r==1: return I(lambda a:a.__setitem__(t,s.rd(a[S]+i8*2,2)))
            if r in(2,11): return I(lambda a:a.__setitem__(t,s.rd(a[S]+i8*4)))
            if r==4: return I(lambda a:s.wr(a[S]+i8,a[t],1))
            if r==5: return I(lambda a:s.wr(a[S]+i8*2,a[t],2))
            if r in(6,15): return I(lambda a:s.wr(a[S]+i8*4,a[t]))
            if r==7: return I(None)
            if r==9: return I(lambda a:a.__setitem__(t,sx(s.rd(a[S]+i8*2,2),16)&M))
            if r==10: v=sx(S<<8|i8,12)&M; return I(lambda a:a.__setitem__(t,v))
            if r==12: v=sx(i8,8); return I(lambda a:a.__setitem__(t,a[S]+v&M))
            if r==13: v=sx(i8,8)<<8; return I(lambda a:a.__setitem__(t,a[S]+v&M))
            bad()
        if o==3:
            if r==0: return I(lambda a:f.__setitem__(t,b2f(s.rd(a[S]+i8*4))))
            if r==4: return I(lambda a:s.wr(a[S]+i8*4,f2b(f[t])))
            if r==8: return I(lambda a:(f.__setitem__(t,b2f(s.rd(a[S]))),a.__setitem__(S,a[S]+i8*4))and None)
            if r==12: return I(lambda a:(s.wr(a[S],f2b(f[t])),a.__setitem__(S,a[S]+i8*4))and None)
            bad()
        if o==5: tg=(pc&~3)+(sx(w>>6,18)<<2)+4; n=t&3; return I(lambda a:('call',tg,n))
        if o==6:
            n=t&3; m=t>>2
            if n==0: tg=pc+4+sx(w>>6,18); return I(lambda a:tg)
            if n==1:
                tg=pc+4+sx(w>>12,12); c=(lambda v:v==0,lambda v:v!=0,lambda v:v>>31,lambda v:not v>>31)[m]
                return I(lambda a:tg if c(a[S]) else None)
            tg=pc+4+sx(i8,8)
            if n==2:
                k=B4C[r]; c=(lambda v:v==k,lambda v:v!=k,lambda v:v<k,lambda v:v>=k)[m]
                return I(lambda a:tg if c(sx(a[S],32)) else None)
            if m==0: k=(w>>12)*8; return I(lambda a:a.__setitem__(1,a[1]-k))
            if m==1:
                if r<2: return I(lambda a:tg if (s.b>>S&1)==r else None)
                e=pc+4+i8
                if r==8: return I(lambda a:('loop',a[S] or 1<<32,e,False))
                if r==9: return I(lambda a:('loop',a[S],e,a[S]==0))
                if r==10: return I(lambda a:('loop',a[S],e,sx(a[S],32)<=0))
                bad()
            k=B4CU[r]; return I((lambda a:tg if a[S]<k else None) if m==2 else (lambda a:tg if a[S]>=k else None))
        if o==7:
            tg=pc+4+sx(i8,8); X=lambda v:sx(v,32); bi=t|(r&1)<<4
            c={0:lambda x,y:not x&y,1:lambda x,y:x==y,2:lambda x,y:X(x)<X(y),3:lambda x,y:x<y,4:lambda x,y:x&y==y,5:lambda x,y:not x>>(y&31)&1,
               6:lambda x,y:not x>>bi&1,7:lambda x,y:not x>>bi&1,8:lambda x,y:x&y,9:lambda x,y:x!=y,10:lambda x,y:X(x)>=X(y),11:lambda x,y:x>=y,
               12:lambda x,y:x&y!=y,13:lambda x,y:x>>(y&31)&1,14:lambda x,y:x>>bi&1,15:lambda x,y:x>>bi&1}[r]
            return I(lambda a:tg if c(a[S],a[t]) else None)
        if o==8: return I(lambda a:a.__setitem__(t,s.rd(a[S]+r*4)))
        if o==9: return I(lambda a:s.wr(a[S]+r*4,a[t]))
        if o==10: return I(lambda a:a.__setitem__(r,a[S]+a[t]&M))
        if o==11: k=t or -1; return I(lambda a:a.__setitem__(r,a[S]+k&M))
        if o==12:
            if t&8:
                tg=pc+4+((t&3)<<4|r); z=not t&4
                return I(lambda a:tg if (a[S]==0)==z else None)
            v=(t&7)<<4|r; v=(v-128 if v>=96 else v)&M; return I(lambda a:a.__setitem__(S,v))
        if o==13:
            if r==0: return I(lambda a:a.__setitem__(t,a[S]))
            if r==15:
                if t<2: return I(lambda a:('ret',))
                if t==3: return I(None)
        bad()
if __name__=='__main__':
    import os
    H=os.path.dirname(os.path.abspath(__file__)); s=Sim(open(os.path.join(H,'../../reference/firmware/3.0.0-stock.bin'),'rb').read())
    assert s.call(0x4211fc4c,f2b(2.5))==3 and sx(s.call(0x4211fc4c,f2b(-2.5)),32)==-3,'lroundf'
    assert s.call(0x42124124,0x80000001)==0 and s.call(0x42124124,7)==1,'parity (loop, shifts)'
    assert b2f(s.call(0x42124150,0xff80))==-0.5,'f8.8'
    p=s.R; s.wf(p,20.0); s.wf(p+4,0.0); s.wf(p+12,30.0); s.call(0x4202250c,p,10,80); assert (s.rd(p+8,1),s.rd(p+9,1))==(10,80),'bounds setter'
    assert f32(16777217.0)==16777216.0 and fmadd(1.0,2.0**-24,1.0)==1.0 and fmadd(1.0,2.0**-24,1+2.0**-23)==1+2.0**-23,'madd rounding'
    print('xtsim ok:',s.count,'instructions')
