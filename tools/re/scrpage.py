#!/usr/bin/env python3
"""The original's screen (scrsim.Scr) with names for its elements and one call that puts it
into a described input state.

    from scrpage import Page
    u = Page()                                   # built, first page drawn, normal values
    u.show({'settings':{'roomSp':21.5},'do':[['tap','menu_button']]})
    u.where('heating_plus'), u.elements()        # position; everything visible with text, value and style
Used by gen_vectors_05d.py (vectors and reference pictures) and verify_screen_assets.py.
Needs LVGL_DIR = folder of the public LVGL 8.4.0 source (names of the style properties).
"""
import os, sys, re, json, struct, calendar, time
sys.dont_write_bytecode=True
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from scrsim import Scr, DISP, APP, WIFI, BLE
from xtsim import sx, M
# one name for each global variable of the user interface, from 0x3fca82c4 downwards in steps of 4.
NAMES='''screen bar bar_address_box bar_address bar_icons bar_wifi bar_bluetooth bar_opentherm content page_heating heating_ring heating_modes heating_heat heating_manual heating_off
heating_step_box heating_minus heating_minus_text heating_plus heating_plus_text heating_room heating_status heating_target page_water water_ring water_modes water_on water_off water_step_box
water_minus water_minus_text water_plus water_plus_text water_temperature water_status water_target page_sensor sensor_panel sensor_title_box sensor_title sensor_tiles sensor_builtin sensor_builtin_icon
sensor_builtin_text sensor_external sensor_external_icon sensor_external_text sensor_mqtt sensor_mqtt_icon sensor_mqtt_text sensor_bluetooth sensor_bluetooth_icon sensor_bluetooth_text sensor_ble_row
sensor_ble_list sensor_ble_scan_box sensor_ble_scan page_schedule schedule_panel schedule_title_box schedule_switch schedule_title schedule_days schedule_mo schedule_sample_row schedule_sample_time
schedule_sample_temperature schedule_sample_delete schedule_tu schedule_we schedule_th schedule_fr schedule_sa schedule_su schedule_add_box schedule_add form form_page form_days form_mo form_tu form_we form_th
form_fr form_sa form_su form_values form_ring form_temperature form_hour form_colon form_minute form_buttons form_add form_add_text form_cancel form_cancel_text page_wifi wifi_panel wifi_title_box
wifi_title wifi_row wifi_list wifi_scan_box wifi_scan wifi_password wifi_keyboard page_display display_panel display_title_box display_title display_active_text display_active_row display_active
display_active_value display_dimmed_text display_dimmed_row display_dimmed display_dimmed_value display_dim_row display_dim_text display_dim_box display_dim_minus display_dim_minus_text display_dim_time
display_dim_plus display_dim_plus_text display_off_row display_off_text display_off_box display_off_minus display_off_minus_text display_off_time display_off_plus display_off_plus_text page_info
info_panel info_title_box info_title info_lines info_sleep_row info_sleep info_sleep_text page_reset reset_panel reset_title_box reset_title reset_buttons reset_all reset_all_text reset_wifi
reset_wifi_text reset_config reset_config_text reset_restart reset_restart_text page_menu1 menu_heating menu_heating_ring menu_heating_room menu_heating_target menu_heating_text menu_water
menu_water_ring menu_water_temperature menu_water_target menu_water_text menu_sensor menu_sensor_text menu_sensor_icon menu_schedule menu_schedule_text menu_schedule_icon page_menu2 menu_wifi
menu_wifi_text menu_wifi_signal menu_wifi_name menu_display menu_display_text menu_display_icon menu_info menu_info_text menu_info_icon menu_reset menu_reset_text menu_reset_icon menu_button
menu_previous menu_next'''.split()
VAR={n:0x3fca82c4-4*i for i,n in enumerate(NAMES)}                              
IMAGES={0x3c16fce0:'icon_cool',0x3c17197c:'sensor_bluetooth',0x3c174988:'sensor_builtin',0x3c177994:'sensor_external',0x3c17a9a0:'sensor_mqtt',0x3c17d9ac:'icon_delete',0x3c190ac0:'menu_display',
 0x3c193acc:'menu_reset',0x3c196ad8:'menu_schedule',0x3c199ae4:'menu_sysinfo',0x3c19caf0:'menu_wifi',0x3c1c3e90:'arrow_right',0x3c1c635c:'arrow_left',0x3c1c8828:'icon_add',0x3c1ca334:'bar_bluetooth',
 0x3c1ca640:'icon_heat',0x3c1cc14c:'icon_manual',0x3c1cdc58:'icon_menu',0x3c1cf764:'icon_off',0x3c1d1270:'bar_opentherm',0x3c1d157c:'icon_refresh',0x3c1d3088:'icon_water',0x3c1d4b94:'bar_wifi',0x3c1d4ea0:'unused_64'}
FONTS={0x3c1e07ec:'text_14',0x3c1e3d30:'text_20',0x3c1e9250:'text_26',0x3c1f12cc:'text_32',0x3c1fc618:'text_36',0x3c20a64c:'text_38',0x3c19fafc:'digits_large'}
STATES={1:'checked',2:'focused',4:'focus_key',8:'edited',0x10:'hovered',0x20:'pressed',0x40:'scrolled',0x80:'disabled'}
PARTS=['main','scrollbar','indicator','knob','selected','items','ticks','cursor','custom']
FLAGS=['hidden','clickable','click_focusable','checkable','scrollable','scroll_elastic','scroll_momentum','scroll_one','scroll_chain_hor','scroll_chain_ver','scroll_on_focus','scroll_with_arrow','snapable','press_lock',
 'event_bubble','gesture_bubble','adv_hittest','ignore_layout','floating','overflow_visible','?','?','?','?','layout_1','layout_2','widget_1','widget_2','user_1','user_2','user_3','user_4']
ALIGN=['default','top_left','top_mid','top_right','bottom_left','bottom_mid','bottom_right','left_mid','right_mid','center','out_top_left','out_top_mid','out_top_right','out_bottom_left','out_bottom_mid','out_bottom_right',
 'out_left_top','out_left_mid','out_left_bottom','out_right_top','out_right_mid','out_right_bottom']
FLOW={0:'row',1:'column',4:'row_wrap',5:'column_wrap',8:'row_reverse',9:'column_reverse'}
FLEX=['start','end','center','space_evenly','space_around','space_between']
WIDGET={0x3c21a140:'dropdown_list',0x3c21a1cc:'roller_label'}
FLEXP={113:'flex_flow',114:'flex_main_place',115:'flex_cross_place',116:'flex_track_place',117:'flex_grow'}
_P={}
def props():
    """{number: name} of the style properties and the numbers of those that children inherit, from the public LVGL source"""
    if not _P:
        d=os.environ.get('LVGL_DIR',''); f=os.path.join(d,'src/misc/lv_style.h')
        if not d or not os.path.exists(f): raise SystemExit('set LVGL_DIR to a copy of the LVGL 8.4.0 source')
        x=[(a.lower(),int(n),fl or '') for a,n,fl in re.findall(r'LV_STYLE_(\w+)\s*=\s*(\d+)( *\|[^,]*)?,',open(f).read())]
        _P.update(name={n:a for a,n,_ in x if n<113}); _P['name'].update(FLEXP)
        c=open(os.path.join(d,'src/misc/lv_style.c')).read(); q=c[c.index('lv_style_builtin_prop_flag_lookup_table'):]; q=q[:q.index('};')]
        _P['inherit']={n for a,n,_ in x if n<113 and re.search(r'\[LV_STYLE_'+a.upper()+r'\]\s*=[^,]*LV_STYLE_PROP_INHERIT',q)}
    return _P
def rgb(c): return '#%02x%02x%02x'%((c>>11)*255//31,(c>>5&63)*255//63,(c&31)*255//31)
def coord(v):
    v&=0xffff
    if v>>13==1: p=v&0x1fff; return 'content' if p==2001 else f'{p if p<=1000 else 1000-p}%'
    return v-65536 if v>>15 else v
def selname(x): p=x>>16; return ('any' if p==15 else PARTS[p])+''.join('+'+STATES[b] for b in STATES if x&b)
def value(q,v):
    n=props()['name'].get(q,str(q))
    if n.endswith('color'): return rgb(v&0xffff)
    if n in('width','height','x','y','min_width','max_width','min_height','max_height','translate_x','translate_y','radius') or n.startswith('pad_'): return coord(v)
    if n=='align': return ALIGN[v]
    if n=='flex_flow': return FLOW[v]
    if n in('flex_main_place','flex_cross_place','flex_track_place'): return FLEX[v]
    if n=='layout': return {0:'none',1:'flex',2:'grid'}.get(v,v)
    if n=='text_font': return FONTS.get(v,hex(v))
    if n in('bg_img_src','arc_img_src'): return IMAGES.get(v,hex(v)) if v else None
    if n in('anim','transition','color_filter_dsc'): return 'theme' if v else None
    return sx(v,32)
BASE=dict(settings=dict(chMode='heat',roomSp=21.5,dhwSp=55.0),values=dict(room=20.62,flow=46.3,dhw=48.24),flags=dict(coolcap=0,fault=0,service=0,heating=1,flame=1,cooling=0,sensor_ok=1,sensor_hold=0),
 opentherm='ok',limits=dict(max_tset=80,ch_upper=80,ch_max=0),fault_code=0,asf=0,mqtt=dict(configured=0,connected=0,started=0,error=''),network=dict(ip='192.168.1.50',setup_ip=None,ssid='Home',connected=1),
 ble=dict(rssi=-61,battery_mv=2950,battery_pct=87,received=97,lost=3,counted=1,scanning=0,found=[]),wifi_scan=None,time='2026-01-14T18:24:00',uptime_s=93784)
class Page(Scr):
    SETTLE=1000
    def __init__(k):
        super().__init__(); k.link='ok'
        def stf(s,a):                                                              # strftime with the C library's result
            f=s.cstr(a[2]); t=[sx(s.rd(a[3]+4*i),32) for i in range(9)]; b=time.strftime(f,(t[5]+1900,t[4]+1,t[3],t[2],t[1],t[0],(t[6]-1)%7,t[7]+1,t[8])).encode()+b'\0'
            s.wb(a[0],b[:a[1]]); return len(b)-1
        k.s.hooks[0x4211bcbc]=stf
        k.apply(BASE); k.tz(k.val('tz')); k.run(1200); k.base=k.snap()
    def string(k,p,t):                                                             # std::string at p
        b=t.encode(); q=p+8 if len(b)<16 else k.alloc(len(b)+1); k.s.wb(q,b+b'\0'); k.s.wr(p,q); k.s.wr(p+4,len(b))
        if len(b)>=16: k.s.wr(p+8,len(b))
    def apply(k,d):
        s=k.s
        if 'settings' in d:
            k.set(**d['settings'])
            if 'tz' in d['settings']: k.tz(d['settings']['tz'])
        if 'values' in d: k.ctl(**{a:float(b) for a,b in d['values'].items()})
        if 'flags' in d: k.ctl(**d['flags'])
        if 'opentherm' in d: k.link=d['opentherm']; k.linkset()
        if 'limits' in d: [s.wr(APP+8+o,d['limits'][n],1) for n,o in(('max_tset',0x2d),('ch_upper',0x2e),('ch_max',0x80)) if n in d['limits']]
        if 'fault_code' in d: s.wr(APP+8+0x2b,d['fault_code'],1)
        if 'asf' in d: s.wr(APP+8+0x2c,d['asf'],1)
        if 'mqtt' in d:
            q=s.rd(APP+4); m=d['mqtt']; [s.wr(q+o,m[n],1) for n,o in(('configured',0x98),('connected',0x99),('started',0x9a)) if n in m]
            if 'error' in m: k.string(q+0xb4,m['error'])
        if 'network' in d:
            n=d['network']; ip=lambda t:0 if not t else struct.unpack('<I',bytes(map(int,t.split('.'))))[0]
            if 'ip' in n: k.sta=ip(n['ip'])
            if 'setup_ip' in n: k.ap=ip(n['setup_ip'])
            if 'ssid' in n: k.ssid=n['ssid']                                       # None: reading the configuration fails
            if 'connected' in n: k.connected=bool(n['connected'])
        if 'ble' in d:
            b=d['ble']
            for n,(f,z) in dict(received=(0x170,4),lost=(0x174,4),scanning=(0x29,1),battery_mv=(8,2),battery_pct=(0xa,1),counted=(0x1c,1)).items():
                if n in b: s.wr(BLE+f,b[n],z)
            if 'rssi' in b: s.wr(BLE+0xc,b['rssi']&M)
            if 'found' in b:
                s.wr(BLE+0x15c,len(b['found']))
                for i,t in enumerate(b['found']): s.wb(BLE+0x44+28*i+9,t.encode().ljust(19,b'\0'))   # the address text is at offset 9 of the entry
        if 'wifi_scan' in d:
            w=d['wifi_scan']
            if w is None: s.wr(WIFI+0x16,0,2)
            elif w=='running': s.wr(WIFI+0x16,0xffff,2)
            elif w=='failed': s.wr(WIFI+0x16,0xfffe,2)
            else:                                                                  # list of network names
                p=k.alloc(28*len(w)+4); [k.string(p+28*i,t) for i,t in enumerate(w)]
                s.wr(WIFI+0x18,p); s.wr(WIFI+0x1c,p+28*len(w)); s.wr(WIFI+0x20,p+28*len(w)); s.wr(WIFI+0x16,len(w),2); s.wr(WIFI+0x24,s.rd(WIFI+0x24) or 1)
        if 'time' in d: k.unix=0 if d['time'] is None else calendar.timegm(time.strptime(d['time'],'%Y-%m-%dT%H:%M:%S'))-3600   # local winter time, zone CET
        if d.get('schedule_pass'):                                                 # the original's schedule service finds the next point; it looks every 20 s
            n=s.now; k.schedule(); s.now=n+20001; k.schedule(); s.now=n
        if 'uptime_s' in d: s.now=d['uptime_s']*1000; k.linkset(); s.wr(DISP+0x40,s.now)
    def snap(k): return super().snap(),(k.sta,k.ap,k.ssid,k.connected,k.link)
    def restore(k,x): super().restore(x[0]); k.sta,k.ap,k.ssid,k.connected,k.link=x[1]
    def linkset(k):                                                                # answers of the boiler: ok, silent (5 s), lost (61 s), never
        s=k.s; s.wr(APP+8+0x8c,int(k.link!='never'),1); s.wr(APP+8+0x90,{'ok':s.now,'silent':s.now-5000,'lost':s.now-61000,'never':0}[k.link]&M)
    def frame(k,ms=None):
        if getattr(k,'link',None)=='ok': k.linkset()
        super().frame(ms)
    # ---- elements
    def obj(k,n):
        if n=='heating_cool': return k.s.rd(DISP+0x4c)
        p,*r=n.split('/'); o=k.s.rd(VAR[p])
        for x in r: o=k.children(o)[int(x)]
        return o
    def box(k,o): x1,y1,x2,y2=struct.unpack('<4h',k.s.rb(o+20,8)); return x1,y1,x2-x1+1,y2-y1+1
    def where(k,n): x,y,w,h=k.box(k.obj(n)); return x+w//2,y+h//2
    def do(k,acts):
        at=lambda x:k.where(x) if isinstance(x,str) else x
        for n,*a in acts:
            if n=='tap': k.tap(*at(a[0]))
            elif n=='press': k.press(*at(a[0]),ms=a[1] if len(a)>1 else 120)
            elif n=='lift': k.lift(a[0] if a else 400)
            elif n=='wait': k.run(a[0])
            elif n=='key': k.tap(*k.key(k.obj(a[0]),a[1]))                         # key of a keyboard or tab of a tab view (its button matrix)
            elif n=='state': k.apply(a[0])
            else: raise ValueError(n)
    def show(k,d):
        k.restore(k.base); k.apply({a:b for a,b in d.items() if a!='do'}); k.run(120); k.do(d.get('do',[])); k.run(d.get('settle',k.SETTLE))
    # ---- reading
    def raw(k,p):
        r=bytearray()
        while p and (c:=k.s.rd(p+len(r),1)): r.append(c)
        return bytes(r)
    def kind(k,o): c=k.s.rd(o); return WIDGET.get(c) or k.CLS.get(c,hex(c))
    def names(k): r={k.s.rd(v):a for a,v in VAR.items()}; r[k.s.rd(DISP+0x4c)]='heating_cool'; return r
    def walk(k,o=None,n='screen',parent=None,rev=None):
        """(id, object, parent id) of every element in drawing order; elements without a variable are called <parent>/<index>"""
        o=o or k.s.rd(VAR['screen']); rev=rev or k.names()
        yield n,o,parent
        for i,c in enumerate(k.children(o)): yield from k.walk(c,rev.get(c) or f'{n}/{i}',n,rev)
    def styles(k,o):
        """[(selector, set on the element itself?, belongs to a running transition?, {property number: raw value})] in LVGL's order of search"""
        s=k.s; st=s.rd(o+12); L=[]
        for i in range(s.rd(o+34,2)>>4&63):
            p,x=s.rd(st+8*i),s.rd(st+8*i+4); v,p1,c=s.rd(p),s.rd(p+4,2),s.rd(p+7,1); e={}
            if p1==0xffff:                                                         # constant style: pairs of property and value
                while (q:=s.rd(v,2)): e[q&0x3fff]=s.rd(v+4); v+=8
            elif c==1: e[p1&0x3fff]=v
            else: e={s.rd(v+4*c+2*j,2)&0x3fff:s.rd(v+4*j) for j in range(c)}
            L.append((x&0xffffff,x>>24&1,x>>25&1,e))
        return L
    def setstyles(k,o):
        r={}
        for x,loc,tra,e in k.styles(o):
            if loc and not tra: r.setdefault(selname(x),{}).update({props()['name'].get(q,str(q)):value(q,v) for q,v in e.items()})
        return r
    def resolved(k,o,part=0,state=None,raw=False):
        """every property that some style sets for this part: LVGL's rules (states weigh by number, first found wins; text and similar come from the parent)"""
        s=k.s; st0=s.rd(o+32,2) if state is None else state; r={}
        for x,loc,tra,e in k.styles(o):
            if (x>>16)!=part or (x&0xffff)&~st0: continue
            for q,v in e.items():
                w=1<<20 if tra else x&0xffff
                if q not in r or w>r[q][0]: r[q]=(w,v)
        r={q:v for q,(w,v) in r.items()}
        up=s.rd(o+4) if part==0 else o
        if up:
            for q,v in k.resolved(up,0,None,True).items():
                if q in props()['inherit'] and q not in r: r[q]=v
        return r if raw else {props()['name'].get(q,str(q)):value(q,v) for q,v in sorted(r.items())}
    def content(k,o,t):
        """what the element shows, by kind of widget"""
        s=k.s; h=lambda f,n=2:sx(s.rd(o+f,n),8*n); u=lambda b:b.decode('utf8','replace'); r={}; img=lambda p:IMAGES.get(p,hex(p)) if p else None
        if t in('label','checkbox'): r['text']=u(k.raw(s.rd(o+36)))
        elif t=='arc': r.update(value=h(46),min=h(48),max=h(50),indicator=[h(38),h(40)],track=[h(42),h(44)],rotation=h(36))
        elif t in('slider','bar'): r.update(value=h(36,4),min=h(40,4),max=h(44,4))
        elif t=='img': r['image']=img(s.rd(o+36)); r.update({'angle':h(48)} if h(48) else {})
        elif t=='imgbtn': r['image']=img(s.rd(o+36))
        elif t=='dropdown': r.update(options=u(k.raw(s.rd(o+48))).split('\n'),selected=s.rd(o+54,2),open=not k.hidden(s.rd(o+36)))
        elif t=='roller': r.update(options=s.rd(o+36,2),selected=s.rd(o+38,2))
        elif t=='textarea': r.update(placeholder=u(k.raw(s.rd(o+40))),max_length=s.rd(o+56))
        elif t=='spinbox': r.update(value=h(100,4),min=h(108,4),max=h(104,4),step=h(112,4))
        elif t=='tabview': r['tab']=s.rd(o+42,2)
        if t=='keyboard': r['mode']=s.rd(o+60,1)
        if t in('btnmatrix','keyboard'): r['buttons']=k.buttons(o)
        return r
    def buttons(k,o):
        """button matrix: list of rows, each [text, control bits, box on the screen]"""
        s=k.s; m,a,c=s.rd(o+36),s.rd(o+40),s.rd(o+44); x0,y0,_,_=k.box(o); R=[[]]; i=j=0
        while (x:=k.raw(s.rd(m+4*i))):
            if x==b'\n': R.append([])
            else: x1,y1,x2,y2=struct.unpack('<4h',s.rb(a+8*j,8)); R[-1].append([x.decode('utf8','replace'),s.rd(c+2*j,2),[x0+x1,y0+y1,x2-x1+1,y2-y1+1]]); j+=1
            i+=1
        return R
    def key(k,o,t):
        for r in k.buttons(o):
            for x,c,(a,b,w,h) in r:
                if x==t: return a+w//2,b+h//2
        raise KeyError(t)
    def elements(k):
        """[(description, object, kind)] of all elements that are not hidden, in drawing order"""
        out=[]; hid=set()
        for n,o,p in k.walk():
            if p in hid or k.hidden(o): hid.add(n); continue
            t=k.kind(o); st=k.s.rd(o+32,2); e=dict(id=n,box=list(k.box(o))); a=[STATES[b] for b in STATES if st&b]
            if a: e['state']=a
            e.update(k.content(o,t)); out.append((e,o,t))
        return out
if __name__=='__main__':
    t=time.time(); u=Page(); print('ready after',round(time.time()-t,1),'s')
    for e,o,q in u.elements(): print(q,e)
