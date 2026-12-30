#!/usr/bin/env python3
"""Runs the original STM32 link and OpenTherm manager of 3.0.0 on a PC with a virtual clock, UART and boiler (used by gen_vectors_02.py).

    from otenv import Link
    k = Link(); k.boot()                       # constructors + setup code of the original; k.tx = bytes written to the UART
    k.step(room_sp=21.0, room=20.0)            # one pass of the original's OpenTherm task body; returns the delay it asks for (ms)
    k.rx(b'...')                               # bytes from the STM32, then one pass of the original's STM32 receive loop
Time is k.s.now in ms. Offsets below are relative to the OpenTherm manager object (OT).
"""
import os, sys, struct
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from xtsim import Sim, f2b, b2f, sx, M
FW=os.path.join(H,'../../reference/firmware/3.0.0-stock.bin')
STM=0x3fca4e58; COMM=STM+4; APP=0x3fca5530; OT=APP+8; EXT=APP+399*4
NAN=float('nan')
def parity(x): return bin(x).count('1')&1
def ot(typ,id,data=0):
    v=typ<<28|id<<16|data&0xffff; return v|parity(v)<<31
def f88(x): return round(x*256)&0xffff
def frame(typ,payload): b=bytes([typ])+payload; return b'\xa0'+bytes(n for x in b for n in(x>>4,x&15))+b'\0\0\0\0\x60'
def resp(word,status=1): return frame(5,struct.pack('<IB',word,status))
class Link:
    def __init__(k,fw=None):
        s=k.s=Sim(fw or open(FW,'rb').read()); k.tx=[]; k.rxq=b''; k.log=[]; k.gpio=[]; k.locks={}; k.queues={}; k.delays=[]; k.out=[]; k.calls=[]
        s.now=1000; h=s.hooks; ok=lambda s,a:0
        h[0x40377540]=lambda s,a:s.now; h[0x4038a528]=lambda s,a:s.now; h[0x40377320]=lambda s,a:((s.now*1000)&M,(s.now*1000)>>32)
        def log(s,a): s._va=1; k.log.append((s.now,s.printf(s.cstr(a[0]),a[1:6],s.cursp).replace('\x1b[0;','').replace('\x1b[0m','').strip())); return 0
        def out(s,a): s._va=1; k.out.append(s.printf(s.cstr(a[0]),a[1:6],s.cursp)); return 0
        def elog(s,a): s._va=3; k.log.append((s.now,s.printf(s.cstr(a[2]),a[3:6],s.cursp).strip())); return 0
        h[0x42013188]=log; h[0x4211c8b0]=out; h[0x4038a450]=elog
        def delay(s,a): k.delays.append(a[0]); return 0
        h[0x403865cc]=delay
        def die(name):
            def f(s,a): raise Exception(name)
            return f
        h[0x40383a8c]=die('stack check failed'); h[0x403839e4]=die('ESP_ERROR_CHECK failed'); h[0x42112074]=die('bad_function_call')
        def ga(s,a): return 0 if s.rd(a[0],1) else 1
        h[0x4200a488]=ga; h[0x4200a5bc]=lambda s,a:s.wr(a[0],1,1)
        def q(s,a): p=s.malloc(8); k.queues[p]=[a[0],a[1],[]]; return p
        def qs(s,a):
            Q=k.queues.get(a[0])
            if not Q: return 1
            if len(Q[2])>=Q[0]: return 0
            Q[2].append(s.rb(a[1],Q[1])); return 1
        def qr(s,a):
            Q=k.queues[a[0]]
            if not Q[2]: return 0
            s.wb(a[1],Q[2].pop(0)); return 1
        h[0x40383f84]=q; h[0x40384084]=qs; h[0x4038422c]=qs; h[0x4038436c]=qr; h[0x40384580]=qr; h[0x403845f4]=lambda s,a:len(k.queues[a[0]][2])
        h[0x403841fc]=lambda s,a:s.malloc(8); h[0x40384434]=lambda s,a:1
        for x in (0x4038479c,0x403847e0,0x40384928): h[x]=ok
        h[0x42111cb4]=lambda s,a:s.malloc(a[0]); h[0x42111c84]=ok
        def inc(s,a):
            v=s.rd(a[0])|s.rd(a[0]+4)<<32; v+=a[2]|a[3]<<32; s.wr(a[0],v); s.wr(a[0]+4,v>>32); return None
        h[0x4038aa10]=inc; h[0x4038aaf8]=lambda s,a:(s.rd(a[0]),s.rd(a[0]+4))
        def lock(n):
            def f(s,a): k.locks[a[0]]=k.locks.get(a[0],0)+n; k.calls.append((s.now,'lock%+d'%n,s.cstr(a[0]))); return 0
            return f
        h[0x4037d0a8]=lock(1); h[0x4037d0e0]=lock(-1)
        def lc(s,a): s.wr(a[3],a[2]); return 0
        h[0x4209a830]=lc
        def rec(name,n):
            def f(s,a): k.gpio.append((s.now,name)+tuple(sx(x,32) for x in a[:n])); return 0
            return f
        for ad,nm,n in ((0x420a1b08,'uart_param_config',1),(0x420a173c,'uart_set_pin',5),(0x420a2514,'uart_driver_install',6),(0x420a2874,'uart_set_wakeup_threshold',2),
                (0x42009414,'esp_sleep_enable_uart_wakeup',1),(0x4209a44c,'gpio_sleep_sel_dis',1),(0x42099c54,'gpio_set_pull_mode',2),(0x4209a0e8,'gpio_wakeup_enable',2),
                (0x420093fc,'esp_sleep_enable_gpio_wakeup',0),(0x42099720,'gpio_set_intr_type',2),(0x42099e90,'gpio_isr_handler_add',3),(0x420997ec,'gpio_intr_enable',1),
                (0x42099ce8,'gpio_set_direction',2),(0x42099bbc,'gpio_set_level',2)): h[ad]=rec(nm,n)
        def upc(s,a): c=struct.unpack('<6I',s.rb(a[1],24)); k.gpio.append((s.now,'uart_param_config',a[0])+c); return 0
        h[0x420a1b08]=upc
        def wrt(s,a): k.tx.append((s.now,s.rb(a[1],a[2]))); return a[2]
        h[0x420a208c]=wrt; h[0x420a1ec0]=lambda s,a:k.calls.append((s.now,'uart_wait_tx_done',a[0],a[1]))or 0
        def rdb(s,a): n=min(a[2],len(k.rxq)); s.wb(a[1],k.rxq[:n]); k.rxq=k.rxq[n:]; return n
        h[0x420a2118]=rdb
    def boot(k,tag=True):
        s=k.s; s.call(0x42029ad8,STM); s.call(0x4202a598,EXT); s.call(0x4202a280,STM,EXT); s.call(0x4201fd3c,OT); s.call(0x42020488,OT,COMM); return k
    def step(k,room_sp=21.0,room=20.0,algo=0,outside=NAN):
        n=len(k.delays); k.s.call(0x420215d0,OT,f2b(room_sp),f2b(room),algo,f2b(outside)); return sx(k.delays[-1],32) if len(k.delays)>n else None
    def rx(k,data=b''): k.rxq+=data; return k.s.call(0x42029f54,STM)
    def b(k,o): return k.s.rd(OT+o,1)
    def h(k,o): return k.s.rd(OT+o,2)
    def w(k,o): return k.s.rd(OT+o)
    def f(k,o): return k.s.rf(OT+o)
    def sb(k,o,v): k.s.wr(OT+o,v,1)
    def sf(k,o,v): k.s.wf(OT+o,v)
    def capmap(k): return ' '.join(f'{i}:{"PSUQ"[k.b(0xde+n)]}' for n,i in enumerate(k.s.rb(0x3c16fb3c,18)))
    def request(k): return k.w(0xa0)
def untx(b):
    """bytes on the wire -> (message type, payload)"""
    d=[b[i]<<4|b[i+1] for i in range(1,len(b)-1,2)]; return d[0],bytes(d[1:-2])
