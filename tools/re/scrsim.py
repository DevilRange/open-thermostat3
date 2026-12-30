#!/usr/bin/env python3
"""Runs the complete screen module of the original 3.0.0 on a PC: settings, page building, event handlers, the refresh from the shared state,
LVGL with its input device and animations. The state shown is set in the original's own objects, so formatting and conditions are the original's.

    from scrsim import Scr
    u = Scr()                              # settings loaded with the original's defaults, DisplayManager_setup has run
    u.set(chMode='heat', roomSp=21.5)      # settings by storage key
    u.ctl(room=20.5, flow=45.0, dhw=48.0)  # measured values and flags of the controller
    u.run(500)                             # 500 ms of the main loop in steps of u.step ms (page refresh and LVGL work)
    u.tap(436,76); u.press(x,y); u.lift()
    u.fb                                   # 480 x 480 RGB565, little endian
Pictures made with this contain the vendor's artwork: they belong in reference/ only. Nothing here talks to a network or to hardware.
"""
import os, sys, struct
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
import ifenv
from xtsim import f2b, sx, M
from xtui import Big, UI
class Sim2(ifenv.S2,Big): pass                                                    # settings environment with the larger memory of the LVGL environment
DISP=0x3fca51dc; APP=0x3fca5530; WIFI=0x3fca5f1c; SCHED=0x3fca5d30; HEAP=0x3fd00000
BLE=APP+0x4a0
class Scr(ifenv.If):
    step=40
    def __init__(k,nvs=None,setup=True):
        k.top=HEAP; k.pt=None; k.fb=bytearray(480*480*2); k.flushes=[]; k.bright=None; k.panel='on'; k.sta=0; k.ap=0; k.ssid=''; k.connected=False; k.dead=None; k.message=None; k.sent=[]
        old=ifenv.S2; ifenv.S2=Sim2
        try: super().__init__(nvs)
        finally: ifenv.S2=old
        s=k.s; h=s.hooks; ok=lambda s,a:0; s.limit=200000000
        def rea(s,a):
            p=k.alloc(a[1])
            if a[0]: s.wb(p,s.rb(a[0],min(a[1],k.size[a[0]]))); k.release(a[0])
            return p
        h[0x40375f38]=lambda s,a:k.alloc(a[0]); h[0x403761f8]=lambda s,a:k.release(a[0]); h[0x40376108]=rea
        for x in(0x4037d0a8,0x4037d0e0,0x4209a44c,0x4209a830,0x420131b0,0x420132e8,0x42013208,0x42014f84,0x420147d8,0x42044298,0x42014524): h[x]=ok
        h[0x42033950]=ok
        def br(s,a): k.bright=a[1]&255; s.wr(a[0]+0xfc,k.bright,1)                       # the loop reads the brightness back
        h[0x421209cc]=br
        def touch(s,a):
            if k.pt is None: return 0
            s.wr(a[1],k.pt[0],2); s.wr(a[1]+2,k.pt[1],2); return 1
        h[0x420457f0]=touch
        def flush(s,a):
            x1,y1,x2,y2=struct.unpack('<4h',s.rb(a[1],8)); w=(x2-x1+1)*2; p=a[2]; k.flushes.append((x1,y1,x2,y2))
            for y in range(y1,y2+1): k.fb[(y*480+x1)*2:(y*480+x1)*2+w]=s.rb(p,w); p+=w
            s.call(0x421257a8,a[0],sp=s.cursp-256); return 0
        h[0x420141bc]=flush
        def msg(s,a): k.message=s.cstr(a[1]); return 0
        h[0x420154a8]=msg                                                         # full-screen message, drawn by LovyanGFX, not LVGL
        class Restart(Exception): pass
        k.Restart=Restart
        def rst(s,a): k.restarts+=1; raise Restart
        h[0x42004bdc]=rst
        # network state
        h[0x420b4b0c]=lambda s,a:{'WIFI_STA_DEF':1,'WIFI_AP_DEF':2}[s.cstr(a[0])]
        def ip(s,a): s.wr(a[1],k.sta if a[0]==1 else k.ap); s.wr(a[1]+4,0); s.wr(a[1]+8,0); return 0
        h[0x420b4d90]=ip
        h[0x420ed9b0]=lambda s,a:k._staconf(s,a)
        h[0x42013228]=lambda s,a:int(k.connected)
        h[0x4202c0ac]=lambda s,a:(k.sent.append('ble scan'),1)[1]
        h[0x4203406c]=lambda s,a:(k.sent.append('wifi scan'),s.wr(WIFI+0x16,0xffff,2),0)[2]
        h[0x42033fe4]=lambda s,a:k.sent.append(('wifi store',s.cstr(a[1]),s.cstr(a[2]))) or 0
        for x in(0x40384648,): h[x]=ok
        s.wr(DISP+0x1d,1,1)
        if setup: s.call(0x42015600,DISP)
    password='secret'
    def _staconf(k,s,a):                                                          # esp_wifi_get_config: ssid[32], then password[64], no terminator if full
        if k.ssid is None: return 0x101
        s.wb(a[1],k.ssid.encode()[:32].ljust(32,b'\0')+k.password.encode()[:64].ljust(64,b'\0')); return 0
    def alloc(k,n):
        n=(n+23)&~15; l=k.free.get(n)
        if l: p=l.pop()
        else:
            p=k.top; k.top+=n
            if k.top>0x3fe7f000: raise Exception('heap full')
        k.size[p]=n; return p
    # ---- state
    def set(k,**v):
        k.vals(); s=k.s
        for n,x in v.items():
            t,p=k.lay[n]
            if t=='str':
                b=x.encode('latin1'); q=p+8 if len(b)<16 else k.alloc(len(b)+1); s.wb(q,b+b'\0'); s.wr(p,q); s.wr(p+4,len(b))
                if len(b)>=16: s.wr(p+8,len(b))
            elif t=='float': s.wr(p,f2b(x))
            else: s.wr(p,int(x),{'bool':1,'u8':1,'i32':4}[t])
    C=dict(room=(0x7a4,'f'),flow=(0x18,'f'),dhw=(0x20,'f'),coolcap=(0x41,1),fault=(0x11,1),service=(0x17,1),heating=(0x12,1),flame=(0x14,1),cooling=(0x15,1),sensor_ok=(0x7ad,1),sensor_hold=(0x7ae,1))
    def ctl(k,**v):
        for n,x in v.items():
            o,t=k.C[n]; k.s.wr(APP+o,f2b(x) if t=='f' else x,4 if t=='f' else 1)
    # ---- time and touch
    def frame(k,ms=None):
        k.s.now+=ms or k.step; k.s.call(0x4201910c,DISP)
    def run(k,ms):
        e=k.s.now+ms
        while k.s.now<e: k.frame()
    def press(k,x,y,ms=120): k.pt=(x,y); k.run(ms)
    def lift(k,ms=400): k.pt=None; k.run(ms)
    def tap(k,x,y,ms=120,after=400): k.press(x,y,ms); k.lift(after)
    def snap(k): return (super().snap(),k.top,bytes(k.fb),k.pt,k.bright)
    def restore(k,x):
        a,k.top,fb,k.pt,k.bright=x; k.fb[:]=fb; super().restore(a); k.flushes.clear(); k.sent.clear(); k.message=None
    png=UI.png; CLS=UI.CLS; VARS=UI.VARS; children=UI.children; hidden=UI.hidden; text=UI.text; tree=UI.tree
if __name__=='__main__':
    import time
    t=time.time(); u=Scr(); print('setup',round(time.time()-t,1),'s',u.s.count); t=time.time(); u.run(200); print('200 ms',round(time.time()-t,1),'s; page',u.s.rd(DISP+0x20),'brightness',u.bright); print(u.log[-4:])
    print({n:v for n,v in u.vals().items()})
