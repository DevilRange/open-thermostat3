#!/usr/bin/env python3
"""Writes specs/vectors/05d-pages.json (element tree, styles, input states with what the original shows) and the reference pictures
reference/screens/pages/*.png with index.json, by running the original 3.0.0 screen code in the emulator.

    LVGL_DIR=<LVGL 8.4.0 source> tools/run/heavy.sh python3 tools/re/gen_vectors_05d.py [NAME ...]     all states: about 10 min with 4 workers (OT3_JOBS);
                                                         with names or parts of names: only these states, the others are kept from the existing files

The pictures contain the vendor's artwork: they stay in reference/, which git ignores. The JSON has no artwork."""
import os, sys, json, hashlib, multiprocessing as mp
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H); P=os.path.join(H,'../..')
from scrpage import Page, BASE, STATES, FLAGS, PARTS, props, selname, value, VAR
OUT=os.path.join(P,'reference/screens/pages'); JS=os.path.join(P,'specs/vectors/05d-pages.json')
tap=lambda *n:[['tap',x] for x in n]
MENU=tap('menu_button'); MENU2=MENU+tap('menu_next')
WATER=MENU+tap('menu_water'); SENSOR=MENU+tap('menu_sensor'); SCHED=MENU+tap('menu_schedule'); WIFIP=MENU2+tap('menu_wifi'); DISPL=MENU2+tap('menu_display'); INFO=MENU2+tap('menu_info'); RESET=MENU2+tap('menu_reset')
BT=['a4:c1:38:12:34:56','a4:c1:38:ab:cd:ef','a4:c1:38:00:11:22']
NETS=['Home','Neighbour','A network name with 32 letters..','Guest-5G','Caf\u00e9','IoT']
WEEK={'mo':[{'t':'06:00','v':21.5},{'t':'08:00','v':18},{'t':'17:00','v':22},{'t':'22:30','v':16.5}],'tu':[{'t':'07:15','v':20.3}],'we':[{'t':'06:30','v':21},{'t':'21:45','v':17}]}
FULL={'mo':[{'t':f'{h:02d}:{m:02d}','v':v} for h,m,v in((0,0,5),(5,45,19.5),(6,30,21),(8,0,18.5),(11,30,20),(13,15,19),(17,0,21.5),(20,0,22),(22,15,18),(23,59,30))]}
s=lambda **k:{'settings':k}
E=lambda *d,**k:{**{a:b for x in d for a,b in x.items()},**k}
# name: input that differs from the normal state, then what is touched ('do'). 'mask': areas that move all the time.
STATE={
 # ---- heating
 'heating/normal':{}, 'heating/idle':{'flags':{'heating':0,'flame':0}}, 'heating/heating_without_flame':{'flags':{'flame':0}},
 'heating/off':E(s(chMode='off'),flags={'heating':0,'flame':0}), 'heating/manual':s(chMode='manual',manualSetpoint=50.0), 'heating/manual_max_limited':E(s(chMode='manual',manualSetpoint=45.0),limits={'ch_max':56}),
 'heating/cool_offered':{'flags':{'coolcap':1}}, 'heating/cool_on':E(s(chMode='cool'),flags={'coolcap':1,'cooling':1,'heating':0,'flame':0}), 'heating/cool_waiting':E(s(chMode='cool'),flags={'coolcap':1,'heating':0,'flame':0}),
 'heating/target_lowest':E(s(roomSp=5.0),values={'room':5.0}), 'heating/target_highest':E(s(roomSp=30.0),values={'room':30.04}), 'heating/target_two_decimals':s(roomSp=21.25,RoomSpStep=0.25),
 'heating/target_step_tenth':s(roomSp=20.3,RoomSpStep=0.1), 'heating/range_narrow':s(roomSp=18.0,RoomSpMin=15,RoomSpMax=25),
 'heating/room_negative':{'values':{'room':-15.25}}, 'heating/room_hot':{'values':{'room':101.3}}, 'heating/room_zero':{'values':{'room':0.0}}, 'heating/room_unknown':{'values':{'room':float('nan')}},
 'heating/link_lost':{'opentherm':'lost'}, 'heating/link_silent':{'opentherm':'silent'}, 'heating/link_never':{'opentherm':'never'},
 'heating/fault':{'flags':{'fault':1},'fault_code':28}, 'heating/fault_one_text':{'flags':{'fault':1},'fault_code':10,'asf':4}, 'heating/fault_all_texts':{'flags':{'fault':1},'fault_code':255,'asf':63},
 'heating/service':{'flags':{'service':1}}, 'heating/sensor_error':{'flags':{'sensor_ok':0}}, 'heating/sensor_failed':{'flags':{'sensor_hold':1}},
 'heating/mqtt_error':{'mqtt':{'configured':1,'started':1}}, 'heating/mqtt_error_long':{'mqtt':{'configured':1,'started':1,'error':'Connection refused, not authorized'}},
 'heating/address_long':{'network':{'ip':'192.168.100.200'}}, 'heating/address_setup':{'network':{'ip':None,'setup_ip':'4.3.2.1'}}, 'heating/address_connecting':{'network':{'ip':None}},
 'heating/bluetooth_lit':s(tempSource=2), 'heating/bluetooth_failed':E(s(tempSource=2),flags={'sensor_ok':0}),
 'heating/plus_pressed':{'do':[['press','heating_plus',200]],'settle':40}, 'heating/minus_pressed':{'do':[['press','heating_minus',200]],'settle':40}, 'heating/plus_tapped':{'do':tap('heating_plus')}, 'heating/minus_tapped':{'do':tap('heating_minus')},
 'heating/plus_held_1s':{'do':[['press','heating_plus',1000],['lift',400]]}, 'heating/plus_at_highest':E(s(roomSp=30.0),do=tap('heating_plus')), 'heating/plus_when_off':E(s(chMode='off'),do=tap('heating_plus')),
 'heating/mode_off_pressed':{'do':[['press','heating_off',200]],'settle':40}, 'heating/mode_off_tapped':{'do':tap('heating_off')}, 'heating/mode_manual_tapped':{'do':tap('heating_manual')},
 'heating/menu_pressed':{'do':[['press','menu_button',200]],'settle':40}, 'heating/ring_dragged':{'do':[['press',[240,60],120],['press',[320,75],120],['press',[400,160],120],['lift',400]]},
 'heating/manual_ring_dragged':E(s(chMode='manual'),do=[['press',[150,80],240],['press',[262,46],240],['lift',400]]), 'heating/ring_held':{'do':[['press',[240,60],200]],'settle':40},
 # ---- hot water
 'water/normal':{'do':WATER}, 'water/off':E(s(dhwMode='off'),do=WATER), 'water/lowest':E(s(dhwSp=30.0),values={'dhw':9.96},do=WATER), 'water/highest':E(s(dhwSp=80.0),values={'dhw':102.0},do=WATER),
 'water/unknown':{'values':{'dhw':float('nan')},'do':WATER}, 'water/plus_tapped':{'do':WATER+tap('water_plus')}, 'water/off_tapped':{'do':WATER+tap('water_off')},
 # ---- menu
 'menu1/normal':{'do':MENU}, 'menu1/external':E(s(tempSource=3),do=MENU), 'menu1/bluetooth':E(s(tempSource=2),do=MENU), 'menu1/mqtt':E(s(tempSource=1),do=MENU), 'menu1/heating_off':E(s(chMode='off',dhwMode='off'),do=MENU),
 'menu1/manual':E(s(chMode='manual'),do=MENU), 'menu1/cool':E(s(chMode='cool'),flags={'coolcap':1},do=MENU), 'menu1/unknown':{'values':{'room':float('nan'),'dhw':float('nan')},'do':MENU},
 'menu1/extremes':E(s(roomSp=5.0,dhwSp=80.0),values={'room':-15.25,'dhw':102.0},do=MENU), 'menu1/two_decimals':E(s(roomSp=21.25,RoomSpStep=0.25),do=MENU), 'menu1/next_pressed':{'do':MENU+[['press','menu_next',200]],'settle':40},
 'menu1/tile_pressed':{'do':MENU+[['press',[130,420],200]],'settle':40},
 'menu2/normal':{'do':MENU2}, 'menu2/wifi_disconnected':{'network':{'connected':0,'ip':None},'do':MENU2}, 'menu2/wifi_not_configured':{'network':{'connected':0,'ip':None,'ssid':'','setup_ip':'4.3.2.1'},'do':MENU2},
 'menu2/wifi_config_error':{'network':{'connected':0,'ip':None,'ssid':None},'do':MENU2}, 'menu2/wifi_name_long':{'network':{'ssid':'A network name with 31 letters.'},'do':MENU2}, 'menu2/previous_pressed':{'do':MENU2+[['press','menu_previous',200]],'settle':40},
 # ---- sensor
 'sensor/builtin':{'do':SENSOR}, 'sensor/external':E(s(tempSource=3),do=SENSOR), 'sensor/mqtt':E(s(tempSource=1),do=SENSOR), 'sensor/mqtt_tapped':{'do':SENSOR+tap('sensor_mqtt')},
 'sensor/bluetooth_scanning':E(s(tempSource=2),ble={'scanning':1,'found':[]},do=SENSOR,mask=['sensor_ble_scan']), 'sensor/bluetooth_none_found':E(s(tempSource=2),do=SENSOR),
 'sensor/bluetooth_found':E(s(tempSource=2),ble={'found':BT},do=SENSOR), 'sensor/bluetooth_stored':E(s(tempSource=2,bleSensorAddr=BT[1]),ble={'found':BT},do=SENSOR), 'sensor/bluetooth_list_open':E(s(tempSource=2),ble={'found':BT},do=SENSOR+tap('sensor_ble_list')),
 'sensor/bluetooth_chosen':E(s(tempSource=2),ble={'found':BT},do=SENSOR+tap('sensor_ble_list')+[['tap',[200,350]]]),
 # ---- schedule
 'schedule/off_empty':{'do':SCHED}, 'schedule/on':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),do=SCHED), 'schedule/tuesday':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),do=SCHED+[['key','schedule_days/0','Tu']]),
 'schedule/sunday_empty':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),do=SCHED+[['key','schedule_days/0','Su']]), 'schedule/full':E(s(scheduleEn=True,schedule=json.dumps(FULL)),do=SCHED),
 'schedule/full_scrolled':E(s(scheduleEn=True,schedule=json.dumps(FULL)),do=SCHED+[['press',[200,360],40]]+[['press',[200,360-8*i],40] for i in range(1,16)]+[['press',[200,240],300],['lift',400]]),
 'schedule/not_json':E(s(scheduleEn=True,schedule='nonsense'),do=SCHED), 'schedule/switch_tapped':{'do':SCHED+tap('schedule_switch')}, 'schedule/add_pressed':{'do':SCHED+[['press','schedule_add',200]],'settle':40},
 'schedule/form':{'do':SCHED+tap('schedule_add')}, 'schedule/form_day_chosen':{'do':SCHED+tap('schedule_add','form_we','form_su')}, 'schedule/form_ring_dragged':{'do':SCHED+tap('schedule_add')+[['press',[60,330],120],['press',[70,215],120],['press',[143,172],120],['lift',400]]},
 'schedule/form_added':E(s(scheduleEn=True),do=SCHED+tap('schedule_add','form_th')+[['press',[60,330],120],['press',[143,172],120],['lift',400]]+tap('form_add')), 'schedule/form_cancelled':{'do':SCHED+tap('schedule_add','form_cancel')},
 'schedule/deleted':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),do=SCHED+[['tap',[416,184]]]),
 # ---- WiFi
 'wifi/scanning':{'wifi_scan':'running','do':WIFIP,'mask':['wifi_scan']}, 'wifi/found':{'wifi_scan':NETS,'do':WIFIP}, 'wifi/list_open':{'wifi_scan':NETS,'do':WIFIP+tap('wifi_list')}, 'wifi/chosen':{'wifi_scan':NETS,'do':WIFIP+tap('wifi_list')+[['tap',[200,250]]]},
 'wifi/typed':{'wifi_scan':NETS,'do':WIFIP+tap('wifi_password')+[['key','wifi_keyboard',c] for c in 'secret'],'mask':['wifi_password']}, 'wifi/capitals':{'wifi_scan':NETS,'do':WIFIP+[['key','wifi_keyboard','ABC']]}, 'wifi/symbols':{'wifi_scan':NETS,'do':WIFIP+[['key','wifi_keyboard','1#']]},
 'wifi/key_pressed':{'wifi_scan':NETS,'do':WIFIP+[['press',[230,350],200]],'settle':40},
 # ---- display, information, reset
 'display/normal':{'do':DISPL}, 'display/lowest':E(s(DispActBright=0,DispDimBright=0,DispDimTout=0,DispOffTout=0),do=DISPL), 'display/highest':E(s(DispActBright=255,DispDimBright=255,DispDimTout=255,DispOffTout=255),do=DISPL),
 'display/plus_tapped':{'do':DISPL+tap('display_dim_plus','display_off_minus')}, 'display/slider_dragged':{'do':DISPL+[['press',[206,287],200],['press',[106,287],120],['lift',400]]}, 'display/dim_slider_held':{'do':DISPL+[['press',[106,287],400]],'settle':40},
 'info/normal':{'do':INFO}, 'info/bluetooth':E(s(tempSource=2),do=INFO), 'info/bluetooth_no_loss':E(s(tempSource=2),ble={'received':100,'lost':0},do=INFO), 'info/bluetooth_loss_40':E(s(tempSource=2),ble={'received':60,'lost':40},do=INFO), 'info/time_unknown':{'time':None,'do':INFO}, 'info/schedule':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),do=INFO),
 'info/schedule_point':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),schedule_pass=1,do=INFO), 'info/schedule_point_next_week':E(s(scheduleEn=True,schedule=json.dumps(WEEK)),time='2026-01-15T00:10:00',schedule_pass=1,do=INFO), 'info/schedule_no_points':E(s(scheduleEn=True,schedule='{}'),schedule_pass=1,do=INFO),
 'info/schedule_empty':E(s(scheduleEn=True),do=INFO), 'info/sleep_off':E(s(sleepDisable=True),do=INFO), 'info/uptime_long':{'uptime_s':4200000,'do':INFO},
 'reset/normal':{'do':RESET}, 'reset/pressed':{'do':RESET+[['press','reset_restart',200]],'settle':40}}
U=None
def init():
    global U; U=Page()
def style_changes(u,base):
    r={}
    for n,o,_ in u.walk():
        a=json.loads(json.dumps(u.setstyles(o))); b=base.get(n)
        if b is None: r[n]=a
        elif a!=b: r[n]={q:{p:v for p,v in e.items() if b.get(q,{}).get(p)!=v} for q,e in a.items() if b.get(q)!=e}
    return r
def draw(n):
    d=STATE[n]; u=U
    try:
        k=len(u.log); before={**u.base_vals}; u.show({a:b for a,b in d.items() if a!='mask'}); el=u.elements(); f=n.replace('/','-')+'.png'; os.makedirs(OUT,exist_ok=True); u.png(os.path.join(OUT,f))
        v=u.vals(); set_=d.get('settings',{}); ch={a:b for a,b in v.items() if json.dumps(set_.get(a,before[a]))!=json.dumps(b)}
        return n,dict(picture=f,sha=hashlib.sha256(u.fb).hexdigest(),bright=u.bright,elements=[e for e,_,_ in el],styles=style_changes(u,u.base_styles),stored=ch,sent=[list(x) if isinstance(x,tuple) else x for x in u.sent],mask=[list(u.box(u.obj(m))) for m in d.get('mask',[])],log=u.log[k:][-3:])
    except Exception as e: return n,dict(error=repr(e)[:300])
def init2():
    init(); U.base_styles={n:json.loads(json.dumps(U.setstyles(o))) for n,o,_ in U.walk()}; U.base_vals=dict(U.vals())
def tree():
    """every element, hidden or not: parent, kind, flags, styles set on it, theme styles by number, resulting values at rest"""
    u=Page(); th={}; out=[]
    for n,o,p in u.walk():
        t=u.kind(o); fl=u.s.rd(o+28); L=u.styles(o); T=[]
        for x,loc,tra,e in L:
            if loc or tra or not e: continue
            k=json.dumps({props()['name'].get(q,str(q)):value(q,v) for q,v in sorted(e.items())}); T.append([selname(x),th.setdefault(k,f't{len(th)+1}')])
        parts=sorted({x>>16 for x,_,_,_ in L if x>>16<9}|{0}); st=u.s.rd(o+32,2)
        out.append(dict(id=n,parent=p,kind=t,flags=[f for i,f in enumerate(FLAGS) if fl>>i&1 and f!='?'],state=[STATES[b] for b in STATES if st&b],box=list(u.box(o)),**{a:b for a,b in u.content(o,t).items()},
            set=u.setstyles(o),theme=T,resolved={PARTS[q]:u.resolved(o,q) for q in parts}))
    return out,{v:json.loads(k) for k,v in th.items()}
def clean(x): return None if isinstance(x,float) and x!=x else {a:clean(b) for a,b in x.items()} if isinstance(x,dict) else [clean(y) for y in x] if isinstance(x,(list,tuple)) else x
def main():
    f=sys.argv[1:]; names=[n for n in STATE if not f or any(x in n for x in f)]
    with mp.Pool(min(int(os.environ.get('OT3_JOBS',4)),len(names)),init2) as p: R=dict(p.imap_unordered(draw,names))
    bad=[n for n in names if 'error' in R[n]]
    for n in bad: print('FAILED',n,R[n]['error'])
    if bad: return 1
    new={n:dict(input={a:b for a,b in STATE[n].items() if a not in('do','settle','mask')},do=STATE[n].get('do',[]),settle_ms=STATE[n].get('settle',Page.SETTLE),picture=r['picture'],brightness=r['bright'],mask=r['mask'],stored=r['stored'],
        requests=r['sent'],style_changes=r['styles'],elements=r['elements']) for n,r in R.items()}
    ix=os.path.join(OUT,'index.json'); old=json.load(open(JS)) if f else {}; idx=json.load(open(ix)) if f else {}
    if f: head={k:v for k,v in old.items() if k not in('theme','elements','states')}; el,th=old['elements'],old['theme']
    else:
        el,th=tree(); head=dict(about='Screen pages of the original 3.0.0, read from its own code in the emulator by tools/re/gen_vectors_05d.py. Meaning of the fields: specs/05d-screen-design.md, "Test data". No artwork.',
            firmware_sha256=hashlib.sha256(open(os.path.join(P,'reference/firmware/3.0.0-stock.bin'),'rb').read()).hexdigest(),lvgl='8.4.0',canvas=[480,480],frame_ms=Page.step,normal=BASE)
    S={n:new.get(n) or old['states'][n] for n in STATE if n in new or n in old.get('states',{})}
    J=lambda x:json.dumps(clean(x),ensure_ascii=False,separators=(',',':'))
    with open(JS+'.new','w') as o:
        o.write('{\n'+',\n'.join(f'"{a}":{J(b)}' for a,b in head.items())+',\n"theme":{\n'+',\n'.join(f'"{a}":{J(b)}' for a,b in th.items())+'\n},\n"elements":[\n'+',\n'.join(J(e) for e in el)+'\n],\n"states":{\n')
        o.write(',\n'.join(f'"{n}":{J({a:b for a,b in s.items() if a!="elements"})[:-1]},\n "elements":[\n  '+',\n  '.join(J(e) for e in s['elements'])+']}' for n,s in S.items())+'\n}}\n')
    json.load(open(JS+'.new')); os.replace(JS+'.new',JS)
    idx={n:dict(picture=R[n]['picture'],sha256_rgb565=R[n]['sha'],mask=R[n]['mask']) if n in R else idx[n] for n in S}; json.dump(idx,open(ix,'w'),indent=0)
    for x in set(os.listdir(OUT))-{e['picture'] for e in idx.values()}-{'index.json'}: os.remove(os.path.join(OUT,x))   # pictures of states that no longer exist
    print(len(names),'states drawn,',len(S),'in the file,',len(el),'elements,',os.path.getsize(JS),'bytes'); return 0
if __name__=='__main__': sys.exit(main())
