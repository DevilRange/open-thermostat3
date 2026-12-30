"""Gets the free icon sets that Iconify lacks, turns them into Iconify's JSON form and makes a thumbnail of every icon of all sets.

Everything goes to the work folder (see drawing.py), nothing into the repository. The packages come from the npm registry and are only parsed, never run.
@iconify/json 2.2.574 is expected in its own folder (ICONIFY in drawing.py). The fonts for the word MQTT are put there by hand: families of @fontsource,
latin, weight 600 to 800, as fonts/FAMILY-WEIGHT.woff2.
"""
import glob, hashlib, io, multiprocessing, os, sys, tarfile, time, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drawing import *
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

# package, version, SHA-256 of the archive; fetched 2026-12-29
PACKAGES = [
    ('@vectopus/atlas-icons', '0.0.7', '520d4b1a044eb5599dbd6f88407c709809ca173131af5155a8f67bef213ea8a3'),
    ('@siemens/ix-icons', '4.0.1', '3ec535b3d658ef45c37e9ebee5098f74378f9af8851b3c0a9210d00fd9949ea2'),
    ('@brightlayer-ui/icons-svg', '1.19.0', '7d156a658129119533fe3451e27101a8ca24621d05a1c50b397115e90a66717e'),
    ('@adobe/spectrum-css-workflow-icons', '5.0.0', '77d9a4da5d5824d6ffdf334aa4325decac35761f36d16aa874a2f30d924fa450'),
    ('@jetbrains/icons', '5.26.0', '4b2fad63e00c4eaac382937a788dba17359257ef58d719785be60253034e0472'),
    ('@strapi/icons', '2.8.0', '2c54026cabdfa212a127403259e28a3fc5f6521cb4f25e260abe3035474b6e59'),
    ('@charcoal-ui/icons', '6.7.0', '9a49d695b82bd2bbe2458542f597654259c8b391b024d4df7c4c1f299baf46ca'),
    ('@heathmont/moon-icons', '10.7.4', '0e4fafe32d6ff98a7fdaf292eafd05dc2e5f0346a1799dff119fd16a158bcd84'),
    ('ionicons', '2.0.1', 'a452fed969dd248eb20d555127d3e155d73ecde7cc0b09f9aab3faed142010ab'),
    ('ionicons', '4.6.3', '52efa25dfd51022c30d86d70a50db49fd8edd5267970443bc2d0bf7962ed726a'),
    ('@fortawesome/fontawesome-free', '5.15.4', '6d890608585d48f50f6434a90ed3f581e76d360edb26800dba2f782ef3e77e11'),
    ('maki', '2.1.0', '9f6f9c61ce1fe9cd9ce9acb7e5c0f28ff70923d24a97770f8a6c253ba3a690bf'),
    ('@ui5/webcomponents-icons', '2.29.0', '10d583d417880e5c622d912bc0c73bf875cd4743589db12ea680c8370732ad86'),
    ('@ui5/webcomponents-icons-tnt', '2.29.0', '683c11d623b12d4fc65a80f80a96fcacb099215d43eef1a9b9e133252d228a2f'),
    ('@skbkontur/icons', '2.1.3', 'f966212bc51a83015c6d2f1fc01bc8959060ac78026e0ab284aee87c9cc0cbbc'),
    ('@alfalab/icons-glyph', '2.296.2', 'e3e3f9612d7bff8f492e0dfceafec870b432ccb361a92ce6a259fe3150da9670'),
    ('@trimble-oss/modus-icons', '1.21.0', '8ccbd8338d90a80d72ef7261da6fec67cc79a466d8ca16d5bdf54f17860c23b5'),
    ('@primer/octicons', '19.44.0', 'ad1d76770de6a9b041a4c7e669669ccac3663b6529ff0a241245c049af5f484f'),
    ('@fontsource-variable/noto-emoji', '6.0.0', '0b46362a9e14e4629cc2d0cf22427f0738eb5d863b5e5f22a68dbe45532fa9f5'),
    ('npmap-symbol-library', '2.5.0', 'aae5f91a604d8c53e4f5391d5b0a823b048ac0490e5cfe159d4a7307e0ee34c2'),
    ('@vkontakte/icons', '3.86.0', 'bac01452571393de9d0a3da6eacb3f0a9b09b26725eda9f2c1522b94c0cc6509'),
    ('@icon/linea-basic', '1.0.0-alpha.4', '52a01ffefe672ea23c88b779fca19bc4dd9c0cd67dc46a8684300323b3b7c3a5'),
    ('@icon/map-icons', '3.0.3-alpha.3', 'a3180643f205275bbaac0ffe117901f00fdfcfcef2cd4c8fcc83d36cf9f7daae'),
    ('@atlaskit/icon', '38.5.1', 'dc1d715d07fa0d3ae469a8ea64902b31a414c6787af1e2b81cf3ee3f4163055f'),
    ('@contentful/f36-icons', '6.37.2', '8159637f21b941e872cb7953e2712791bbea9b853fa9f572d441049a2da2ae9a'),
    ('material-symbols', '0.51.0', '8d778dd5a7f6636f0aad9d32d9d8b3a385d1107716527f7915c6891ba6161dee'),
]
D = WORK + '/packages/'
THUMBS = WORK + '/thumbs/'
NEW = {}


def download():
    for name, version, sha in PACKAGES:
        d = D + name.replace('@', '').replace('/', '_') + ('-' + version if name == 'ionicons' else '')
        if os.path.exists(d): continue
        url = f'https://registry.npmjs.org/{name}/-/{name.split("/")[-1]}-{version}.tgz'
        with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'npm'}), timeout=60) as r: b = r.read()
        if hashlib.sha256(b).hexdigest() != sha: raise SystemExit(f'{url}: another file than on 2026-12-29')
        os.makedirs(d)
        with tarfile.open(fileobj=io.BytesIO(b)) as t:
            t.extractall(d, members=[m for m in t.getmembers() if m.isfile() and m.size < 6e6 and (m.name.lower().endswith(('.svg', '.ttf', '.woff2', '.json', '.js')) or 'licen' in m.name.lower())], filter='data')
        print(name, version, '%.1f MB' % (len(b)/1e6), flush=True)


def save(n,ic,lic,title,w=24): NEW[n]=dict(name=title,license=dict(spdx=lic),total=len(ic)); json.dump(dict(prefix=n,width=w,height=w,icons=ic),open(WORK+'/sets/'+n+'.json','w')); print(n,len(ic))
def one(f):
    s=open(f,encoding='utf8',errors='replace').read(); s=re.sub(r'<\?xml.*?\?>|<!DOCTYPE.*?(\]\s*)?>|<!--.*?-->','',s,flags=re.S)
    r=ET.fromstring(s); vb=r.get('viewBox'); v=[float(x) for x in re.split(r'[ ,]+',vb.strip())] if vb else [0,0,float(re.match(r'[\d.]+',r.get('width','24'))[0]),float(re.match(r'[\d.]+',r.get('height','24'))[0])]
    css={}
    for e in r.iter():
        if e.tag.endswith('style') and e.text:
            for a,b in re.findall(r'\.([\w-]+)\s*\{([^}]*)\}',e.text): css[a]=css.get(a,'')+';'+b
    for e in list(r.iter()):
        if css and e.get('class') in css: e.set('style',(e.get('style') or '')+css[e.get('class')])
    at={k:r.get(k) for k in('fill','stroke','stroke-width','stroke-linecap','stroke-linejoin','fill-rule') if r.get(k)}
    b=''.join(ET.tostring(e,encoding='unicode') for e in r); b=re.sub(r'xmlns(:\w+)?="[^"]*"','',b); b=re.sub(r'<(/?)\w+:',r'<\1',b); b=re.sub(r'\s\w+:(\w+)=',r' \1=',b)
    if at: b='<g '+' '.join(f'{k}="{v_}"' for k,v_ in at.items())+'>'+b+'</g>'
    return dict(body=b,left=v[0],top=v[1],width=v[2],height=v[3])
def svgs(n,pat,lic,title,name=lambda f:os.path.basename(f)[:-4]):
    ic={}
    for f in sorted(glob.glob(D+pat,recursive=True)):
        try: ic[name(f)]=one(f)
        except Exception as e: pass
    save(n,ic,lic,title)
def js(n,pat,lic,title):
    ic={}
    for f in sorted(glob.glob(D+pat,recursive=True)):
        s=open(f,encoding='utf8',errors='replace').read(); d=re.findall(r'\bd:\s*"([^"]+)"',s); m=re.search(r'viewBox:\s*"([^"]+)"',s); k=os.path.basename(f)[:-3]
        if not d or 'svg' in k.lower(): continue
        if m: v=[float(x) for x in m[1].split()]
        else: z=re.search(r'(\d\d)$',k); q=float(z[1]) if z else 24; v=[0,0,q,q]
        ic[re.sub(r'(?<=[a-z])(?=[A-Z0-9])','-',k).lower()]=dict(body=''.join(f'<path fill-rule="evenodd" d="{x}"/>' for x in d),left=v[0],top=v[1],width=v[2],height=v[3])
    save(n,ic,lic,title)
def font(n,path,lic,title,loc=None):
    f=TTFont(path)
    if loc: f=instancer.instantiateVariableFont(f,loc)
    gs=f.getGlyphSet(); u=f['head'].unitsPerEm; ic={}; cm={}
    for c,g in f.getBestCmap().items(): cm.setdefault(g,c)
    for g in f.getGlyphOrder():
        p=SVGPathPen(gs); gs[g].draw(TransformPen(p,(1,0,0,-1,0,u))); d=p.getCommands()
        if d: ic[(g if not re.match(r'(uni|u|glyph)[0-9A-F]+$',g) else '')+('-%x'%cm[g] if g in cm else '')or g]=dict(body=f'<path d="{d}"/>',left=-u*.2,top=-u*.2,width=u*1.4,height=u*1.4)
    save(n,ic,lic,title)


def convert():
    os.makedirs(WORK + '/sets', exist_ok=True)
    nb=lambda f:os.path.basename(f)[:-4]
    svgs('x-atlas','vectopus_atlas-icons/**/*.svg','ISC','Atlas'); svgs('x-siemens','siemens_ix-icons/**/*.svg','MIT','Siemens IX')
    svgs('x-brightlayer','brightlayer-ui_icons-svg/**/*.svg','BSD-3-Clause','Brightlayer UI'); svgs('x-spectrum','adobe_spectrum-css-workflow-icons/**/*.svg','Apache-2.0','Adobe Spectrum Workflow',lambda f:f.split(os.sep)[-2]+'-'+nb(f))
    svgs('x-jetbrains','jetbrains_icons/**/*.svg','Apache-2.0','JetBrains Ring'); svgs('x-ion2','ionicons-2.0.1/**/*.svg','MIT','Ionicons 2'); svgs('x-ion4','ionicons-4.6.3/**/svg/*.svg','MIT','Ionicons 4')
    svgs('x-maki2','maki/**/*.svg','CC0-1.0','Maki 2'); svgs('x-ui5','ui5_webcomponents-icons/**/*.svg','Apache-2.0','SAP UI5',lambda f:f.split(os.sep)[-2]+'-'+nb(f)); svgs('x-ui5tnt','ui5_webcomponents-icons-tnt/**/*.svg','Apache-2.0','SAP UI5 TNT',lambda f:f.split(os.sep)[-2]+'-'+nb(f))
    svgs('x-modus','trimble-oss_modus-icons/**/*.svg','MIT','Trimble Modus',lambda f:f.split(os.sep)[-2]+'-'+nb(f)); svgs('x-octicon','primer_octicons/**/*.svg','MIT','Octicons'); svgs('x-nps','npmap-symbol-library/package/src/standalone/*-black-30.svg','PD-check','NPMap')
    svgs('x-vk','vkontakte_icons/**/*.svg','MIT','VK Icons',lambda f:nb(f)); svgs('x-linea','icon_linea-basic/**/*.svg','linea-check','Linea'); svgs('x-mapicons','icon_map-icons/**/*.svg','ISC','Map Icons'); svgs('x-atlaskit','atlaskit_icon/**/*.svg','Apache-2.0','Atlaskit')
    kon={}
    for f in sorted(glob.glob(D+'skbkontur_icons/package/icons/*64.js')):
        t=open(f).read(); m=re.search(r's\((\d+), (\[.*?\]|"[^"]*")',t,re.S)
        if m: kon[re.sub(r'(?<=[a-z])(?=[A-Z0-9])','-',os.path.basename(f)[4:-3]).lower()]=dict(body=''.join(f'<path fill-rule="evenodd" d="{x}"/>' for x in re.findall(r'"([^"]+)"',m[2])),left=0,top=0,width=int(m[1]),height=int(m[1]))
    save('x-kontur',kon,'MIT','Kontur'); js('x-alfa','alfalab_icons-glyph/**/*.js','MIT','Alfa'); js('x-charcoal','charcoal-ui_icons/**/*.js','Apache-2.0','Charcoal')
    for a in('solid-900','regular-400'):
        f=[x for x in glob.glob(D+'fortawesome_fontawesome-free/**/fa-'+a+'.*',recursive=True) if x.endswith(('.ttf','.woff2'))]
        if f: font('x-fa5-'+a.split('-')[0],sorted(f)[0],'OFL-1.1','Font Awesome 5 Free font '+a)
    f=glob.glob(D+'fontsource-variable_noto-emoji/**/*.woff2',recursive=True); print(f)
    for x in f:
        if 'emoji-wght' in x:
            for w in(300,500,700): font(f'x-notoemoji{w}',x,'OFL-1.1',f'Noto Emoji {w}',{'wght':w})
    KEEP=re.compile(r'fire|flame|heat|burn|hand|palm|pan_tool|stop|power|switch|refresh|cached|sync|autorenew|loop|restart|replay|undo|restore|history|rotate|calendar|event|schedule|date|memory|chip|developer_board|cable|conversion|route|water|drop|humidity|opacity|invert|snow|ac_unit|cool|bluetooth|wifi|grid|dashboard|apps|widgets|category|add|cancel|close|menu|chevron|arrow_back|arrow_forward|brightness|cloud|boiler|orbit|radiator|planet|link|thermo|settings_input|clock|timer|square|crop|dehaze|reorder|stroke|contrast|remote|sensor',re.I)
    DROP=re.compile(r'(_off|_alert|_lock|_disabled|_add|_check)(\.fill)?$')
    for st in('outlined','rounded','sharp'):
        path=D+'material-symbols/package/material-symbols-'+st+'.woff2'
        for fill in(0,1):
            for w in(100,300,500,700):
                for op in(20,48):
                    try: f=instancer.instantiateVariableFont(TTFont(path),dict(FILL=fill,wght=w,opsz=op,GRAD=0))
                    except Exception as e: print(st,fill,w,op,repr(e)[:200]); continue
                    gs=f.getGlyphSet(); u=f['head'].unitsPerEm; ic={}
                    for g in f.getGlyphOrder():
                        if not KEEP.search(g) or DROP.search(g): continue
                        p=SVGPathPen(gs); gs[g].draw(p); d=p.getCommands()
                        if d: ic[re.sub('[_.]','-',g)]=dict(body=f'<path transform="matrix(1 0 0 -1 0 {u})" d="{d}"/>',left=-u*.2,top=-u*.2,width=u*1.4,height=u*1.4)
                    save(f'x-ms-{st}-f{fill}-w{w}-o{op}',ic,'Apache-2.0',f'Material Symbols {st} fill {fill} weight {w} size {op}')
    json.dump(NEW,open(WORK+'/sets.json','w'),indent=1)
    COL.update(NEW)


def thumb(sh, n=24):
    b = bbox(sh)
    if b is None: return None
    k = n/max(b[2]-b[0], b[3]-b[1], 1); return render(sh, (k, 0, 0, k, n/2-k*(b[0]+b[2])/2, n/2-k*(b[1]+b[3])/2), n)
def work(p):
    if os.path.exists(THUMBS + p + '.npz'): return p, 0, 0
    d = iconset(p); W, H = d.get('width', 16), d.get('height', 16); K, A = [], []; bad = 0
    for k, v in d['icons'].items():
        try: a = thumb(parse(v['body'], (v.get('left', 0), v.get('top', 0), v.get('width', W), v.get('height', H)))[0])
        except Exception: bad += 1; continue
        if a is None: bad += 1; continue
        K.append(p + ':' + k); A.append((a*255).astype(np.uint8))
    if K: np.savez(THUMBS + p + '.npz', k=np.array(K), a=np.array(A))
    return p, len(K), bad


def thumbs(jobs):
    os.makedirs(THUMBS, exist_ok=True); t = time.time(); todo = sorted((p for p in allowed() if not os.path.exists(THUMBS + p + '.npz')), key=lambda p: -COL[p].get('total', 0))
    with multiprocessing.Pool(jobs) as pool:
        for p, n, bad in pool.imap_unordered(work, todo):
            if bad > 20: print(p, n, 'icons,', bad, 'not readable')
    print(len(os.listdir(THUMBS)), 'sets, %.0f s' % (time.time()-t))
