"""The 13 icons whose true source is known: score of the source's picture (78 pixels, from the page of the source) beside the best free icon of the search.

The source must win wherever the drawing is distinctive. For arrows, menu lines and the plus sign a free vector icon may score as well as the small picture.
"similar" are icons that look alike but are not the source."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drawing import *

im=np.asarray(Image.open(REFERENCE+'/screens/icon-sources.png').convert('L'),float)
left='arrow_left arrow_right menu_wifi menu_schedule icon_heat icon_refresh icon_menu icon_manual menu_reset icon_add icon_off sensor_external'.split()
pos={n:(200,32+122*i) for i,n in enumerate(left)}; pos['menu_display']=(950,32)
sim={n:(950,32+122*i) for i,n in enumerate(['menu_display','icon_delete','icon_water','menu_sysinfo','sensor_bluetooth','icon_cool','sensor_builtin'])}; del sim['menu_display']
def pic(x,y):
    q=im[y:y+82,x-1:x+82]; bg=np.median(q[:3]); return np.clip((q-bg)/(255-bg),0,1).astype(np.float32)
def fitpic(a,T):
    x0,y0,x1,y1=ink_box(a,.12); H,W=T.a.shape; best=None; big=Image.fromarray((nd.zoom(a,4,order=1).clip(0,1)*255).astype('uint8'))
    def val(p):
        bx=T.box; w,h=(bx[2]-bx[0])*p[0],(bx[3]-bx[1])*p[1]; cx,cy=(bx[0]+bx[2])/2+p[2],(bx[1]+bx[3])/2+p[3]; kx,ky=(x1-x0)*4/w,(y1-y0)*4/h
        z=big.transform((W*8,H*8),Image.AFFINE,(kx/8,0,x0*4-(cx-w/2)*kx,0,ky/8,y0*4-(cy-h/2)*ky),Image.BILINEAR); b=np.asarray(z.resize((W,H),Image.BOX),np.float32)/255; return float(T.measure(b)['score']),b
    p=[1.,1.,0.,0.]; best,b=val(p); st=1.
    while st>.1:
        mv=False
        for i in range(4):
            for s in (1,-1):
                q=list(p); q[i]+=s*st*(.03 if i<2 else .5); v,z=val(q)
                if v<best-1e-3: best,b,p,mv=v,z,q,True
        if not mv: st/=2
    return best,b
def proof():
    for kind,D in (('found',pos),('similar',sim)):
        for n,(x,y) in D.items():
            T=Target(org(n)); v,b=fitpic(pic(x,y),T); oth=[]
            g=f'{WORK}/results/search_{n}.json'
            if os.path.exists(g): oth+=[(r[0],r[1]) for r in json.load(open(g))]
            oth.sort(); m=T.measure(b); print('%-8s%-17s source %5.1f (area %.1f line %.2f far %.1f topo %s/%s)   best other: %s'%(kind,n,v,m['area'],m['line'],m['far'],m['topo'],T.topo,['%.1f %s'%o for o in oth[:2]]))
