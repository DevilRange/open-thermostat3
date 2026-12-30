#!/usr/bin/env python3
"""Xtensa (ESP32-S3) disassembler without dependencies. Literals, strings and names from symbols-*.tsv are resolved.

    python3 tools/re/xd.py 42022524 ...          # function(s) (or the function around an address)
    python3 tools/re/xd.py -r 42020540 420205f0  # address range
    python3 tools/re/xd.py -v 2.2.3 ADDR         # other version
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode=True
import show as S
sx=lambda v,n: v-(1<<n) if v>>(n-1)&1 else v
B4=[-1,1,2,3,4,5,6,7,8,10,12,16,32,64,128,256]; B4U=[32768,65536]+B4[2:]
SR={0:'lbeg',1:'lend',2:'lcount',3:'sar',4:'br',12:'scompare1',72:'windowbase',177:'epc1',230:'ps',232:'exccause',234:'ccount',235:'prid',209:'excsave1',228:'intenable',226:'intset',227:'intclear',238:'excvaddr'}
def lit(a,imm): return (((a+3)&~3)+((0xffff0000|imm)<<2))&0xffffffff
def dec(a):
    """-> (size, text)"""
    o=S.fo(a); w=int.from_bytes(S.fw[o:o+3].ljust(3,b'\0'),'little'); o0=w&15; t=w>>4&15; s=w>>8&15; r=w>>12&15; o1=w>>16&15; o2=w>>20&15; i8=w>>16&255
    A=lambda *x: ', '.join(f'a{i}' for i in x)
    if o0==8: return 2,f'l32i.n a{t}, a{s}, {r*4:#x}'
    if o0==9: return 2,f's32i.n a{t}, a{s}, {r*4:#x}'
    if o0==10: return 2,f'add.n {A(r,s,t)}'
    if o0==11: return 2,f'addi.n a{r}, a{s}, {t or -1}'
    if o0==12:
        if t&8: return 2,f'{"bnez.n" if t&4 else "beqz.n"} a{s}, {a+4+((t&3)<<4|r):x}'
        v=(t&7)<<4|r; return 2,f'movi.n a{s}, {v-128 if v>=96 else v}'
    if o0==13:
        if r==0: return 2,f'mov.n a{t}, a{s}'
        if r==15: return 2,{0:'ret.n',1:'retw.n',2:'break.n',3:'nop.n',6:'ill.n'}.get(t,'?')
        return 2,'?'
    if o0==1:
        l=lit(a,w>>8); return 3,f'l32r a{t}, {S.val(l)}   ; @{l:x}'
    if o0==2:
        n={0:('l8ui',1),1:('l16ui',2),2:('l32i',4),4:('s8i',1),5:('s16i',2),6:('s32i',4),9:('l16si',2),11:('l32ai',4),14:('s32c1i',4),15:('s32ri',4)}
        if r in n: return 3,f'{n[r][0]} a{t}, a{s}, {i8*n[r][1]:#x}'
        if r==10: v=sx(s<<8|i8,12); return 3,f'movi a{t}, {v}'+(f' ({v:#x})' if abs(v)>9 else '')
        if r==12: return 3,f'addi a{t}, a{s}, {sx(i8,8)}'
        if r==13: return 3,f'addmi a{t}, a{s}, {sx(i8,8)*256:#x}'
        if r==7: return 3,'cache'
        return 3,'?'
    if o0==3:
        n={0:'lsi',4:'ssi',8:'lsiu',12:'ssiu'}
        return 3,(f'{n[r]} f{t}, a{s}, {i8*4:#x}' if r in n else '?')
    if o0==5:
        d=(a&~3)+(sx(w>>6,18)<<2)+4; return 3,f'call{(t&3)*4} {S.names.get(d) or "%x"%d}'+(f' ({d:x})' if d in S.names else '')
    if o0==6:
        n=t&3; m=t>>2
        if n==0: return 3,f'j {a+4+sx(w>>6,18):x}'
        if n==1: return 3,f'{("beqz","bnez","bltz","bgez")[m]} a{s}, {a+4+sx(w>>12,12):x}'
        if n==2: return 3,f'{("beqi","bnei","blti","bgei")[m]} a{s}, {B4[r]}, {a+4+sx(i8,8):x}'
        if m==0: return 3,f'entry a{s}, {(w>>12)*8:#x}'
        if m==1:
            if r<2: return 3,f'{("bf","bt")[r]} b{s}, {a+4+sx(i8,8):x}'
            return 3,f'{({8:"loop",9:"loopnez",10:"loopgtz"}).get(r,"?")} a{s}, {a+4+i8:x}'
        return 3,f'{("","","bltui","bgeui")[m]} a{s}, {B4U[r]}, {a+4+sx(i8,8):x}'
    if o0==7:
        n=['bnone','beq','blt','bltu','ball','bbc','bbci','bbci','bany','bne','bge','bgeu','bnall','bbs','bbsi','bbsi'][r]; d=a+4+sx(i8,8)
        if n in('bbci','bbsi'): return 3,f'{n} a{s}, {t|(r&1)<<4}, {d:x}'
        return 3,f'{n} a{s}, a{t}, {d:x}'
    if o0==0:
        if o1==0:
            if o2==0:
                if r==0:
                    m=t>>2; n=t&3
                    if m==2: return 3,('ret','retw',f'jx a{s}','?')[n]
                    if m==3: return 3,f'callx{n*4} a{s}'
                    return 3,'ill'
                if r==1: return 3,f'movsp a{t}, a{s}'
                if r==2: return 3,{0:'isync',1:'rsync',2:'esync',3:'dsync',8:'excw',12:'memw',13:'extw',15:'nop'}.get(t,'?')
                if r==6: return 3,f'rsil a{t}, {s}'
                if r==7: return 3,f'waiti {s}'
                return 3,f'st0.{r} {s} {t}'
            if o2==4:
                if r==4: return 3,f'ssai {s|(t&1)<<4}'
                n={0:'ssr',1:'ssl',2:'ssa8l',3:'ssa8b'}
                if r in n: return 3,f'{n[r]} a{s}'
                if r in(14,15): return 3,f'{"nsa" if r==14 else "nsau"} a{t}, a{s}'
            if o2==6: return 3,f'{"abs" if s else "neg"} a{r}, a{t}'
            n={1:'and',2:'or',3:'xor',8:'add',9:'addx2',10:'addx4',11:'addx8',12:'sub',13:'subx2',14:'subx4',15:'subx8'}
            if o2 in n: return 3,f'{n[o2]} {A(r,s,t)}'
        if o1==1:
            if o2<2: return 3,f'slli a{r}, a{s}, {32-(t|o2<<4)}'
            if o2<4: return 3,f'srai a{r}, a{t}, {s|(o2&1)<<4}'
            if o2==4: return 3,f'srli a{r}, a{t}, {s}'
            if o2==6: return 3,f'xsr a{t}, {SR.get(w>>8&255,w>>8&255)}'
            n={8:'src',12:'mul16u',13:'mul16s'}
            if o2 in n: return 3,f'{n[o2]} {A(r,s,t)}'
            if o2==9: return 3,f'srl a{r}, a{t}'
            if o2==10: return 3,f'sll a{r}, a{s}'
            if o2==11: return 3,f'sra a{r}, a{t}'
        if o1==2:
            n={0:'andb',1:'andbc',2:'orb',3:'orbc',4:'xorb'}
            if o2 in n: return 3,f'{n[o2]} b{r}, b{s}, b{t}'
            n={6:'saltu',7:'salt',8:'mull',10:'muluh',11:'mulsh',12:'quou',13:'quos',14:'remu',15:'rems'}
            if o2 in n: return 3,f'{n[o2]} {A(r,s,t)}'
        if o1==3:
            if o2<2: return 3,f'{("rsr","wsr")[o2]} a{t}, {SR.get(w>>8&255,w>>8&255)}'
            if o2==2: return 3,f'sext a{r}, a{s}, {t+7}'
            if o2==3: return 3,f'clamps a{r}, a{s}, {t+7}'
            n={4:'min',5:'max',6:'minu',7:'maxu',8:'moveqz',9:'movnez',10:'movltz',11:'movgez'}
            if o2 in n: return 3,f'{n[o2]} {A(r,s,t)}'
            if o2 in(12,13): return 3,f'{"movf" if o2==12 else "movt"} a{r}, a{s}, b{t}'
            return 3,f'rur a{r}, {s<<4|t}' if o2==14 else f'wur a{t}, {w>>8&255}'
        if o1 in(4,5): return 3,f'extui a{r}, a{t}, {s|(o1&1)<<4}, {o2+1}'
        if o1==8:
            n={0:'lsx',1:'lsxu',4:'ssx',5:'ssxu'}
            if o2 in n: return 3,f'{n[o2]} f{r}, a{s}, a{t}'
        if o1==10:
            n={0:'add.s',1:'sub.s',2:'mul.s',4:'madd.s',5:'msub.s',6:'maddn.s',7:'divn.s'}
            if o2 in n: return 3,f'{n[o2]} f{r}, f{s}, f{t}'
            n={8:'round.s',9:'trunc.s',10:'floor.s',11:'ceil.s',14:'utrunc.s'}
            if o2 in n: return 3,f'{n[o2]} a{r}, f{s}, {t}'
            if o2 in(12,13): return 3,f'{"float.s" if o2==12 else "ufloat.s"} f{r}, a{s}, {t}'
            if t==3: return 3,f'const.s f{r}, {s}'
            n={0:'mov.s',1:'abs.s',4:'rfr',5:'wfr',6:'neg.s',7:'div0.s',8:'recip0.s',9:'sqrt0.s',10:'rsqrt0.s',11:'nexp01.s',12:'mksadj.s',13:'mkdadj.s',14:'addexp.s',15:'addexpm.s'}
            return 3,f'{n.get(t,"?")} {"a" if t==4 else "f"}{r}, {"a" if t==5 else "f"}{s}'
        if o1==11:
            n={1:'un.s',2:'oeq.s',3:'ueq.s',4:'olt.s',5:'ult.s',6:'ole.s',7:'ule.s'}
            if o2 in n: return 3,f'{n[o2]} b{r}, f{s}, f{t}'
            n={8:'moveqz.s',9:'movnez.s',10:'movltz.s',11:'movgez.s'}
            if o2 in n: return 3,f'{n[o2]} f{r}, f{s}, a{t}'
            if o2 in(12,13): return 3,f'{"movf.s" if o2==12 else "movt.s"} f{r}, f{s}, b{t}'
    return (3 if o0<8 or o0>13 else 2),f'? {w:06x}'
def rng(a,e):
    while a<e:
        n,t=dec(a); print(f'{a:x}: {t}'); a+=n
def fn(a):
    f=next((x for x in S.F if x[0]<=a<x[0]+max(x[1],1)),None)
    if not f: print('no function at %x'%a); return
    seen={}; todo=[f[0]]                                    # follow the flow, so data between code is skipped
    while todo:
        p=todo.pop()
        while p not in seen and S.fo(p) is not None:
            n,t=dec(p); seen[p]=(n,t); m=t.split()[0]
            if m=='j': p=int(t.split()[1],16); continue
            if (m[0]=='b' and m!='break.n') or m.startswith('loop'): todo.append(int(t.split()[-1],16))
            if m in('ret','retw','ret.n','retw.n','jx','ill','ill.n'): break
            p+=n
    q=None
    print(f'=== {f[0]:x} {S.names.get(f[0],"")}')
    for p in sorted(seen):
        if q is not None and p!=q: print('   ...')
        print(f'{p:x}: {seen[p][1]}'); q=p+seen[p][0]
if __name__=='__main__':
    a=sys.argv[1:]
    if a[:1]==['-v']: S.load(a[1]); a=a[2:]
    else: S.load('3.0.0-stock')
    if a[:1]==['-r']: rng(int(a[1],16),int(a[2],16))
    else:
        for x in a: fn(int(x,16))
