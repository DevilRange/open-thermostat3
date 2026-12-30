#!/usr/bin/env python3
"""Runs single functions of an ESP32-S3 firmware image on a PC (Xtensa interpreter, no dependencies).

    from xtemu import Emu, f2b, b2f
    e = Emu(open('reference/firmware/3.0.0-stock.bin','rb').read())
    e.wr(e.R+0x100, f2b(21.5), 4)              # e.R is the start of 128 KB of scratch RAM, zeroed
    r = e.call(0x42022524, obj, f2b(x), ...)   # arguments and result are 32-bit ints; floats as bits
    e.stubs[0x42001234] = 1                    # calls to this address return 1 instead of running

Only the instructions met so far are implemented; an unknown one raises an exception with its address. Add it, with a test,
rather than working around it. Real RAM contents (globals, vtables set up at boot) are not there: prepare what a function needs.
"""
import struct, math
def sx(v,n): return v-(1<<n) if v>>(n-1)&1 else v
M=0xffffffff
f32=lambda x: struct.unpack('<f',struct.pack('<f',x))[0] if math.isfinite(x) and abs(x)<3.4e38 else x
b2f=lambda b: struct.unpack('<f',struct.pack('<I',b&M))[0]
f2b=lambda f: 0x7fc00000 if f!=f else struct.unpack('<I',struct.pack('<f',f))[0]
class Emu:
    def __init__(s,fw):
        s.fw=fw; s.seg=[]; off=24
        for _ in range(s.fw[1]):
            va,ln=struct.unpack_from('<II',s.fw,off); off+=8; s.seg.append((va,off,ln)); off+=ln
        s.ram=bytearray(0x20000); s.R=0x3fcb0000; s.stubs={}; s.f=[0.0]*16; s.b=0
    def rd(s,a,n):
        if s.R<=a<s.R+len(s.ram): return int.from_bytes(s.ram[a-s.R:a-s.R+n],'little')
        for v,o,l in s.seg:
            if v<=a<v+l: return int.from_bytes(s.fw[o+a-v:o+a-v+n],'little')
        raise Exception(f'bad read {a:#x}')
    def wr(s,a,v,n):
        assert s.R<=a and a+n<=s.R+len(s.ram),f'bad write {a:#x}'; assert a%n==0,'unaligned'
        s.ram[a-s.R:a-s.R+n]=(v&((1<<8*n)-1)).to_bytes(n,'little')
    def call(s,pc,*args,sp=None):
        a=[0]*16; a[1]=sp or s.R+len(s.ram)-0x100
        for i,x in enumerate(args): a[2+i]=x&M
        return s.run(pc,a,None)[2]
    def run(s,pc,a,stop):
        f=s.f
        for _ in range(100000):
            if pc==stop: return a
            w=s.rd(pc,3); o=w&15; t=w>>4&15; S_=w>>8&15; r=w>>12&15; o1=w>>16&15; o2=w>>20&15; i8=w>>16&255
            n=pc+(2 if o>=8 else 3); br=None
            def sub(tgt):
                if tgt in s.stubs: a[10]=s.stubs[tgt]; return
                c=[0]*16; c[1]=a[1]; c[2:8]=a[10:16]
                c=s.run(tgt,c,None); a[10:14]=c[2:6]
            if o==6:
                k=w>>4&3; m=w>>6&3
                if k==0: br=pc+4+sx(w>>6,18)
                elif k==3 and m==0: a[1]-=(w>>12)*8           # entry
                elif k==1: 
                    v=a[S_]; c={0:v==0,1:v!=0,2:sx(v,32)<0,3:sx(v,32)>=0}[m]
                    if c: br=pc+4+sx(w>>12,12)
                elif k==3 and m==1 and r in(0,1):
                    if (s.b&1)==r: br=pc+4+sx(i8,8)
                else: raise Exception(f'op {w:06x} @ {pc:#x}')
            elif o==7:
                x,y=a[S_],a[t]; X,Y=sx(x,32),sx(y,32)
                c={1:x==y,2:X<Y,3:x<y,9:x!=y,10:X>=Y,11:x>=y}[r]
                if c: br=pc+4+sx(i8,8)
            elif o==5:
                assert t&3==2,'call8 only'; sub((pc&~3)+(sx(w>>6,18)<<2)+4)
            elif o==1: a[t]=s.rd(((pc+3)&~3)+((0xffff0000|w>>8)<<2)-(1<<34)&M,4)
            elif o==2:
                if r==0: a[t]=s.rd(a[S_]+i8,1)
                elif r==2: a[t]=s.rd(a[S_]+i8*4,4)
                elif r==4: s.wr(a[S_]+i8,a[t],1)
                elif r==5: s.wr(a[S_]+i8*2,a[t],2)
                elif r==6: s.wr(a[S_]+i8*4,a[t],4)
                elif r==10: a[t]=sx(S_<<8|i8,12)&M
                elif r==12: a[t]=a[S_]+sx(i8,8)&M
                elif r==13: a[t]=a[S_]+(sx(i8,8)<<8)&M
                else: raise Exception(f'op {w:06x} @ {pc:#x}')
            elif o==3:
                if r==0: f[t]=b2f(s.rd(a[S_]+i8*4,4))
                elif r==4: s.wr(a[S_]+i8*4,f2b(f[t]),4)
                else: raise Exception(f'op {w:06x} @ {pc:#x}')
            elif o==0:
                if o1==0 and o2==0 and (w&0xffffff)==0x0020f0: pass
                elif o1==0 and o2==0 and r==0 and S_<16 and t==14: sub(a[S_])   # callx8
                elif o1==0 and o2 in(1,2,3,8,12): a[r]={1:a[S_]&a[t],2:a[S_]|a[t],3:a[S_]^a[t],8:a[S_]+a[t],12:a[S_]-a[t]}[o2]&M
                elif o1 in(4,5): a[r]=a[t]>>(S_|(o1&1)<<4)&((1<<o2+1)-1)
                elif o1==1 and o2 in(0,1): a[r]=a[S_]<<(32-(t|(o2&1)<<4))&M
                elif o1==3 and o2==2: a[r]=sx(a[S_]&((1<<t+8)-1),t+8)&M
                elif o1==3 and o2==6: a[r]=min(a[S_],a[t])
                elif o1==3 and o2 in(8,9):
                    if (a[t]==0)==(o2==8): a[r]=a[S_]                 # moveqz / movnez
                elif o1==3 and o2 in(12,13):
                    if (s.b>>t&1)==(o2==13): a[r]=a[S_]               # movf / movt
                elif o1==3 and o2 in(4,5): a[r]=(min if o2==4 else max)(sx(a[S_],32),sx(a[t],32))&M
                elif o1==10:
                    if o2==0: f[r]=f32(f[S_]+f[t])
                    elif o2==1: f[r]=f32(f[S_]-f[t])
                    elif o2==2: f[r]=f32(f[S_]*f[t])
                    elif o2==4: f[r]=f32(f[r]+f[S_]*f[t])
                    elif o2 in(9,14):
                        v=f[S_]; a[r]=0x7fffffff if v!=v and o2==9 else M if v!=v else int(v*(1<<t))&M
                    elif o2==12: f[r]=f32(sx(a[S_],32)/(1<<t))
                    elif o2==13: f[r]=f32(a[S_]/(1<<t))
                    elif o2==15 and t==0: f[r]=f[S_]
                    elif o2==15 and t==4: a[r]=f2b(f[S_])
                    elif o2==15 and t==5: f[r]=b2f(a[S_])
                    else: raise Exception(f'fp {w:06x} @ {pc:#x}')
                elif o1==11:
                    x,y=f[S_],f[t]; u=x!=x or y!=y
                    if o2 in(1,2,4,6):
                        c={1:u,2:not u and x==y,4:not u and x<y,6:not u and x<=y}[o2]; s.b=s.b&~(1<<r)|c<<r
                    elif o2==12:
                        if not s.b>>t&1: f[r]=f[S_]
                    elif o2==13:
                        if s.b>>t&1: f[r]=f[S_]
                    else: raise Exception(f'fp {w:06x} @ {pc:#x}')
                else: raise Exception(f'op {w:06x} @ {pc:#x}')
            elif o==8: a[t]=s.rd(a[S_]+r*4,4)
            elif o==9: s.wr(a[S_]+r*4,a[t],4)
            elif o==10: a[r]=a[S_]+a[t]&M
            elif o==11: a[r]=a[S_]+(t or -1)&M
            elif o==12:
                if t&8:
                    if (a[S_]==0)==(not t&4): br=pc+4+((t&3)<<4|r)
                else: v=(t&7)<<4|r; a[S_]=(v-128 if v>=96 else v)&M
            elif o==13:
                if r==0: a[t]=a[S_]
                elif r==15 and t==1: return a                  # retw.n
                else: raise Exception(f'op {w:04x} @ {pc:#x}')
            else: raise Exception(f'op {w:06x} @ {pc:#x}')
            pc=br if br is not None else n
        raise Exception('runaway')
