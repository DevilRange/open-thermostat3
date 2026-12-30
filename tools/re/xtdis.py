#!/usr/bin/env python3
"""Small Xtensa disassembler for ESP32-S3 app images. Lighter than the Ghidra setup in FINDINGS.md.
Needs: pip install "capstone==6.0.0a11"

    python tools/re/xtdis.py IMAGE fn 0x42022524 ...        # function(s), following branches
    python tools/re/xtdis.py IMAGE range 0x42020540 0x420205f0   # straight listing (can lose sync after jumps)
    python tools/re/xtdis.py IMAGE xref 0x42120e14 chMin ...     # who calls an address / uses a string
"""
import re, struct, sys
if __name__=='__main__' and len(sys.argv)<4: sys.exit(__doc__)
from capstone import *
FW=sys.argv[1]
fw=open(FW,'rb').read()
segs=[];off=24
for _ in range(fw[1]):
    va,ln=struct.unpack_from('<II',fw,off);off+=8;segs.append((va,off,ln));off+=ln
def fo(va):
    for v,o,l in segs:
        if v<=va<v+l: return o+va-v
def rd(va,n):
    o=fo(va); return None if o is None else fw[o:o+n]
def u32(va):
    b=rd(va,4); return None if b is None or len(b)<4 else struct.unpack('<I',b)[0]
def cstr(va,m=90):
    b=rd(va,m)
    if not b: return None
    e=b.find(b'\0')
    if e<3: return None
    s=b[:e]
    return s.decode('latin1') if all(c in (9,10,13,27) or 32<=c<127 for c in s) else None
md=Cs(CS_ARCH_XTENSA,CS_MODE_XTENSA_ESP32S3)
def note(i):
    b=i.bytes
    if len(b)==3 and (b[0]&0xf)==1:
        imm=b[1]|(b[2]<<8); lit=((i.address+3)&~3)+((0xFFFF0000|imm)<<2)-(1<<34)
        lit&=0xffffffff
        v=u32(lit)
        if v is None: return f'; lit@{lit:#x}'
        s=cstr(v); f=struct.unpack('<f',struct.pack('<I',v))[0]
        return f'; ={v:#x}'+(f' {s!r}' if s else (f' ({f:g}f)' if 1e-4<abs(f)<1e6 else ''))
    return ''
def dis(a,e):
    while a<e:
        b=rd(a,4)
        got=False
        for i in md.disasm(b,a,1):
            print(f'{i.address:#x}: {i.bytes.hex():8s} {i.mnemonic:10s} {i.op_str} {note(i)}'); a+=i.size; got=True
        if not got:
            n=2 if (b[0]&0xf)>=8 else 3
            print(f'{a:#x}: {b[:n].hex():8s} ??'); a+=n
def one(a):
    b=rd(a,4)
    if b is None: return None
    if (b[0]&0xf)==0xc and (b[0]>>7)==1:      # beqz.n / bnez.n
        s=b[1]&0xf; imm=((b[0]>>4)&3)<<4|(b[1]>>4); t=a+4+imm
        return (2,b[:2].hex(),'bnez.n' if b[0]&0x40 else 'beqz.n',f'a{s}, {t:#x}',t,'')
    for i in md.disasm(b,a,1):
        tgt=None; op=i.op_str
        m=re.search(r'\. ([+-]0x[0-9a-f]+|[+-]\d+)$',op)
        if m and i.mnemonic!='l32r':
            tgt=None
        return (i.size,i.bytes.hex(),i.mnemonic,op,tgt,note(i))
    n=2 if (b[0]&0xf)>=8 else 3
    return (n,b[:n].hex(),'??','',None,'')
def s8(x): return x-256 if x&0x80 else x
def s12(x): return x-4096 if x&0x800 else x
def target(a):
    b=rd(a,3); v=b[0]|b[1]<<8|b[2]<<16; op=b[0]&0xf
    if op==6:
        n=(b[0]>>4)&3; m=(b[0]>>6)&3
        if n==0:
            off=v>>6; off=off-0x40000 if off&0x20000 else off; return 'j',a+4+off
        if n==1: return 'b',a+4+s12(v>>12)
        if n==2: return 'b',a+4+s8(b[2])
        if n==3:
            if m==0: return None
            if m==1:
                r=b[1]>>4
                if r in(0,1): return 'b',a+4+s8(b[2])
                return 'loop',a+4+b[2]
            return 'b',a+4+s8(b[2])
    if op==7: return 'b',a+4+s8(b[2])
    if op==5:
        off=v>>6; off=off-0x40000 if off&0x20000 else off
        return 'call',(a&~3)+(off<<2)+4
    if (b[0]&0xf)==0xc and b[0]>>7==1: return 'b',a+4+(((b[0]>>4)&3)<<4|(b[1]>>4))
    return None
def walk(e):
    seen={}; todo=[e]
    while todo:
        a=todo.pop()
        while a not in seen:
            r=one(a)
            if r is None: break
            t=target(a); seen[a]=(r,t)
            if t and t[0]=='j': a=t[1]; continue
            if t and t[0]=='b': todo.append(t[1])
            if r[1] in('1df0','900000','800000','0df0') or r[2] in('retw.n','retw','ret','ret.n','jx','ill'): break
            a+=r[0]
    return seen
def fentry(a):
    k=a&~3
    while True:
        b=rd(k,3)
        if b[0]==0x36 and (b[1]&0xf)==1: return k
        k-=4
def show(e,out=sys.stdout):
    s=walk(e); prev=None
    for a in sorted(s):
        r,t=s[a]
        if prev is not None and a!=prev: print('   ...',file=out)
        op=r[3]
        if t: op=re.sub(r'\. [+-]?(0x[0-9a-f]+|\d+)$','',op)+f'-> {t[1]:#x}'
        print(f'{a:#x}: {r[1]:7s} {r[2]:9s} {op} {r[5]}',file=out); prev=a+r[0]
code_segs=[s for s in segs if s[0]>>24 in (0x42,0x40)]
def litusers(pred):
    out=[]
    for v,o,l in code_segs:
        for i in range(l-2):
            if fw[o+i]&0xf==1:
                a=v+i; imm=fw[o+i+1]|(fw[o+i+2]<<8)
                lit=(((a+3)&~3)+((0xFFFF0000|imm)<<2)-(1<<34))&0xffffffff
                val=u32(lit)
                if val is not None and pred(val): out.append((a,lit,val))
    return out
def callers(t):
    out=[]
    for v,o,l in code_segs:
        for i in range(l-2):
            if fw[o+i]&0xf==5:
                ins=fw[o+i]|fw[o+i+1]<<8|fw[o+i+2]<<16
                off=ins>>6
                if off&0x20000: off-=0x40000
                a=v+i
                if (a&~3)+(off<<2)+4==t: out.append(a)
    return out

if __name__=='__main__':
    cmd,args=sys.argv[2],sys.argv[3:]
    if cmd=='fn':
        for a in args: print(f'=== {a}'); show(int(a,16))
    elif cmd=='range': dis(int(args[0],16),int(args[1],16))
    elif cmd=='xref':
        for arg in args:
            if arg.startswith('0x'):
                t=int(arg,16); print('callers',arg,[hex(c) for c in callers(t)],'loaded at',[hex(a) for a,_,_ in litusers(lambda v:v==t)]); continue
            off=0; b=arg.encode()
            while (off:=fw.find(b,off))!=-1:
                # start of string
                st=off
                while fw[st-1]!=0: st-=1
                va=next(v+st-o for v,o,l in segs if o<=st<o+l)
                print(repr(arg),hex(va),repr(cstr(va,60)),[hex(a) for a,_,_ in litusers(lambda v:v==va)])
                off+=len(b)
