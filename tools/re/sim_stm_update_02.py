#!/usr/bin/env python3
"""Runs the STM32 update of 3.0.0 (0x42029e04) in the emulator: without a boot loader, and with a simulated STM32 ROM boot loader.

    python3 -I tools/re/sim_stm_update_02.py
Prints when reset (GPIO 13) and BOOT0 (GPIO 44) change and how long normal traffic stops. Assumptions: 22 ms per erased page, 5 ms per written block.
"""
import sys, os; sys.dont_write_bytecode=True
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from otenv import *
def run(mode,size=1000,verbose=False):
    k=Link().boot(); s=k.s; s.limit=400000000; s.now=100000; k.gpio.clear(); base=s.now
    st={'rx':b'','boot':False,'erased':0,'t_us':0}; ev=[]
    lvl={}
    def adv(ms): s.now=(s.now+ms)&M
    def level(s,a):
        ev.append((s.now-base,'gpio',a[0],a[1]&0xff)); 
        if a[0]==13 and (a[1]&1)==1: st['boot']=lvl.get(44,0)==1
        lvl[a[0]]=a[1]&1; return 0
    s.hooks[0x42099bbc]=level; s.hooks[0x403774e8]=level
    s.hooks[0x42099ce8]=lambda s,a:ev.append((s.now-base,'dir',a[0],a[1])) or 0
    s.hooks[0x403865cc]=lambda s,a:adv(a[0]) or 0
    s.hooks[0x420a2440]=lambda s,a:ev.append((s.now-base,'uart_driver_delete')) or 0
    s.hooks[0x420a22c0]=lambda s,a:0
    s.hooks[0x420a1a70]=lambda s,a:0
    s.hooks[0x420a1ec0]=lambda s,a:0
    old=s.hooks[0x420a1b08]
    s.hooks[0x420a1b08]=lambda s,a:ev.append((s.now-base,'uart_cfg',struct.unpack('<I',s.rb(a[1],4))[0])) or 0
    bl=dict(want=None,buf=b'')
    def us(n): 
        st['t_us']+=n*11*1000000//115200
        while st['t_us']>=1000: st['t_us']-=1000; adv(1)
    def wr(s,a):
        d=s.rb(a[1],a[2]); us(len(d))
        if mode=='boot' and st['boot']: feed(d)
        return a[2]
    mem={}
    def feed(d):
        A=b'\x79'
        w=bl['want']
        if w is None:
            if d==b'\x7f': st['rx']+=A; return
            c=d[0]; 
            if c==0: st['rx']+=A+bytes([11,0x31,0,1,2,0x11,0x21,0x31,0x44,0x63,0x73,0x82,0x92])+A
            elif c==1: st['rx']+=A+b'\x31\0\0'+A
            elif c==2: st['rx']+=A+b'\x01\x04\x40'+A
            elif c in(0x31,0x11): st['rx']+=A; bl['want']=('addr',c)
            elif c in(0x43,0x44): st['rx']+=A; bl['want']=('erase',c)
            else: ev.append(('unknown cmd',d[:4].hex()))
        elif w[0]=='addr': bl['addr']=int.from_bytes(d[:4],'big'); st['rx']+=A; bl['want']=('data' if w[1]==0x31 else 'len',w[1])
        elif w[0]=='data':
            bl['buf']+=d; n=bl['buf'][0]+1
            if len(bl['buf'])<n+2: return
            assert len(bl['buf'])==n+2,len(bl['buf'])
            x=0
            for c in bl['buf'][:n+1]: x^=c
            assert x==bl['buf'][n+1],'checksum'
            mem[bl['addr']]=bl['buf'][1:1+n]; bl['buf']=b''; adv(5); st['rx']+=A; bl['want']=None
        elif w[0]=='len':
            n=d[0]+1; st['rx']+=A+mem.get(bl['addr'],b'\xff'*n)[:n]; bl['want']=None
        elif w[0]=='erase':
            n=int.from_bytes(d[:2],'big')+1 if w[1]==0x44 else d[0]+1; st.__setitem__('erased',st['erased']+n); adv(22*n); st['rx']+=A; bl['want']=None
    s.hooks[0x420a208c]=wr
    waits=[]
    def rd(s,a):
        n=min(a[2],len(st['rx'])); 
        if n<a[2]: waits.append((s.now-base,a[2],sx(a[3],32))); adv(a[3])
        us(n); s.wb(a[1],st['rx'][:n]); st['rx']=st['rx'][n:]; return n
    s.hooks[0x420a2118]=rd
    s.hooks[0x40001c38]=lambda s,a:0
    s.hooks[0x420a2248]=lambda s,a:(s.wr(a[1],len(st['rx'])),0)[1]
    def lg(s,a):
        try: x=s.cstr(a[1])
        except Exception: x='?'
        k.log.append((s.now-base,x)); return 0
    for x in (0x42039484,0x420394ec,0x42039554): s.hooks[x]=lg
    s.hooks[0x42039468]=lambda s,a:0
    s.hooks[0x4000120c]=lambda s,a:0 if s.rb(a[0],a[2])==s.rb(a[1],a[2]) else 1
    s.hooks[0x4209f250]=lambda s,a:0
    buf=s.malloc(size); s.wb(buf,bytes((i*7+3)&255 for i in range(size)))
    try: r=s.call(0x42029e04,STM,buf,size)
    except Exception as e: r='EXC '+repr(e)
    print(mode,size,'ret',r,'total ms',s.now-base,'busy flag',s.rd(STM+0x115,1)); 
    for e in ev: print('  ',e)
    print('   erased',st['erased'],'image ok',b''.join(mem[a] for a in sorted(mem))[:size]==bytes((i*7+3)&255 for i in range(size)),'blocks',len(mem)); print('   waits',waits[:12],len(waits)); print('   log',[l for l in k.log][-12:])
    if verbose: print(len(mem))
run('none'); run('boot',1000); run('boot',65536,True)
