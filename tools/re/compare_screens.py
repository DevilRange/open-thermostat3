#!/usr/bin/env python3
"""Compares pictures of our screen with the reference pictures of the original, as the panel shows them (RGB565).

    python3 tools/re/compare_screens.py OURS [--reference reference/screens/pages] [--out DIR] [--allow boxes.json] [--only TEXT]
    python3 tools/re/compare_screens.py --self-test             proves that a shift by 1 pixel, a wrong colour and a wrong text are found

OURS holds one PNG of 480 x 480 per state with the file name of the reference (index.json lists them). Per picture: share of equal pixels, the areas that differ
(x, y, width, height, number of pixels, largest difference per channel 0-255, and "moved by (dx,dy)" if that explains the area), and with --out a difference picture:
left the original, middle ours, right the original in dark grey with differing pixels in red (small difference: yellow). Areas that move all the time (mask in
index.json) are not compared. --allow: {"file.png": [[x,y,w,h],...], "*": [...]} for areas with replaced artwork; they are counted separately, never ignored silently.
Exit status 0 = everything equal outside allowed areas, 1 = differences, 2 = missing or unreadable pictures. Python standard library only. The difference pictures
contain the vendor's artwork: write them only to reference/ or a scratch folder."""
import argparse, json, os, struct, sys, zlib
W=H=480
def png_read(path):
    """8-bit RGB or RGBA PNG, not interlaced -> list of W*H RGB565 values"""
    b=open(path,'rb').read()
    if b[:8]!=b'\x89PNG\r\n\x1a\n': raise ValueError('not a PNG')
    i,d,h=8,b'',None
    while i<len(b):
        n,t=struct.unpack('>I4s',b[i:i+8]); c=b[i+8:i+8+n]; i+=12+n
        if t==b'IHDR': h=struct.unpack('>IIBBBBB',c)
        elif t==b'IDAT': d+=c
    w,hh,bits,kind,_,_,lace=h
    if (w,hh)!=(W,H): raise ValueError(f'{w} x {hh}, expected {W} x {H}')
    if bits!=8 or kind not in(2,6) or lace: raise ValueError('only 8-bit RGB or RGBA, not interlaced')
    raw=zlib.decompress(d); n=3 if kind==2 else 4; row=w*n; prev=bytearray(row); out=[]
    for y in range(hh):
        f=raw[y*(row+1)]; r=bytearray(raw[y*(row+1)+1:(y+1)*(row+1)])
        if f==1:
            for x in range(n,row): r[x]=r[x]+r[x-n]&255
        elif f==2:
            for x in range(row): r[x]=r[x]+prev[x]&255
        elif f==3:
            for x in range(row): r[x]=r[x]+((r[x-n] if x>=n else 0)+prev[x]>>1)&255
        elif f==4:
            for x in range(row):
                a=r[x-n] if x>=n else 0; q=prev[x]; c=prev[x-n] if x>=n else 0; p=a+q-c; pa,pb,pc=abs(p-a),abs(p-q),abs(p-c)
                r[x]=r[x]+(a if pa<=pb and pa<=pc else q if pb<=pc else c)&255
        elif f: raise ValueError('unknown PNG filter')
        out+=[(r[x]>>3)<<11|(r[x+1]>>2)<<5|r[x+2]>>3 for x in range(0,row,n)]; prev=r
    return out
def png_write(path,w,h,rgb):
    ch=lambda t,b: struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(b''.join(b'\0'+rgb[y*w*3:(y+1)*w*3] for y in range(h))))+ch(b'IEND',b''))
def rgb(c): return (c>>11)*255//31,(c>>5&63)*255//63,(c&31)*255//31
def far(a,b): return max(abs(p-q) for p,q in zip(rgb(a),rgb(b)))
def inside(x,y,boxes): return any(bx<=x<bx+bw and by<=y<by+bh for bx,by,bw,bh in boxes)
def areas(px,gap=8):
    """groups differing pixels that are at most `gap` apart: [(x,y,w,h,pixels)] from the largest down"""
    cells={}
    for i in px: cells.setdefault((i%W//gap,i//W//gap),[]).append(i)
    out=[]
    while cells:
        k,v=cells.popitem(); todo,grp=[k],v
        while todo:
            cx,cy=todo.pop()
            for q in((cx+a,cy+b) for a in(-1,0,1) for b in(-1,0,1)):
                if q in cells: grp=grp+cells.pop(q); todo.append(q)
        xs=[i%W for i in grp]; ys=[i//W for i in grp]; out.append((min(xs),min(ys),max(xs)-min(xs)+1,max(ys)-min(ys)+1,len(grp)))
    return sorted(out,key=lambda a:-a[4])
def moved(a,b,box,limit=3):
    """(dx,dy) if ours is the original moved by up to 3 pixels in this area"""
    x0,y0,w,h,_=box; best=None
    for dx,dy in sorted(((dx,dy) for dx in range(-limit,limit+1) for dy in range(-limit,limit+1) if dx or dy),key=lambda d:abs(d[0])+abs(d[1])):
        ok=all(b[y*W+x]==a[(y-dy)*W+x-dx] for y in range(max(y0,limit),min(y0+h,H-limit)) for x in range(max(x0,limit),min(x0+w,W-limit)))
        if ok: return dx,dy
    return best
def compare(a,b,mask=(),allow=()):
    d=[i for i in range(W*H) if a[i]!=b[i]] if a!=b else []; d=[i for i in d if not inside(i%W,i//W,mask)]
    ok=[i for i in d if inside(i%W,i//W,allow)]; s=set(ok); bad=[i for i in d if i not in s]
    return dict(equal=1-len(bad)/(W*H),different=len(bad),allowed=len(ok),areas=[dict(box=x[:4],pixels=x[4],largest=max(far(a[i],b[i]) for i in bad if x[0]<=i%W<x[0]+x[2] and x[1]<=i//W<x[1]+x[3]),moved=moved(a,b,x)) for x in areas(bad)],pixels=set(bad)|s)
def picture(path,a,b,bad):
    o=bytearray()
    for y in range(H):
        for src in(a,b): o+=b''.join(bytes(rgb(c)) for c in src[y*W:(y+1)*W])
        for i in range(y*W,(y+1)*W):
            if i in bad: o+=bytes((255,0,0) if far(a[i],b[i])>40 else (255,220,0))
            else: g=sum(rgb(a[i]))//9; o+=bytes((g,g,g))
    png_write(path,W*3,H,bytes(o))
def line(n,r):
    t=f"{n:44s} {'equal' if not r['different'] else format(r['equal']*100,'.3f')+' %':>9s}"+(f"  in allowed areas: {r['allowed']} pixels" if r['allowed'] else '')
    for a in r['areas'][:8]: t+=f"\n    x {a['box'][0]}, y {a['box'][1]}, {a['box'][2]} x {a['box'][3]}: {a['pixels']} pixels, up to {a['largest']}"+(f", moved by {a['moved']}" if a['moved'] else '')
    return t+(f"\n    and {len(r['areas'])-8} more areas" if len(r['areas'])>8 else '')
def self_test(ref):
    """uses reference pictures with known differences; a wrong text = the same page with another value"""
    import tempfile
    rd=lambda n:png_read(os.path.join(ref,n)); a=rd('heating-normal.png'); say=[]
    def check(what,good,r): say.append(good); print(('found    ' if good else 'MISSED   ')+what+'\n'+line('',r))
    r=compare(a,a); check('nothing in two equal pictures (must be "equal")',not r['different'],r)
    x0,y0,w,h=130,191,221,72; b=list(a)                                            # large number moved right by one pixel
    for y in range(y0,y0+h): b[y*W+x0:y*W+x0+w]=[a[y*W+x0-1]]+a[y*W+x0:y*W+x0+w-1]
    r=compare(a,b); check('large number moved by 1 pixel',r['areas'] and all(q['moved']==(1,0) for q in r['areas']) and all(x0<=q['box'][0] and q['box'][0]+q['box'][2]<=x0+w for q in r['areas']),r)
    c=max(set(a)-{0},key=a.count); b=[p^1 if p==c else p for p in a]                # most frequent colour after black, blue one step (of 31) off
    r=compare(a,b); check('ring colour off by the smallest step',r['different']==a.count(c) and r['areas'][0]['largest']<=9,r)
    b=rd('heating-target_two_decimals.png'); r=compare(a,b); check('other text in the target (21.25 instead of 21.5)',any(270<q['box'][1]+q['box'][3]//2<330 for q in r['areas']),r)
    b=list(a); b[240*W+240]^=1<<11; r=compare(a,b); check('one pixel with red one step off',r['different']==1 and r['areas'][0]['box']==(240,240,1,1),r)
    with tempfile.TemporaryDirectory() as t: png_write(t+'/x.png',W,H,b''.join(bytes(rgb(q)) for q in b)); same=png_read(t+'/x.png')==b; say.append(same); print('found    PNG written and read back' if same else 'MISSED   PNG')
    print('self-test','passed' if all(say) else 'FAILED'); return 0 if all(say) else 1
def main():
    p=argparse.ArgumentParser(description=__doc__.split('\n')[0]); p.add_argument('ours',nargs='?'); p.add_argument('--reference',default=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../../reference/screens/pages'))
    p.add_argument('--out'); p.add_argument('--allow'); p.add_argument('--only',default=''); p.add_argument('--self-test',action='store_true'); o=p.parse_args()
    if o.self_test: return self_test(o.reference)
    if not o.ours: p.error('folder with our pictures missing')
    idx=json.load(open(os.path.join(o.reference,'index.json'))); allow=json.load(open(o.allow)) if o.allow else {}; bad=miss=0; tot=[]
    for n,e in idx.items():
        f=e['picture']
        if o.only not in n: continue
        try: a=png_read(os.path.join(o.reference,f)); b=png_read(os.path.join(o.ours,f))
        except (OSError,ValueError) as x: miss+=1; print(f'{n:44s} MISSING   {x}'); continue
        r=compare(a,b,e.get('mask',[]),allow.get('*',[])+allow.get(f,[])); print(line(n,r)); tot.append(r['equal']); bad+=bool(r['different'])
        if o.out and r['pixels']: os.makedirs(o.out,exist_ok=True); picture(os.path.join(o.out,f),a,b,r['pixels'])
    print(f"{len(tot)-bad} of {len(tot)} pictures equal, {bad} different, {miss} missing"+(f"; on average {sum(tot)/len(tot)*100:.3f} % of the pixels equal" if tot else '')); return 2 if miss else 1 if bad else 0
if __name__=='__main__': sys.exit(main())
