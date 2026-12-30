#!/usr/bin/env python3
"""The original's own NVS library (settings storage) on a flash held in memory: which states make its start fail? (B144, 05e section 3.1)

    python3 -I tools/re/nvsreal.py cases            other format, damaged pages, other firmware's data, storage full
    python3 -I tools/re/nvsreal.py cut before|half|garbage     power cut at every write and erase of a run with a page change; what the next start finds
One core, less than 2 minutes: OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/re/nvsreal.py ...
Stand-ins: esp_partition_* (a write only clears bits, an erase sets 4096 bytes), locks, CRC of the ROM. All of 0x420a2994 to 0x420a5e00 is the original's code.
"""
import collections, os, random, sys, zlib
sys.dont_write_bytecode=True; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from ifenv import *
class Cut(Exception): pass
class Nvs(If):
    def __init__(k):
        super().__init__(); s=k.s
        for a in [a for a in s.hooks if 0x420a2994<=a<0x420a5e00]: del s.hooks[a]                     # ifenv's own storage out, the real library in
        p=k.part=k.alloc(48); s.wb(p,bytes(48)); [s.wr(p+o,v) for o,v in ((4,1),(8,2),(12,0x9000),(20,4096))]; s.wb(p+24,b'nvs\0'); k.buf=k.alloc(4200); k.ln=k.alloc(8)
        def step(f):
            k.ops+=1
            if k.ops==k.cut:
                if k.mode!='before': f(k.mode)
                raise Cut
            f('all')
        def write(s,a):
            d=s.rb(a[2],a[3]); o=a[1]; f=lambda m:k.flash.__setitem__(slice(o,o+(n:=len(d) if m=='all' else len(d)//2)),bytes(x&y for x,y in zip(k.flash[o:o+n],d))); step(f); return 0
        def erase(s,a):
            o,n=a[1],a[2]; f=lambda m:k.flash.__setitem__(slice(o,o+n),b'\xff'*n if m=='all' else b'\xff'*(n//2)+bytes(k.flash[o+n//2:o+n]) if m=='half' else bytes(x|0xa5 for x in k.flash[o:o+n])); k.erased.append(k.ops+1); step(f); return 0
        for a in (0x4209c184,0x4209c048): s.hooks[a]=lambda s,a:s.wb(a[2],bytes(k.flash[a[1]:a[1]+a[3]])) or 0
        for a in (0x4209bfe4,0x4209c088): s.hooks[a]=write
        s.hooks[0x4209bdc0]=lambda s,a:p; s.hooks[0x4209c0d0]=erase; s.hooks[0x421269a4]=0; s.hooks[0x42126688]=4096; s.hooks[0x40001c38]=0; s.hooks[0x4037715c]=s.hooks[0x4037719c]=0
        s.hooks[0x40001c98]=lambda s,a:zlib.crc32(s.rb(a[1],a[2]),a[0]&M)&M; k.start=k.state()
    def state(k): return bytes(k.s.ram),dict(k.size),{n:list(v) if isinstance(v,list) else v for n,v in k.free.items()},k.s.heap
    def load(k,x): k.s.ram[:]=x[0]; k.size=dict(x[1]); k.free={n:list(v) if isinstance(v,list) else v for n,v in x[2].items()}; k.s.heap=x[3]
    def boot(k,flash,name='ot-thermostat'):                                                       # nvs_flash_init, nvs_open: both results; the handle is kept
        k.load(k.start); k.flash=bytearray(flash); k.cut=None; k.ops=0; k.erased=[]; k.s.wr(k.part+16,len(flash)); r=k.s.call(0x420a2994,k.cs('nvs')); return (r,None) if r else (0,k.open(name))
    def open(k,name): r=k.s.call(0x420a2a6c,k.cs(name),1,k.ln); k.h=k.s.rd(k.ln); return r
    def put(k,key,v):
        s=k.s; c=k.cs(key)
        if isinstance(v,int): r=s.call(0x420a2aec,k.h,c,v)
        else: s.wb(k.buf,v.encode()+b'\0'); r=s.call(0x420a2c28,k.h,c,k.buf)
        return r or s.call(0x420a2bfc,k.h)
    def get(k,key):
        s=k.s; c=k.cs(key); s.wr(k.ln,4200)
        if s.call(0x420a2e2c,k.h,c,k.buf,k.ln)==0: return s.cstr(k.buf)
        return s.rd(k.ln,1) if s.call(0x420a2cc0,k.h,c,k.ln)==0 else None
def unit(k):                                                                                      # 70 settings and a schedule
    k.boot(b'\xff'*0x5000); v={f'k{i}':('t%d'%i)*4 if i%4==0 else i for i in range(70)}; v['schedule']='A'*1500; assert not any(k.put(*x) for x in v.items()); return v
def cases():
    k=Nvs(); unit(k); base=bytes(k.flash); rnd=random.Random(1); noise=lambda n:bytes(rnd.randrange(256) for _ in range(n))
    def show(n,f): r,o=k.boot(f); print(f'{n}: init {r:#x}'+('' if r else f', open {o:#x}, a setting: {k.get("k1")}'),flush=True)
    show('as it is',base); show('empty',b'\xff'*0x5000); show('zeros',bytes(0x5000)); show('random',noise(0x5000))
    for n in (0xff,0xfd):
        f=bytearray(base)
        for p in range(0,0x5000,4096):
            if f[p:p+4]!=b'\xff'*4: f[p+8]=n; f[p+28:p+32]=(zlib.crc32(bytes(f[p+4:p+28]),M)&M).to_bytes(4,'little')
        show('format older by one' if n==0xff else 'format newer by one',bytes(f))
    for p in range(5): show(f'page {p} random',base[:p*4096]+noise(4096)+base[p*4096+4096:])
    for size in (0x6000,0x10000):
        k.boot(b'\xff'*size); got=[]
        for i in range(1,900):
            k.put(f'k{i%60}','q%d'%i*8)
            if i%30==0: x,f,h=k.state(),bytes(k.flash),k.h; got.append(hex(k.boot(f[:0x5000])[0])); k.load(x); k.flash=bytearray(f); k.h=h; k.s.wr(k.part+16,size)
        print(f'written by a firmware with {size:#x} bytes for NVS, start with 0x5000, 29 stages of filling:',dict(collections.Counter(got)),flush=True)
    k.boot(b'\xff'*0x5000); i=0
    while (r:=k.put(f'f{i}',i&255))==0: i+=1
    print('full after',i,'values:',hex(r),'; changing a stored one:',hex(k.put('f3',99))); print('start with full storage: init, open',k.boot(bytes(k.flash)),'; a name space that is not there yet:',hex(k.open('ot-hold')))
def cut(mode):
    k=Nvs(); v=unit(k); j=0; snaps=[]
    def step(j,v): key='schedule' if j%6==5 else f'k{j*7%20}'; return key,chr(66+j%20)*1500 if key=='schedule' else j*3&255 if isinstance(v[key],int) else 'v%d'%j
    while len(k.erased)<2: x=step(j,v); snaps.append((bytes(k.flash),dict(v),j)); k.put(*x); v[x[0]]=x[1]; j+=1
    base,v0,j0=snaps[-3]; assert k.boot(base)==(0,0); first=k.ops; v=dict(v0); run=[]
    for q in range(4): x=step(j0+q,v); k.put(*x); v[x[0]]=x[1]; run.append(x)
    last=k.ops; print(mode,': writes and erases in the run',last-first,', erase at',[e-first for e in k.erased]); out=collections.Counter()
    for c in range(first+1,last+1):
        k.boot(base); k.cut=c; k.mode=mode; done=0
        try:
            for x in run: k.put(*x); done+=1
        except Cut: pass
        r=k.boot(bytes(k.flash)); exp=dict(v0,**dict(run[:done])); now=dict(run[done:done+1])
        out['storage does not open' if r!=(0,0) else 'all values there' if all((g:=k.get(q))==w or (q in now and g==now[q]) for q,w in exp.items()) else 'values lost']+=1
    print('next start:',dict(out))
if __name__=='__main__': cases() if sys.argv[1]=='cases' else cut(sys.argv[2])
