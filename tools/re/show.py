#!/usr/bin/env python3
"""Prints decompiled functions with literal-pool names replaced by their values, and known names from symbols-*.tsv.

    python3 -I tools/re/show.py 42022524 ...            # whole functions (address inside the function is fine)
    python3 -I tools/re/show.py -c 42022524             # callers (first 40) with their known names
    python3 -I tools/re/show.py -v 3.0.0-stock ADDR     # other decompiled version
"DAT_/PTR_xxxx" become: "text" for strings, 1.5f for likely floats, name or 0x.. otherwise.
"""
import os, re, struct, sys
H=os.path.dirname(os.path.abspath(__file__)); R=os.path.join(H,'../../reference')
ver='3.0.0-stock'
def load(v):
    global ver,fw,segs,F,names,D
    D=f'{R}/decomp/{v}'; x=f'{R}/notes/decomp-{v.replace("-stock","")}-fixed'
    if os.path.exists(x+'/index.tsv'): D=x                  # newer run with missing functions added
    ver=v; fw=open(f'{R}/firmware/{v}.bin','rb').read(); segs=[]; off=24
    for _ in range(fw[1]):
        va,ln=struct.unpack_from('<II',fw,off); off+=8; segs.append((va,off,ln)); off+=ln
    F=[]
    for l in open(f'{D}/index.tsv',errors='replace').read().split('\n')[1:]:
        r=l.split('\t')
        if len(r)>4: F.append((int(r[0],16),int(r[1]),r))
    names={}
    p=f'{R}/notes/symbols-{v.replace("-stock","")}.tsv'
    if os.path.exists(p):
        for l in open(p).read().split('\n')[1:]:
            r=l.split('\t')
            if len(r)>1 and re.fullmatch('[0-9a-f]{8}',r[0]): names[int(r[0],16)]=r[1]
def fo(va):
    for v,o,l in segs:
        if v<=va<v+l: return o+va-v
def u32(va):
    o=fo(va)
    return None if o is None or o+4>len(fw) else struct.unpack_from('<I',fw,o)[0]
def cstr(va):
    o=fo(va)
    if o is None or not (segs[0][0]<=va<segs[0][0]+segs[0][2]): return None
    e=fw.find(b'\0',o)
    s=fw[o:e]
    if len(s)<1 or len(s)>300 or not all(c in(9,10,13,27) or 32<=c<127 or c>=0xc2 for c in s): return None
    return s.decode('utf-8','replace').replace('\x1b','').replace('\n','\\n').replace('\r','\\r')
def nm(a): return names.get(a)
def val(a,depth=0):
    v=u32(a)
    if v is None: return None
    if v in names: return names[v]
    s=cstr(v)
    if s is not None: return f'"{s}"@{v:x}' if len(s)<3 else f'"{s}"'
    if any(f[0]==v for f in F) : return f'FN_{v:x}'
    f=struct.unpack('<f',struct.pack('<I',v))[0]
    if v>>24 not in (0x3c,0x3f,0x40,0x42,0x60,0x50) and 1e-6<abs(f)<1e9: return f'{f:g}f/*{v:#x}*/'
    return f'{v:#x}'
def sub(t):
    def r(m):
        v=val(int(m.group(2),16)); return m.group(0) if v is None else v
    t=re.sub(r'\b(PTR_FUN_|PTR_DAT_|PTR_s_\w*?_|PTR_LAB_|PTR_|DAT_|_DAT_)([0-9a-f]{8})\b',r,t)
    t=re.sub(r'\bFUN_([0-9a-f]{8})\b',lambda m: names.get(int(m.group(1),16),m.group(0)),t)
    return t
def body(a):
    f=next((x for x in F if x[0]<=a<x[0]+max(x[1],1)),None) or next((x for x in F if x[0]==a),None)
    if not f: return f'// {a:x}: no function'
    t=open(f'{D}/{f[0]&~0xffff:x}.c',errors='replace').read()
    i=t.find(f'// ==== {f[0]:08x} ')
    j=t.find('// ==== ',i+8)
    return t[i:j if j>0 else None]
if __name__=='__main__':
    a=sys.argv[1:]; mode='b'
    if a[:1]==['-v']: load(a[1]); a=a[2:]
    else: load(ver)
    if a[:1]==['-c']: mode='c'; a=a[1:]
    for x in a:
        x=int(x,16)
        if mode=='b': print(sub(body(x)))
        else:
            for f in F:
                o=fo(f[0])
                if o is None: continue
                for k in range(f[1]-2):
                    if fw[o+k]&15==5:
                        ins=int.from_bytes(fw[o+k:o+k+3],'little'); d=ins>>6; d-=0x40000 if d&0x20000 else 0; p=f[0]+k
                        if (p&~3)+(d<<2)+4==x: print(f'{p:x} in {f[0]:x} {names.get(f[0],"")}')
                    elif fw[o+k]&15==1:
                        p=f[0]+k; l=(((p+3)&~3)+((0xffff0000|fw[o+k+1]|fw[o+k+2]<<8)<<2)-(1<<34))&0xffffffff
                        if u32(l)==x: print(f'{p:x} loads it, in {f[0]:x} {names.get(f[0],"")}')
