#!/usr/bin/env python3
"""Runs the original touch-screen interface of 3.0.0 (LVGL and the screen code) in xtsim.py: object tree and screenshots.

    from xtui import UI
    u = UI(); u.show(0x3fca82c4)              # address of the variable that holds a screen object
    u.png('/some/scratch/dir/home.png')       # the vendor's artwork: keep pictures out of the project and out of git
    python3 tools/re/xtui.py OUTDIR           # the object tree of every screen on stdout, one picture per screen in OUTDIR
Hooked: memory allocation, clock, logging, the panel (the flush callback copies into u.fb). Everything else is the original code.
"""
import os, struct, sys, zlib
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from xtsim import Sim, sx
FW=os.path.join(H,'../../reference/firmware/3.0.0-stock.bin')
class Big(Sim):                                  # more RAM, and the MAC16 instructions LVGL uses for its square root and blending
    RAMEND=0x3fe80000; acc=0
    def decode(s,pc):
        w=int.from_bytes(s.rb(pc,3).ljust(3,b'\0'),'little'); t=w>>4&15; S=w>>8&15; r=w>>12&15; o1=w>>16&15; o2=w>>20&15; sr=w>>8&255
        if w&15==4 and o2==7 and r==0:                                            # umul/mul/mula/muls.aa.xx
            kind,half=o1>>2,o1&3
            def half16(v,hi,sg): v=v>>16 if hi else v&0xffff; return sx(v,16) if sg else v
            def fn(a):
                x=half16(a[S],half&1,kind>0)*half16(a[t],half>>1,kind>0)
                s.acc=(x if kind<2 else s.acc+x if kind==2 else s.acc-x)&0xffffffffff
            return 3,fn
        if w&15==0 and o1==3 and o2 in(0,1) and sr in(16,17):                     # rsr/wsr acclo, acchi
            if o2==0: return 3,lambda a:a.__setitem__(t,s.acc&0xffffffff if sr==16 else sx(s.acc>>32,8)&0xffffffff)
            def wsr(a): s.acc=(s.acc&0xff00000000|a[t]) if sr==16 else (s.acc&0xffffffff|(a[t]&255)<<32)
            return 3,wsr
        return Sim.decode(s,pc)
class UI:
    def __init__(u,build=True):
        s=u.s=Big(open(FW,'rb').read()); h=s.hooks; s.heap=0x3fd40000; s.now=1000; u.fb=bytearray(480*480*2); u.size={}
        def alloc(s,a):
            n=a[0]; p=s.malloc(n+8); u.size[p]=n
            if s.heap>=s.RAMEND: raise Exception('heap full')
            return p
        def realloc(s,a):
            n=a[1]; p=alloc(s,[n]); 
            if a[0]: s.wb(p,s.rb(a[0],min(n,u.size.get(a[0],n))))
            return p
        nul=lambda s,a:0
        h[0x40375f38]=alloc; h[0x403761f8]=nul; h[0x4038a780]=alloc; h[0x4038a7a0]=nul; h[0x4038a78c]=realloc
        h[0x40376108]=realloc
        h[0x40377540]=lambda s,a:s.now; h[0x4038a528]=lambda s,a:s.now; h[0x42013188]=nul
        h[0x40377320]=lambda s,a:(s.now*1000&0xffffffff,s.now*1000>>32)
        q=lambda a,i,sg=False: (lambda v: v-(1<<64) if sg and v>>63 else v)(a[i+1]<<32|a[i])
        p64=lambda v:(v&0xffffffff,v>>32&0xffffffff)
        def tdiv(x,y): r=abs(x)//abs(y); return r if (x<0)==(y<0) else -r
        def mv(s,a): s.wb(a[0],s.rb(a[1],a[2]) if a[2] else b''); return a[0]
        def mcmp(s,a): x,y=s.rb(a[0],a[2]),s.rb(a[1],a[2]); return (x>y)-(x<y)
        def scpy(s,a): s.wb(a[0],s.cstr(a[1]).encode('latin1')+b'\0'); return a[0]
        def sncmp(s,a): x,y=s.cstr(a[0])[:a[2]],s.cstr(a[1])[:a[2]]; return (x>y)-(x<y)
        def schr(s,a): i=(s.cstr(a[0])+'\0').find(chr(a[1]&255)); return a[0]+i if i>=0 else 0
        h.update({0x4000225c:lambda s,a:p64(tdiv(q(a,0,1),q(a,2,1))),0x40002574:lambda s,a:p64(q(a,0)%q(a,2)),
            0x40001200:mv,0x4000120c:mcmp,0x40001218:scpy,0x4000123c:sncmp,0x4000138c:schr,0x400023f4:lambda s,a:p64((lambda x,y:x-y*tdiv(x,y))(q(a,0,1),q(a,2,1)))})
        def flush(s,a):
            x1,y1,x2,y2=struct.unpack('<4h',s.rb(a[1],8)); w=(x2-x1+1)*2; p=a[2]
            for y in range(y1,y2+1): u.fb[(y*480+x1)*2:(y*480+x1)*2+w]=s.rb(p,w); p+=w
            s.call(0x421257a8,a[0],sp=s.cursp-256); return 0
        h[0x420141bc]=flush
        if build:
            s.call(0x42073fd4)                                                    # lv_init
            buf=alloc(s,[0x7080]); s.call(0x42086958,0x3fca75d0,buf,0,0x3840)
            d=0x3fca7220; s.call(0x42086914,d); s.wr(d+12,0x3fca75d0); s.wr(d,0x1e001e0); s.wr(d+20,0x420141bc); u.disp=s.call(0x42086970,d)
            s.call(0x42035a08)                                                    # the vendor's ui_init
    def show(u,var): u.s.call(0x42071d40,u.s.rd(var)); u.refresh()
    def refresh(u,n=3):
        for _ in range(n): u.s.now+=40; u.s.call(0x42089574)
    def png(u,path):
        raw=bytearray()
        for y in range(480):
            raw.append(0)
            for x in range(480):
                c=u.fb[(y*480+x)*2]|u.fb[(y*480+x)*2+1]<<8; raw+=bytes(((c>>11)*255//31,(c>>5&63)*255//63,(c&31)*255//31))
        ch=lambda t,b: struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
        open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',480,480,8,2,0,0,0))+ch(b'IDAT',zlib.compress(bytes(raw)))+ch(b'IEND',b''))
    # ---- object tree
    CLS={0x3c1e00a0:'obj',0x3c1e01d4:'imgbtn',0x3c1e0568:'keyboard',0x3c1e0744:'spinbox',0x3c1e077c:'tabview',0x3c21a0b4:'arc',0x3c21a0ec:'btn',0x3c21a124:'checkbox',
        0x3c21a15c:'dropdown',0x3c21a178:'img',0x3c21a194:'label',0x3c21a1e8:'roller',0x3c21a204:'slider',0x3c21a220:'switch',0x3c21a258:'textarea',0x3c21a0d0:'bar',0x3c21a108:'btnmatrix',0x3c21a140:'line',0x3c21a1a0:'x'}
    VARS=range(0x3fca7fcc,0x3fca82d0,4)
    def children(u,p):
        s=u.s; a=s.rd(p+8)
        return [s.rd(s.rd(a)+4*i) for i in range(s.rd(a+4))] if a else []
    def hidden(u,p): return u.s.rd(p+28)&1
    def text(u,p):
        s=u.s; c=u.CLS.get(s.rd(p))
        try:
            if c in('label','checkbox'): return s.cstr(s.rd(p+36))
            if c=='dropdown': return s.cstr(s.rd(p+44)) if s.rd(p+44) else ''
        except Exception: pass
        return ''
    def callbacks(u,p):
        s=u.s; a=s.rd(p+8)
        if not a or not s.rd(a+8): return []
        n=s.rd(a+0x18,4)>>0
        return n
    def tree(u,p,d=0,out=None):
        s=u.s; names={s.rd(v):v for v in u.VARS}; c=u.CLS.get(s.rd(p),hex(s.rd(p))); x1,y1,x2,y2=struct.unpack('<4h',s.rb(p+20,8))
        print('  '*d+f"{c} {x2-x1+1}x{y2-y1+1}+{x1}+{y1}"+(f" @{names[p]&0xffff:04x}" if p in names else '')+(' HIDDEN' if u.hidden(p) else '')+(f' "{u.text(p)}"' if u.text(p) else ''),file=out)
        for q in u.children(p): u.tree(q,d+1,out)
    PAGES=dict(heating=0x3fca82a0,hotwater=0x3fca8268,sensor=0x3fca8234,schedule=0x3fca81e0,wifi=0x3fca8140,display=0x3fca8118,sysinfo=0x3fca80a8,reset=0x3fca8088,menu1=0x3fca8054,menu2=0x3fca8010)
    def page(u,name):                                                             # shows one page: clears its "hidden" flag, sets it on the others
        s=u.s
        for n,v in u.PAGES.items(): s.call(0x42074500 if n!=name else 0x4207403c,s.rd(v),1)   # lv_obj_add_flag, lv_obj_clear_flag (HIDDEN)
        u.refresh()
if __name__=='__main__':
    u=UI(); u.refresh(); u.tree(u.s.rd(0x3fca82c4)); d=sys.argv[1]; os.makedirs(d,exist_ok=True)
    for n in u.PAGES: u.page(n); u.png(os.path.join(d,n+'.png'))
