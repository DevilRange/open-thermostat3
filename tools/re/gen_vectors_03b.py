#!/usr/bin/env python3
"""Generates specs/vectors/03-schedule.json, 03-hold.json, 03-http.json, 03-mqtt.json and 03-pushed-values.json by running the original
3.0.0 code in the emulator (ifenv.py).   python3 -I tools/re/gen_vectors_03b.py [schedule hold http mqtt pushed]"""
import re, os, sys, json, datetime, zoneinfo
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from ifenv import If, APP, MQTT, SCHED, HOLD, HAMQTT, PREFS, MAC, f2b, b2f, sx, M
from gen_vectors_03 import dump
CET='CET-1CEST,M3.5.0,M10.5.0/3'; Z=zoneinfo.ZoneInfo('Europe/Berlin')
U=lambda t:int(datetime.datetime.fromisoformat(t).replace(tzinfo=Z).timestamp())
L=lambda u:datetime.datetime.fromtimestamp(u,Z).strftime('%Y-%m-%d %a %H:%M:%S %Z')
R=lambda v:float('%.7g'%v) if v==v else None
ABOUT='Original firmware 3.0.0, run in the emulator by tools/re/gen_vectors_03b.py. '
def diff(a,b): return {n:b[n] for n in b if b[n]!=a[n]}
class Run(If):
    room,out=20.0,float('nan')
    def imp(k,**d): r=k.http('POST','/upload-config',d); assert r[0]=='200 OK',r
    def advance(k,secs,step=1,rec=None,events={}):
        """main loop passes (hold, then schedule) every `step` s; records changes of the room setpoint and of the hold state"""
        rec=[] if rec is None else rec; t0=k.unix; m0=k.s.now; n=0; s=k.s
        def st(): return R(k.val('roomSp')),s.rd(HOLD+0x10,1)
        while n<=secs:
            if n in events:
                a=st(); events[n](); b=st()
                if a!=b: rec.append([n,L(k.unix) if k.unix>9e8 else None,'by request',*b])
            a=st(); k.hold(); k.schedule(); b=st()
            if a!=b: rec.append([n,L(k.unix) if k.unix>9e8 else None,'by firmware',*b])
            n+=step; k.unix+=step; s.now+=step*1000
        return rec
WEEK={'mo':[{'t':'06:00','v':21.5},{'t':'08:00','v':18},{'t':'17:00','v':22},{'t':'22:30','v':16}]}
def schedule():
    k=Run(); k.vals(); S0=k.snap(); out=[]
    s=k.s
    def case(name,start,secs,skd=WEEK,step=1,tz=CET,events=None,enabled=True,room=20.0,outs=float('nan'),note=None,**cfg):
        k.restore(S0); k.tz(tz); k.imp(**{'optStart':False,'scheduleEn':enabled,'schedule':skd if isinstance(skd,str) else json.dumps(skd),'roomSp':19.0,'chMode':'heat','tz':tz,**cfg}); s.now=100000
        s.wf(APP+0x7a4,room); s.wf(APP+0x7a8,outs)
        k.unix=U(start) if start else 5; ev={t:(lambda f=f:f()) for t,f in (events or {}).items()}
        r=k.advance(secs,step,events=ev); d={'case':name,'schedule':skd,'tz':tz,'start':start,'seconds':secs,'pass_every_s':step,'settings':{'scheduleEn':enabled,'optStart':False,'roomSp':19.0,'chMode':'heat',**cfg},'changes':r}
        if room!=20.0: d['room']=room
        if note: d['note']=note
        out.append(d); return d
    sp=lambda v:(lambda:k.ws(f'c_target={v}'))
    case('point passed while running','2026-01-05T07:59:30',90)
    case('start in the same minute as a point','2026-01-05T08:00:10',120)
    case('start in the middle of a slot: slot not applied','2026-01-05T08:30',300)
    case('user change 5 s after a point is overwritten once','2026-01-05T07:59:30',120,events={45:sp(20)},note='user sets 20.0 at second 45')
    case('user change 2 min after a point lasts until the next one','2026-01-05T07:59:30',9*3600+90,events={150:sp(20)},step=10,note='user sets 20.0 at second 150')
    case('entries not in time order: first entry of the array that is not past wins','2026-01-05T05:59:00',12*3600,{'mo':[{'t':'17:00','v':22},{'t':'08:00','v':18}]},step=10)
    case('malformed entries are skipped','2026-01-05T06:59:30',7300,{'mo':[{'t':'24:00','v':1},{'t':'07:60','v':2},{'t':'abc','v':3},{'t':'07:00'},{'t':'07:10','v':'19'},{'v':20},{'t':'7:5','v':17},{'t':'08:00x','v':23},{'t':'09:00','v':24}]},step=10)
    case('value outside the room limits is taken as it is','2026-01-05T06:59:30',7300,{'mo':[{'t':'07:00','v':45},{'t':'08:00','v':-3}]},step=10)
    case('only one entry a week: same weekday next week','2026-01-05T08:00:30',7*86400+60,{'mo':[{'t':'08:00','v':18.25}]},step=30)
    case('midnight point belongs to the new day','2026-01-05T23:59:30',90,{'mo':[{'t':'23:00','v':1}],'tu':[{'t':'00:00','v':17}]})
    case('Sunday is su','2026-01-04T11:59:30',90,{'su':[{'t':'12:00','v':20.5}],'mo':[{'t':'12:00','v':1}]})
    case('empty schedule','2026-01-05T07:59:30',90,{})
    case('schedule text is not JSON','2026-01-05T07:59:30',90,'nonsense')
    case('empty, then filled while running','2026-01-05T07:59:00',180,{},events={20:lambda:k.http('POST','/save-schedule',{'skd':json.dumps(WEEK)})},note='WEEK stored at second 20')
    case('summer time begins, point inside the missing hour','2026-03-29T01:55:00',4000,{'su':[{'t':'02:30','v':17}]},step=5)
    case('summer time ends, point inside the repeated hour','2026-10-25T01:55:00',3*3600,{'su':[{'t':'02:30','v':17}]},step=5)
    case('summer time ends, point after the repeated hour','2026-10-25T01:55:00',3*3600,{'su':[{'t':'03:30','v':17}]},step=5)
    case('no clock: nothing happens; clock appears later',None,900,step=1,events={600:lambda:setattr(k,'unix',U('2026-01-05T07:59:30'))},note='clock set to 2026-01-05 07:59:30 at second 600')
    case('clock jumps forward over a point','2026-01-05T07:00:00',120,events={60:lambda:setattr(k,'unix',U('2026-01-05T09:00:00'))},note='07:01 becomes 09:00 at second 60')
    case('clock jumps back','2026-01-05T09:00:00',300,events={60:lambda:setattr(k,'unix',U('2026-01-05T07:59:00'))},note='09:01 becomes 07:59 at second 60; next point stays 17:00')
    def tzchg(): k.http('POST','/save-schedule',{'tz_id':1,'tz':'EET-2EEST,M3.5.0/3,M10.5.0/4'}); k.tz('EET-2EEST,M3.5.0/3,M10.5.0/4')
    case('time zone changed while waiting: the next point keeps the old zone','2026-01-05T06:30:00',2*3600,events={60:tzchg},step=10,note='zone +1 becomes +2 at second 60 (local 06:31 -> 07:31); 08:00 of the new zone is second 1800')
    case('switched off','2026-01-05T07:59:30',90,enabled=False)
    en=lambda v:(lambda:k.http('POST','/save-schedule',{'skd_en':v}))
    case('switched off before a point and on again after it: the missed point is applied late','2026-01-05T07:50:00',7300,events={60:en(False),3600:en(True)},step=10,note='off at second 60 (07:51), on at second 3600 (08:50)')
    case('switched on in the middle of a slot','2026-01-05T08:30:00',600,enabled=False,events={60:en(True)})
    NEW={'mo':[{'t':'08:00','v':20.5},{'t':'17:00','v':22}]}; T='diyless_thermostat_'+MAC+'/cmnd/things/thermostat/properties/schedule'
    def bymqtt(d): b=json.dumps(d).encode(); s.call(0x420275e8,SCHED,k.cs(T),k.cs(b.decode()),len(b))
    LATE={'mo':[{'t':'17:00','v':22}]}
    case('schedule replaced by /save-schedule while waiting for a later point','2026-01-05T07:50:00',1200,LATE,step=5,events={60:lambda:k.http('POST','/save-schedule',{'skd':json.dumps(NEW)})},note='new schedule at second 60 has a point at 08:00')
    case('schedule replaced by MQTT while waiting for a later point','2026-01-05T07:50:00',1200,LATE,step=5,events={60:lambda:bymqtt({'skd':NEW})},note='same, by MQTT')
    case('waiting point deleted by /save-schedule','2026-01-05T07:50:00',1200,WEEK,step=5,events={60:lambda:k.http('POST','/save-schedule',{'skd':json.dumps(LATE)})},note='08:00 point removed at second 60')
    for m in('off','manual','cool'): case(f'mode {m}','2026-01-05T07:59:30',90,chMode=m)
    case('hold over a point','2026-01-05T07:50:00',3600,events={60:lambda:k.http('POST','/hold',{'mode':'boost','minutes':20})},step=5,note='boost 20 min at second 60')
    # value that applies now (used at the end of a hold)
    last=[]; p=k.alloc(8); q=k.alloc(8)
    TWO={'mo':[{'t':'06:00','v':21},{'t':'22:00','v':16}],'fr':[{'t':'10:00','v':19},{'t':'09:00','v':18}]}
    for sk,when in [(WEEK,x) for x in('2026-01-05T05:59','2026-01-05T06:00','2026-01-05T12:00','2026-01-06T12:00','2026-01-11T23:59','2026-01-12T05:00')]+[(TWO,x) for x in('2026-01-05T05:59','2026-01-05T22:00','2026-01-09T09:30','2026-01-09T12:00','2026-01-10T00:00')]+[({},'2026-01-05T12:00')]:
        k.restore(S0); k.tz(CET); k.imp(schedule=json.dumps(sk)); p=k.alloc(8); q=k.alloc(8); k.unix=U(when); r=s.call(0x420270dc,SCHED,p,q)
        last.append([sk if len(sk)!=1 else 'WEEK',when,[R(s.rf(p)),L(s.rd(q))] if r else None])
    # ---- optimum start
    f=[]; ob=APP+0x3b8
    for rate in(10,30,75,120):
        for d in(0.3,1,2.5,6):
            for to in(None,-10,0,7.5,15,25,40):
                s.wf(ob+0x28,rate); f.append([rate,d,to,180,R(b2f(s.call(0x42037244,ob,f2b(d),f2b(float('nan') if to is None else to),f2b(180.0))))])
    for mx in(30,60,360): s.wf(ob+0x28,30); f.append([30,5,0,mx,R(b2f(s.call(0x42037244,ob,f2b(5.0),f2b(0.0),f2b(float(mx)))))])
    lr=[]
    for old in(10,30,120):
        for new in(0.5,1,5,30,200,399,400,401): s.wf(ob+0x28,old); s.call(0x420372d8,ob,f2b(float(new))); lr.append([old,new,R(s.rf(ob+0x28))])
    k.restore(S0)
    def opt(name,room,outs,events=None,secs=7200,start='2026-01-05T06:30:00',rate=30.0,**c):
        k.restore(S0); k.tz(CET); k.imp(**{'optStart':True,'scheduleEn':True,'schedule':json.dumps({'mo':[{'t':'08:00','v':21},{'t':'22:00','v':16}]}),'roomSp':18.0,'chMode':'heat','tz':CET,**c}); s.now=100000; k.unix=U(start)
        s.wf(APP+0x7a4,room); s.wf(APP+0x7a8,outs if outs is not None else float('nan')); s.wf(ob+0x28,rate)
        r=k.advance(secs,5,events=events or {}); os_.append({'case':name,'start':start,'settings':{'roomSp':18.0,'optStart':True,'maxPreheatMin':180,**c},'room':room,'outside':outs,'rate_before':rate,'changes':r,'rate_after':R(s.rf(ob+0x28))})
    os_=[]; heat=lambda v:(lambda:s.wf(APP+0x7a4,v))
    opt('deficit 1.5 K, no outside value',19.5,None); opt('deficit 1.5 K, 0 degrees outside',19.5,0.0); opt('reaches the target after 30 min',19.5,None,{45*60+1800:heat(20.9)}); opt('deficit 0.15 K: no early start',20.85,None); opt('room above target',22.0,None)
    opt('setpoint already at target',19.5,None,roomSp=20.9); opt('limited to 180 min',10.0,None,start='2026-01-05T04:30:00',secs=4*3600); opt('user lowers the setpoint during the early start',19.5,None,{3600:lambda:k.ws('c_target=17')}); opt('switched off',19.5,None,optStart=False); opt('PID mode',19.5,None,HeatingAlgo=0); opt('no room temperature yet: the room value is 0.0 after start',0.0,None,start='2026-01-05T05:30:00',secs=3600); opt('hold active',19.5,None,{60:lambda:k.http('POST','/hold',{'mode':'away'})}); opt('heating mode off',19.5,None,chMode='off')
    dump('03-schedule.json',{'about':ABOUT+'Changes: [second, local time, cause, room setpoint, hold mode]. A pass = one round of the main loop; the original runs a pass every 1 to 20 ms, here every pass_every_s. The first check comes 20 s after the first pass. WEEK is the schedule of the first case.','cases':out,
      'value_that_applies_now':last,'optimum_start_minutes':{'columns':['rate min/K','deficit K','outside C or null','max min','minutes'],'rows':f},'optimum_start_learning':{'columns':['old rate','new min/K','rate after'],'rows':lr},'optimum_start_cases':os_})
def hold():
    k=Run(); k.vals(); S0=k.snap(); s=k.s; out=[]
    def nv(): return {a:list(b) for a,b in k.nvs.get('ot-hold',{}).items()}
    def rq(**b): return lambda:k.http('POST','/hold',b)
    def case(name,events,secs,start='2026-01-05T12:00:00',step=1,note=None,**cfg):
        k.restore(S0); k.tz(CET); k.imp(**{'chMode':'heat','roomSp':21.0,'tz':CET,'optStart':False,**cfg}); s.now=100000; k.unix=U(start) if start else 5
        r=k.advance(secs,step,events=events); d={'case':name,'start':start,'settings':{'chMode':'heat','roomSp':21.0,**cfg},'changes':r,'stored':nv()}
        if note: d['note']=note
        out.append(d)
    case('boost without values: +2 K for 60 min',{0:rq(mode='boost')},3700)
    case('boost 5 min',{0:rq(mode='boost',minutes=5)},400); case('boost with own temperature',{0:rq(mode='boost',minutes=5,temp=24.26)},400)
    case('boost limited to the room maximum',{0:rq(mode='boost',minutes=5)},400,roomSp=29.0)
    case('boost twice: +2 K on the original setpoint, not on the boosted one',{0:rq(mode='boost',minutes=5),60:rq(mode='boost',minutes=5)},500)
    case('away without values: 16 C, no end',{0:rq(mode='away')},90000,step=60); case('away below the minimum',{0:rq(mode='away',temp=3)},10,RoomSpMin=12); case('vacation without values: frost protection temperature',{0:rq(mode='vacation')},10); case('vacation, frostTemp 8, minimum 7',{0:rq(mode='vacation')},10,frostTemp=8,RoomSpMin=7)
    case('vacation with end',{0:rq(mode='vacation',temp=10,minutes=10)},700); case('minutes above 90 days',{0:rq(mode='away',minutes=200000)},5); case('minutes as text or negative count as missing',{0:rq(mode='away',minutes='60'),5:rq(mode='away',minutes=-5)},8)
    case('change from boost to away keeps the first setpoint for the end',{0:rq(mode='boost',minutes=5),60:rq(mode='away',minutes=5)},500)
    case('ended by request',{0:rq(mode='away'),60:rq(mode='off')},70); case('off without a hold',{0:rq(mode='off')},5); case('setpoint changed by the user ends the hold without going back',{0:rq(mode='away'),60:lambda:k.ws('c_target=19')},70)
    case('change of 0.05 K or less does not end it',{0:rq(mode='away'),60:lambda:k.ws('c_target=16.05'),120:lambda:k.ws('c_target=16.06')},130)
    case('cool mode: refused',{0:rq(mode='boost')},5,chMode='cool'); case('change to cool ends the hold and goes back',{0:rq(mode='away'),60:lambda:k.ws('c_mode=cool')},70); case('mode off: hold works',{0:rq(mode='boost',minutes=1)},70,chMode='off')
    W=json.dumps(WEEK)
    case('schedule point during the hold: its value applies at the end',{0:rq(mode='boost',minutes=20)},1300,start='2026-01-05T07:50:00',scheduleEn=True,schedule=W); case('no schedule point during the hold: old setpoint returns',{0:rq(mode='boost',minutes=5)},400,start='2026-01-05T09:00:00',scheduleEn=True,schedule=W); case('point during the hold but schedule off',{0:rq(mode='boost',minutes=20)},1300,start='2026-01-05T07:50:00',schedule=W)
    case('no clock: hold waits for the clock, then runs its full time',{0:rq(mode='boost',minutes=5),600:lambda:setattr(k,'unix',U('2026-01-05T12:00:00'))},1000,start=None,note='clock set at second 600')
    case('no clock ever: no end',{0:rq(mode='boost',minutes=5)},7200,start=None,step=5)
    # ---- restart
    boots=[]
    for name,first,sec,later,clock in(('restart during a hold',dict(mode='boost',minutes=30),60,600,True),('restart after the end has passed',dict(mode='boost',minutes=5),60,3600,True),('restart, clock comes after 100 s',dict(mode='boost',minutes=5),60,120,False),('restart of an endless hold',dict(mode='away'),60,86400,True)):
        k=Run(); s=k.s; k.vals(); k.tz(CET); k.imp(chMode='heat',roomSp=21.0,tz=CET); s.now=100000; k.unix=U('2026-01-05T12:00:00'); a=k.advance(sec,1,events={0:rq(**first)}); k.save(); nvs=json.loads(json.dumps(k.nvs)); nvs={x:{y:tuple(z) for y,z in v.items()} for x,v in nvs.items()}; t=k.unix
        k=Run(nvs=nvs); s=k.s; k.vals(); k.tz(CET); s.now=100000; k.unix=t+later if clock else 5; x=[R(k.val('roomSp')),s.rd(HOLD+0x10,1)]; b=k.advance(2400,1,events={} if clock else {100:lambda:setattr(k,'unix',t+later+100)}); boots.append({'case':name,'hold':first,'before':a,'seconds_until_restart':sec,'seconds_off':later,'after_restart':x,'changes':b})
    dump('03-hold.json',{'about':ABOUT+'Changes: [second, local time, cause, room setpoint, hold mode 0 off 1 boost 2 away 3 vacation]. stored = NVS namespace ot-hold at the end.','cases':out,'restarts':boots})
def http():
    k=Run(); k.vals(); S0=k.snap(); s=k.s; s.call(0x4201f7e0,APP+0x65c); s.call(0x4201f7e0,APP+0x698); S0=k.snap()
    integral=lambda:{'pid':R(s.rf(APP+8+0xa4+0xc)),'hybrid':None}
    rows=[]
    def rq(m,u,b=None,h=None,c='application/json',pre={},show=True):
        k.restore(S0); 
        if pre: k.imp(**pre)
        a=k.vals(); st,hd,body=k.http(m,u,b,h,c); hd=[x for x in hd if x[0]!='Access-Control-Allow-Origin']
        rows.append({'method':m,'url':u,'content_type':c if m=='POST' else None,'body':b.decode('latin1')[:60] if isinstance(b,bytes) else b,'status':st,'headers':dict(hd),'text':(body or b'').decode('latin1')[:200],'changes':diff(a,k.vals())})
        return rows[-1]
    for b in(b'{"chMin":35}',b'{"chMin":35',b'{"chMin":35,"chMax":',b'nonsense',b'[]',b'',b' '*16385,b'{"chMin":36}'+b' '*16372): r=rq('POST','/save-config',b); r['body_length']=len(b)
    for c in('text/plain',None,'application/json','Application/JSON; charset=utf-8','application/jsonx'): rq('POST','/restart',{},c=c)
    rq('POST','/save-config',{'chMin':35},c='text/plain')
    for b in({'action':'cancel'},{'action':'calibrate'},{'action':'reset'},{'action':'legionella'},{'action':'x'},{}): rq('POST','/algo-action',b)
    for b in({'mode':'boost'},{'mode':'x'},{},{'mode':'off'}): rq('POST','/hold',b)
    rq('POST','/hold',{'mode':'boost'},pre={'chMode':'cool'}); rq('POST','/do-fwupdate',{}); rq('POST','/auth/disable',{},pre={'remoteJwt':'x'}); rq('POST','/reset-config',{},pre={'chMin':35}); rq('POST','/login',{'password':'x'}); rq('GET','/ota-progress'); rq('GET','/last-scan-results'); rq('GET','/schedule-state'); rq('GET','/sensor-config-state'); rq('GET','/auth/status')
    pages={u:sorted(m for (x,m,w) in k.routes if x==u) for (u,_,w) in k.routes}
    types=lambda d:{a:('null' if v is None else 'bool' if isinstance(v,bool) else 'number' if isinstance(v,(int,float)) else 'string' if isinstance(v,str) else 'array') for a,v in d.items()}
    k.restore(S0); js={u:types(k.get(u)) for u in('/config-state','/algo-state','/system-status','/system-data','/config-thermostat-state','/schedule-state','/sensor-config-state','/last-scan-results','/auth/status')}
    # ---- /api/set and /pid-ierr
    api=[]
    for u,bs in(('/api/set',[{},{'x':1},{'roomTemp':21.5},{'roomTemp':'21.5'},{'roomTemp':' 21.5 '},{'roomTemp':'21,5'},{'roomTemp':''},{'roomTemp':None},{'roomTemp':True},{'roomTemp':[]},{'roomTemp':'nan'},{'roomTemp':'inf'},{'roomTemp':'1e39'},{'roomTemp':0},{'roomTemp':'0x10'},{'roomTemp':-300},{'outsideTemp':5},{'outsideTemp':'x'},{'ierr':12,'roomTemp':'21.5','outsideTemp':'x'},{'ierr':'x','roomTemp':20}]),('/pid-ierr',[{'ierr':25},{'ierr':0},{'ierr':-3},{'ierr':'14.9'},{'ierr':15.1},{'ierr':500},{'ierr':''},{}])):
        for b in bs:
            k.restore(S0); k.imp(tempSource=1,OutTempSrc=2); s.call(0x4202c34c,APP,1); s.wf(APP+8+0xa4+0xc,40.0); st,_,t=k.http('POST',u,b); room=R(s.rf(APP+0x65c+0xc)) if s.rd(APP+0x65c+0x10) else None; ou=R(s.rf(APP+0x698+0xc)) if s.rd(APP+0x698+0x10) else None
            api.append({'url':u,'body':b,'status':int(st[:3]),'text':t.decode('latin1'),'room_received':room,'outside_received':ou,'pid_integral_was_40':R(s.rf(APP+8+0xa4+0xc))})
    s.hooks[0x42020de0]=None; got=[]; s.hooks[0x42020de0]=lambda s,a:(got.append(R(b2f(a[1]))),0)[1]; en0=s._enter; slot=[]
    for pat in(0.0,33.0,-7.5):
        def en(pc,a,pat=pat):
            if pc==0x420321c0: s.wf(a[1]-0x60+16,pat)
            return en0(pc,a)
        s._enter=en
        for u in('/pid-ierr','/api/set'):
            for v in(25,-3,'12.5'): k.restore(S0); got.clear(); k.http('POST',u,{'ierr':v}); slot.append([pat,u,v,list(got)])
    s._enter=en0; del s.hooks[0x42020de0]; pi=[]; C=APP+8+0xa4
    for v in(25,0,-3,14.9,15,15.1,-15.1,79,81,500):
        k.restore(S0); s.wr(C+8,10,1); s.wr(C+9,80,1); s.wf(C+0xc,40.0); k.http('POST','/save-config',{'pidIntegral':v}); pi.append([v,R(s.rf(C+0xc)),R(s.rf(APP+8+0x1fc+20))])
    # ---- login
    auth=[]
    def login(p='secret'): return k.http('POST','/login',{'password':p})
    def enable(): k.restore(S0); k.http('POST','/save-config',{'webAuthPass':'secret'}); k.http('POST','/save-config',{'webAuthEn':True})
    enable(); A=k.snap()
    for h in({},{'Accept':'text/html,*/*'},{'Authorization':'Bearer secret'},{'Authorization':'bearer secret'},{'Authorization':'Bearer wrong'},{'Cookie':'otsess=00000000000000000000000000000000'}):
        for m,u in(('GET','/'),('GET','/config-state'),('GET','/login'),('GET','/js/app.js'),('GET','/js/forms.js'),('POST','/api/set'),('POST','/save-config'),('POST','/logout')):
            k.restore(A); st,hd,b=k.http(m,u,{} if m=='POST' else None,h); auth.append([h,m,u,int(st[:3]),dict(hd).get('Location'),(b or b'').decode('latin1')[:60] if int(st[:3])!=200 else ''])
    ses=[]; cookie=lambda r:dict(r[1])['Set-Cookie'].split(';')[0]; ok=lambda c:int(k.http('GET','/config-state',None,{'Cookie':c})[0][:3]); D=86400000
    k.restore(A); cs=[]
    for i in range(7): s.now+=1000; cs.append(cookie(login()))
    ses.append(['7 logins, state of each session',[ok(c) for c in cs]])
    for days in(6.99,7.01): k.restore(A); s.now+=1000; c=cookie(login()); s.now+=int(days*D); ses.append([f'one session unused for {days} days',ok(c)])
    k.restore(A); s.now+=1000; c=cookie(login()); x=[]
    for i in range(1,9): s.now+=4*D; x.append([i*4,ok(c)])
    ses.append(['used every 4 days: [day, status]',x]); k.restore(A); c=cookie(login()); r=[ok(c)]; k.http('POST','/logout',{},{'Cookie':c}); r.append(ok(c)); ses.append(['before and after logout',r])
    k.restore(A); c=cookie(login()); r=[ok(c)]; k.http('POST','/save-config',{'webAuthPass':'new'},{'Cookie':c}); r+=[ok(c),int(login()[0][:3]),int(login('new')[0][:3])]; ses.append(['password changed: old session before, after; login old, new password',r])
    k.restore(A); lock=[]
    for i in range(20):
        t=s.now; r=login('no'); w=dict(r[1]).get('Retry-After'); lock.append([int(r[0][:3]),(r[2] or b'').decode(),w and int(w),int(login()[0][:3]) if w else None])
        if w: s.now+=int(w)*1000
    ses.append(['wrong password again and again: [status, text, Retry-After, status of a correct login meanwhile]; time then moves on by Retry-After',lock])
    k.restore(A); r=[int(k.http('POST','/api/set',{},{'Authorization':'Bearer no'})[0][:3]) for i in range(6)]; r.append(int(k.http('POST','/api/set',{},{'Authorization':'Bearer secret'})[0][:3])); q=login(); ses.append(['6 wrong Bearer passwords, then the correct one, then a correct login with Retry-After',r+[int(q[0][:3]),int(dict(q[1])['Retry-After'])]])
    def hand(h):                                                                        # check before the WebSocket handshake; 0 = go on
        k.req={'h':{a.lower():v for a,v in h.items()},'b':b''}; k.res={'status':'-','h':[],'body':None}; q=k.alloc(0x240); s.wb(q,b'\0'*0x240); s.wr(q+4,1); s.wb(q+8,b'/ws\0'); return [sx(s.call(0x4203c574,q),32),k.res['status']]
    k.restore(S0); r=[['login off',hand({})]]; k.restore(A); r+=[['no cookie',hand({})],['Bearer',hand({'Authorization':'Bearer secret'})]]; c=cookie(login()); r.append(['cookie',hand({'Cookie':c})]); ses.append(['WebSocket: result of the check before the handshake (0 = open) and status',r])
    for n,p in(('enabled without a password by /save-config',lambda:k.http('POST','/save-config',{'webAuthEn':True})),('enabled without a password by /upload-config',lambda:k.imp(webAuthEn=True))):
        k.restore(S0); p(); ses.append([n+': status of a page, of a login with an empty and with any password',[int(k.http('GET','/config-state')[0][:3]),int(login('')[0][:3]),int(login('x')[0][:3])]])
    # ---- WebSocket
    ws=[]
    for m in('c_mode=heat','c_mode=off','c_mode=manual','c_mode=cool','c_mode=Heat','c_mode=','c_target=20','c_target=20.456','c_target=20,5','c_target=','c_target=abc','c_target=99','c_target=-5','c_target=0','c_target=20 ','w_mode=water','w_mode=off','w_mode=heat','w_target=45','w_target=45.55','w_target=0','x=1','c_target'):
        for mode in('heat','manual') if m.startswith('c_target=2') else('heat',):
            k.restore(S0); k.imp(chMode=mode,dhwMode='off' if m=='w_mode=water' else 'water'); a=k.vals(); k.ws(m); ws.append([mode,m,diff(a,k.vals())])
    push=[]
    def wsp(name,**c):
        k.restore(S0); k.tz(CET); k.unix=U('2026-01-05T12:00:00'); k.imp(**{x:y for x,y in c.items() if x in k.lay}); s.call(0x4202c34c,APP,1); s.wf(APP+0x7a4,20.46); s.wf(APP+0x18,41.26); s.wf(APP+0x20,48.0); s.wr(APP+0x36,c.get('upper',80),1); s.wr(APP+0x35,c.get('maxi',75),1); s.wr(APP+0x7ad,1,1)
        if 'hold' in c: k.http('POST','/hold',c['hold'])
        p=k.alloc(24); s.call(0x42030e28,p,0x3fca4dd0); push.append({'case':name,'settings':c,'message':json.loads(s.rb(s.rd(p),s.rd(p+4)).decode('latin1'))})
    wsp('heat',chMode='heat'); wsp('off',chMode='off'); wsp('manual',chMode='manual'); wsp('manual, limits 35 to 60',chMode='manual',chMin=35.0,chLimit=60.0); wsp('manual, no limit from the boiler',chMode='manual',maxi=0,upper=0); wsp('hold boost',chMode='heat',hold={'mode':'boost','minutes':30}); wsp('hold away without end',chMode='heat',hold={'mode':'away'}); wsp('hot water off',chMode='heat',dhwMode='off')
    dump('03-http.json',{'about':ABOUT+'Header Access-Control-Allow-Origin: https://diyless.com is in every answer of a data route and left out here.','routes':pages,'json_types':js,'requests':rows,'api_set_and_pid_ierr':api,'ierr_value_is_not_used':[['content of the unset local variable','url','value sent','value the integral is set to']]+slot,'save_config_pidIntegral':{'note':'PID limits 10 to 80, PID integral 40 and Hybrid trim 0 before; hybrid trim limits come from the last Hybrid pass, here -8..8 or 0','rows':[['value','PID integral after','Hybrid trim after']]+pi},'login_needed':[['request headers','method','url','status','Location','text if not 200']]+auth,'sessions':ses,'websocket_received':[['heating mode before','message','changes']]+ws,'websocket_sent':push})
def mqtt():
    k=Run(); k.vals(); k.save(); S0=k.snap(); s=k.s; P=f'diyless_thermostat_{MAC}'
    def skd(v): b=v.encode(); s.call(0x420275e8,SCHED,k.cs(P+'/cmnd/things/thermostat/properties/schedule'),k.cs(v),len(b))
    cmd=[]
    def c(sub,pay,**pre):
        k.restore(S0); 
        if pre: k.imp(**pre)
        a=k.vals(); skd(pay) if sub=='/schedule' else k.mqtt(sub,pay); cmd.append([sub,pay,pre,diff(a,k.vals())])
    for v in('heat','off','manual','cool','Heat',' heat ','','auto'): c('/mode',v)
    c('/mode','off',chMode='heat')
    for v in('heat','off','manual','cool'): c('/mode_manual',v,chMode='heat')
    for v in('20','20.456','20.5 ','20,5','','abc','nan','99','-5','0','1e1'): c('/targetTemperature',v)
    for v in('45','45.55','45.45','0','200','x'): c('/targetTemperature_manual',v)
    for v in('heat','water','off','on',''): c('/DHWMode',v,dhwMode='off' if v!='off' else 'water')
    for v in('45','45.55','0','200','x'): c('/DHWSetpoint',v)
    for v in('0','1','2','3','4','-1','1.0','MQTT','Bluetooth','External','BuiltIn','mqtt',''): c('/tempSource',v,tempSource=1 if v in('0','BuiltIn') else 0,bleSensorAddr='aa')
    for v in('45','45.55','0','-1','200','x'): c('/chmax',v,chLimit=60.0)
    for v in('50','50.96','0','101','255','256','-1','x'): c('/max_modulation',v)
    for v in('{"skd_en":true}','{"skd_en":"true"}','{"skd_en": true }','{"skd":{"mo":[{"t":"07:00","v":18.5}]}}','{"skd":"{}"}','{"skd":5}','{"skd_en":true','{"skd_en":true,"skd":{"mo":[]}}','true',''): c('/schedule',v)
    for v in('{"chMin":35}','{"chMin":"35"}','{"mqttPassword":""}','{"pidKp":20,"unknown":1}','{"chMax":0}','nonsense'): c('/config',v)
    c('/nonsense','1')
    # ---- published
    k.restore(S0); k.pub.clear(); k.unix=U('2026-01-05T12:00:00'); s.wr(APP+0x35,75,1); s.wr(APP+0x36,80,1); k.mqttloop(); first=[list(p) for p in k.pub]
    disc=[[t,json.loads(p) if p else '',q,r] for t,p,q,r in first if t.startswith('homeassistant/')]; rest=[[t,json.loads(p),q,r] for t,p,q,r in first if not t.startswith('homeassistant/')]
    var=[]
    def clim(name,f=None,**pre):
        k.restore(S0)
        if pre: k.imp(**pre)
        s.call(0x4202c34c,APP,1); s.wr(APP+0x35,75,1); s.wr(APP+0x36,80,1)
        if f: f()
        k.mqttloop()
        for t,p,q,r in k.pub:
            if p and '/climate/' in t: d=json.loads(p); var.append([name,pre,t.split('/')[-2],{x:d[x] for x in('min_temp','max_temp','temp_step','modes','avty_t','~','unique_id')}])
        ex=[json.loads(p)['expire_after'] for t,p,q,r in k.pub if t.endswith('/bleBatt/config')]; var[-1].append({'expire_after of the sensors':ex[0]})
    clim('default'); clim('limits',chMin=35.0,chLimit=60.0,RoomSpMin=10,RoomSpMax=25,RoomSpStep=0.1); clim('boiler limits not known yet',lambda:(s.wr(APP+0x35,0,1),s.wr(APP+0x36,0,1))); clim('limit 9 counts as none',chLimit=9.0)
    clim('cooling available',lambda:s.wr(APP+0x41,1,1))
    for per in(1,30,31,60,255): clim(f'period {per} s',HaStatePeriod=per)
    k.restore(S0); k.imp(mqttIdTopics=False); s.call(0x4201b458,HAMQTT); s.wr(APP+0x35,75,1); k.mqttloop(); var.append(['no unique topics',{'mqttIdTopics':False},'topics',sorted({t for t,p,q,r in k.pub if not t.startswith('homeassistant/')}),[json.loads(p)['~'] for t,p,q,r in k.pub if t.endswith('ch_auto/config')]])
    k.restore(S0); s.wr(APP+0x35,75,1); tl=[]; k.unix=U('2026-01-05T12:00:00'); t0=s.now; k.imp(roomSp=20.0)
    for i in range(4*40):
        n=len(k.pub)
        if i==4*21: k.http('POST','/save-schedule',{'skd_en':True}); s.call(0x42120bc8,HAMQTT)
        if i==4*31: k.http('POST','/save-schedule',{'skd':json.dumps(WEEK)}); s.call(0x42120bc8,HAMQTT)
        k.mqttloop(); g={}
        for t,p,q,r in k.pub[n:]: a=t.replace(P,'~') if not t.startswith('homeassistant/') else 'homeassistant/... '; g[a]=g.get(a,0)+1
        if g: tl.append([(s.now-t0)/1000,g])
        s.now+=250; k.unix+=(i%4==3)
    st=[]
    def state(name,f,**pre):
        k.restore(S0); k.tz(CET); k.unix=U('2026-01-05T12:00:00'); s.wr(APP+0x35,75,1); s.wr(APP+0x36,80,1); s.call(0x4201f7e0,APP+0x65c); s.call(0x4201f7e0,APP+0x698)
        if pre: k.imp(**pre)
        f(); k.mqttloop(); d=json.loads([p for t,p,q,r in k.pub if t.endswith('/properties')][0]); st.append([name,d if not st else {a:d.get(a,'<absent>') for a in {**base,**d} if a not in d or a not in base or d[a]!=base[a]}]); return d
    base={}; base=state('fresh start, nothing received',lambda:None)
    def boiler(): s.wf(APP+0x18,41.26); s.wf(APP+0x1c,1.44); s.wf(APP+0x20,48.04); s.wf(APP+0x24,47.0); s.wf(APP+0x28,3.5); s.wf(APP+0x2c,35.5); s.wr(APP+0x30,80,2); s.wr(APP+0x32,37,1); s.wr(APP+0x14,1,1); s.wr(APP+0x13,1,1); s.wf(APP+0x80,45.0); s.wf(APP+0x74,20.38)
    state('boiler values, room 20.4 by MQTT',lambda:(boiler(),s.call(0x4202c34c,APP,1),s.call(0x4201f5bc,APP+0x65c,f2b(20.4)),s.call(0x4202c34c,APP,1),boiler()),tempSource=1,chMode='heat')
    state('manual mode',boiler,chMode='manual',manualSetpoint=45.0); state('cool mode',boiler,chMode='cool'); state('hot water off',boiler,dhwMode='off')
    state('no answer from the boiler for more than 60 s',lambda:(boiler(),setattr(s,'now',s.now+61000)))
    # ---- availability, subscriptions, OpenTherm log
    def push(ob,v): s.call(0x4201f730,ob,k.cs(s.rb(s.rd(ob+0x18),s.rd(ob+0x1c)).decode()),k.cs(v),len(v))
    RO,OU=APP+0x65c,APP+0x698; avl=[]
    for n,c_,f in(('outside value only',{'OutTempSrc':2},lambda:push(OU,'5')),('room value only',{'tempSource':1},lambda:push(RO,'20')),('both',{'tempSource':1,'OutTempSrc':2},lambda:(push(RO,'20'),push(OU,'5'))),('display never dims, never off',{'DispDimTout':0,'DispOffTout':0},lambda:0)):
        k.restore(S0); s.call(0x4201f7e0,RO); s.call(0x4201f7e0,OU); k.imp(**c_); s.call(0x4202c34c,APP,1); s.now+=1000; f(); s.call(0x4202c34c,APP,1); k.mqttloop(); d=json.loads([p for t,p,q,r in k.pub if t.endswith('/avail')][0]); avl.append([n,c_,[x for x in d if d[x]=='online']])
    # change of "ID in topics" while connected, with the client's own pass 0x4201a5fc: it breaks the connection, the library connects again after 10 s (its default, auto-reconnect is on)
    k.restore(S0); keep={x:s.hooks.get(x) for x in(0x42048d08,0x40070000)}; br=[]; sb=[]; topic=lambda ob:s.rb(s.rd(ob+0x18),s.rd(ob+0x1c)).decode()
    s.hooks[0x42048d08]=lambda s,a:br.append(1) or 0; s.hooks[0x40070000]=lambda s,a:s.call(0x42012390) and 0 or 0
    s.call(0x4201f7e0,RO); s.call(0x4201f7e0,OU); s.wr(MQTT+0xb0,PREFS); s.wr(MQTT+0xa8,1); s.wr(MQTT+0xac,0x40070000); k.imp(mqttIp='broker.lan')          # as setup() at 0x42010d49, 0x42010d73, 0x4202be7f
    def event(i): e=k.alloc(64); s.wb(e,bytes(64)); s.wr(e,i); s.call(0x4201a13c,MQTT,e)
    def go(n):
        for _ in range(n): s.call(0x4201a5fc,MQTT); s.call(0x4202c34c,APP,1); k.mqttloop(); s.now+=250
    def subs(n): sb.append([n,[x[0] for x in k.sub],len(br),topic(RO),topic(OU)]); k.sub.clear(); br.clear()
    go(4); k.sub.clear(); br.clear(); event(1); go(2); subs('connected'); k.http('POST','/save-config',{'mqttUseUniqueTopics':False}); go(2); subs('mqttUseUniqueTopics off, two passes later'); event(2); go(2); s.now+=10000; event(1); go(2); subs('connected again')
    # the same change, then every command on both topics. The topic of `schedule` is only built again inside the running schedule pass, that of the outside value never
    CM=[('mode','heat'),('mode_manual','heat'),('targetTemperature','17'),('targetTemperature_manual','44'),('DHWMode','heat'),('DHWSetpoint','41'),('chmax','51'),('max_modulation','33'),('tempSource','0'),('config','{"chMin":33}'),('schedule','{"skd":{"tu":[]}}'),('temperature','19'),('outside_temperature','3'),('btnDisplayOn','x'),('btnDisplayDimOn','x'),('btnDisplayOff','x')]; hd=[]
    def got(): return k.vals(),[s.rd(o+a) for o in(RO,OU) for a in(0xc,0x10,0x14)]
    def heard(base,back):
        r=[]
        for n,v in CM:
            k.imp(**back); a=got(); s.now+=1000; k.log.clear(); q,p=(k.cs(x) for x in(f'{base}/cmnd/things/thermostat/properties/{n}',v)); s.call(0x420199b4,MQTT,q,len(f'{base}/cmnd/things/thermostat/properties/{n}'),p,len(v))
            if got()!=a or '[MQTT]' in ' '.join(k.log): r.append(n)
        return r
    for on in(False,True):
        k.restore(S0); s.call(0x4201f7e0,RO); s.call(0x4201f7e0,OU); s.wr(MQTT+0xb0,PREFS); s.wr(MQTT+0xa8,1); s.wr(MQTT+0xac,0x40070000); back=dict(chMode='off',dhwMode='off',tempSource=1,schedule='{"mo":[]}',scheduleEn=on,roomSp=21.0,manualSetpoint=50.0,dhwSp=50.0,modLevel=100,chMin=0.0,chLimit=0.0)
        def goes(n):
            for _ in range(n): go(1); k.schedule()
        k.imp(mqttIp='broker.lan',OutTempSrc=2,**back); goes(4); event(1); goes(2); w='schedule on' if on else 'schedule off'
        hd.append(['connected, '+w]+[heard(b,back) for b in(P,P[:18])]); k.imp(mqttIdTopics=False); goes(90); event(2); goes(2); s.now+=30000; event(1); goes(90); hd.append(['mqttUseUniqueTopics off, connected again, '+w]+[heard(b,back) for b in(P,P[:18])])
        if not on: back['scheduleEn']=True; k.imp(scheduleEn=True); goes(90); hd.append(['then the schedule switched on for the first time since the start']+[heard(b,back) for b in(P,P[:18])])
    for x,f in keep.items(): s.hooks.pop(x) if f is None else s.hooks.__setitem__(x,f)
    lg=[]; W=[(0x80190000,0),(0x40192a80,0),(0x10010a00,1),(0x00190000,1),(0x300,1)]
    def log(mode,t0,words,guard=0):
        k.restore(S0); k.imp(OtMqttOut=mode); s.wr(0x3fca3774,guard); q=[(t0+i,w,x) for i,(w,x) in enumerate(words)]
        def pop(s,a):
            if not q: return 0
            t,w,x=q.pop(0); s.wr(a[1],t); s.wr(a[1]+4,w); s.wr(a[1]+8,x,1); return 1
        s.hooks[0x42021014]=pop; p=k.alloc(64)
        try: s.call(0x4201c2e0,p,HAMQTT); return s.rb(s.rd(p),s.rd(p+4)).decode()
        except Exception as e:
            if 'stack check' not in str(e): raise
            return 'STACK CHECK FAILS: restart'
        finally: del s.hooks[0x42021014]; s.wr(0x3fca3774,0)
    for m in range(6): lg.append([m,50000,log(m,50000,W)])
    ov=[[hex(g),t,log(3,t,W[:1],g)] for g in(0x5a3c7e00,0x5a3c7e91) for t in(99999999,100000000,999999999,1000000000,4000000000)]
    # ---- rules of single keys. raw(): the state message as it is sent, on(): the keys of the availability message that are online
    def raw(): k.pub.clear(); s.call(0x4201c324,HAMQTT,1,1); return [p for t,p,q,r in k.pub if t.endswith('/properties')][0]
    def on(): k.pub.clear(); s.call(0x4201dd6c,HAMQTT,1); return [x for x,y in json.loads(k.pub[-1][1]).items() if y=='online' and x.endswith('Sensor')]
    def bits(**b):
        for x,a in dict(ch=0x12,flame=0x14,cooling=0x15).items(): s.wr(APP+a,b[x],1)
        for a in(0x41,0x6e,0x115): s.wr(APP+a,b['own'],1)                                 # the three flags behind bit 2 of our own ID 0 (0x420212b0)
        d=json.loads(raw()); assert d['action']==d['action_manual']; return d['action']
    act=[]
    for m in('heat','manual','cool','off'):
        k.restore(S0); k.imp(chMode=m)
        for i in range(8) if m!='off' else(0,7): b=dict(ch=i>>2,flame=i>>1&1,cooling=i&1,own=0); act.append([m,*b.values(),bits(**b)])
        act.append([m,0,0,0,1,bits(ch=0,flame=0,cooling=0,own=1)])
    num=[]; k.restore(S0)
    for v in(20.4,20.38,41.26,29.62,36.6,13.1772,41.99609375,33.333332,2.1000001,99.99999,100.0,0.0,0.1,-0.05,-12.25,0.00390625,1e-5,123456.789,1e7):
        s.wf(APP+0x18,v); t=raw(); num.append(['0x%08x'%s.rd(APP+0x18),re.search(r'"CHTemperature":([^,]*)',t)[1],re.search(r'"temperature_manual":"([^"]*)"',t)[1]])
    rt=[]
    for ready,failed,v,f in((1,0,20.4,19.7),(1,0,20.4,0.0),(1,0,0.0,19.7),(1,1,20.4,19.7),(0,0,20.4,19.7),(0,1,20.4,19.7)):
        s.wr(APP+0x7ad,ready,1); s.wr(APP+0x7ae,failed,1); s.wf(APP+0x7a4,v); s.wf(APP+0x74,f); d=json.loads(raw()); rt.append([ready,failed,v,f,d.get('temperature','<absent>'),d.get('temperatureRaw','<absent>')])
    ff=[]; k.restore(S0)
    for b in(0,1,2,4,8,16,32,0x3d,0xff): s.wr(APP+0x34,b,1); ff.append([b,json.loads(raw())['FaultFlags']])
    src=[]
    def source(name,keys,f,**c_):
        k.restore(S0); s.call(0x4201f7e0,RO); s.call(0x4201f7e0,OU); k.imp(**c_); s.call(0x4202c34c,APP,1); s.now+=1000; f(); s.call(0x4202c34c,APP,1); s.wf(APP+0x74,19.7); d=json.loads(raw()); src.append([name,c_,{x:d[x] for x in d if re.match(keys,x)},on()])
    def fixed(ob,v,wired=0):                                                              # a reading of the built-in (0x61c) or wired (0x63c) sensor
        s.wr(ob+10,1,1); s.wf(ob+12,v); wired and s.wr(ob+9,1,1)
    MS,MO,IS,WS=r'mqttSen|temperature(Raw)?$',r'mqttOutSen',r'intSen|SensorInt|mqttSen|temperature(Raw)?$',r'stmExtSen|SensorExt|intSen'
    source('room by MQTT, nothing received',MS,lambda:0,tempSource=1); source('room by MQTT, received',MS,lambda:push(RO,'20.4'),tempSource=1)
    source('room by MQTT, received 121 s ago',MS,lambda:(push(RO,'20.4'),s.call(0x4202c34c,APP,1),setattr(s,'now',s.now+121000)),tempSource=1)
    source('room by MQTT received, then built-in sensor chosen',IS,lambda:(push(RO,'20.4'),s.call(0x4202c34c,APP,1),fixed(APP+0x61c,21.3),k.imp(tempSource=0)),tempSource=1)
    source('outside by MQTT, nothing received',MO,lambda:0,OutTempSrc=2); source('outside by MQTT, received',MO,lambda:push(OU,'5'),OutTempSrc=2)
    source('outside by MQTT, received 121 s ago',MO,lambda:(push(OU,'5'),s.call(0x4202c34c,APP,1),setattr(s,'now',s.now+121000)),OutTempSrc=2)
    source('built-in sensor chosen, no reading',IS,lambda:0,tempSource=0); source('built-in sensor chosen, reading',IS,lambda:fixed(APP+0x61c,21.3),tempSource=0); source('built-in sensor not chosen, reading',IS,lambda:fixed(APP+0x61c,21.3),tempSource=1)
    source('wired sensor chosen, no reading',WS,lambda:0,tempSource=3); source('wired sensor chosen, reading',WS,lambda:fixed(APP+0x63c,18.9,1),tempSource=3); source('wired sensor not chosen, reading',WS,lambda:fixed(APP+0x63c,18.9,1),tempSource=0)
    source('Bluetooth chosen, nothing received',r'ble|temperature(Raw)?$',lambda:0,tempSource=2,bleSensorAddr='aa:bb:cc:dd:ee:ff')
    for o,n in((3,'DIYLESS service'),(4,'WeatherAPI'),(5,'OpenWeatherMap')): source(n+' chosen, nothing received',r'diylessOutSen|openWeatherMapOutSen|weatherApiOutSen',lambda:0,OutTempSrc=o)
    whole=[]; k.restore(S0)
    for n,a,b,vs in(('chBoilerUpper',APP+0x36,1,(80,127,128,200,255)),('chBoilerMax',APP+0x35,1,(80,127,128,200,255)),('ambLight',APP+0x64c,2,(0,65535)),('FaultCode',APP+0x33,1,(127,255)),('ExhaustTemp',APP+0x30,2,(80,65526))):
        for v in vs: s.wr(a,v,b); whole.append([n,v,json.loads(raw())[n]])
    more=cmd; cmd=[]
    for v in('17.7','43.937','88.6','99.94','99.96','-0.6','20\0'): c('/max_modulation',v,modLevel=50)
    for v in('+1','01','02','3 ','20'): c('/tempSource',v,bleSensorAddr='aa')
    for v in('20.5\0','20.5\0abc','20.5 \0','\x0020.5'): c('/targetTemperature',v)
    c('/targetTemperature_manual','45.5\0'); c('/chmax','55.5\0'); c('/DHWSetpoint','45.5\0'); c('/mode','heat\0')
    for v in(r'{"skd":"{\"mo\":[]}"}','{"skd":""}','{"skd":"nonsense"}','{"skd":null}','{"skd":null,"skd_en":true}','{"skd":true}','{"skd":[1, 2]}'): c('/schedule',v,schedule='{"su":[]}')
    cmd,more=more,cmd; zb=[]
    for v in('20.5','20.5\0','20.5\0abc','20,5\0','\0'):
        k.restore(S0); s.call(0x4201f7e0,RO); k.imp(tempSource=1); s.call(0x4202c34c,APP,1); s.now+=1000; push(RO,v); s.call(0x4202c34c,APP,1); zb.append([v,json.loads(raw())['temperature']])
    rate=[]
    for per in(0,1,5):
        k.restore(S0); k.imp(HaStatePeriod=per); s.call(0x42120bc8,HAMQTT); k.pub.clear()
        for i in range(40): s.now+=250; k.mqttloop()
        rate.append([per]+[sum(t.endswith(e) for t,*_ in k.pub) for e in('/properties','/avail')])
    dump('03-mqtt.json',{'about':ABOUT+f'MAC {MAC[:2]}:.. gives the ID {MAC}. Topics of commands are below {P}/cmnd/things/thermostat/properties.','commands':[['sub topic','payload','settings before','changes']]+cmd,'discovery':[['topic','payload','qos','retain']]+disc,'discovery_variants':var,'first_state_messages':rest,
      'messages_over_time':{'note':'client connected at 0; state period 5 s; at 21 s skd_en is set, at 31 s the schedule text','rows':tl},'state_differences':st,'availability':[['case','settings','keys that are online']]+avl,'subscriptions':[['event','topics subscribed','connection broken by the firmware','topic listened for: room value','topic listened for: outside value']]+sb,'log_formats':{'words':[[hex(w),'thermostat' if x else 'boiler'] for w,x in W],'rows':[['OtMqttOut','ms since start of the first entry','message']]+lg},'log_format_3_overflow':[['value of the stack guard','ms since start','result']]+ov,
      'commands_texts_and_rounding':[['sub topic','payload','settings before','changes']]+more,'received_room_values':[['payload','temperature in the state message']]+zb,'commands_after_a_change_of_the_topics':[['event','commands heard on the topics with the ID','commands heard on the topics without it']]+hd,
      'action':[['chMode','boiler: CH active','boiler: flame','boiler: cooling active','own request for cooling','action and action_manual']]+act,'room_temperature':[['ready','failed','value of the sensor','filtered value','temperature','temperatureRaw']]+rt,'number_texts':[['float','as CHTemperature','as temperature_manual']]+num,
      'fault_flags':[['fault byte','FaultFlags']]+ff,'sources':[['case','settings','members of the state message','sensors that are online']]+src,'whole_numbers':[['member','bits received, as a number without sign','in the message']]+whole,'messages_in_10_s':[['HaStatePeriod','state','availability']]+rate})
def pushed():
    k=Run(); s=k.s; s.call(0x4201f7e0,APP+0x65c); s.call(0x4201f7e0,APP+0x698); k.vals(); S0=k.snap(); RO,OU=APP+0x65c,APP+0x698
    def loop(): s.call(0x4202c34c,APP,1)
    def st(): return {'room':R(s.rf(APP+0x7a4)),'room_ready':s.rd(APP+0x7ad,1),'room_failed':s.rd(APP+0x7ae,1),'outside_used':R(s.rf(APP+0x7a8))}
    def push(ob,t): b=t.encode(); q=k.cs(t); s.call(0x4201f730,ob,k.cs(s.rb(s.rd(ob+0x18),s.rd(ob+0x1c)).decode()),q,len(b))
    exp=[]
    def expiry(name,f,**cfg):
        k.restore(S0); k.imp(**{'tempSource':1,'OutTempSrc':2,**cfg}); loop(); s.now+=1000; f(); t0=s.now; last=None; rows=[]
        for t in(0,1000,60000,119000,119999,120000,120001,121000,180000,900000,86400000):
            s.now=t0+t; loop(); d=k.get('/config-thermostat-state'); x={**st(),'outside_connected':d['mqttOutConnected'],'sensorState':k.get('/system-status')['sensorState']}
            if x!=last: rows.append([t,x]); last=x
        exp.append({'case':name,'settings':cfg,'rows':rows})
    expiry('both by MQTT',lambda:(push(RO,'21.5'),push(OU,'5.5'))); expiry('both by /api/set',lambda:k.http('POST','/api/set',{'roomTemp':21.5,'outsideTemp':5.5})); expiry('nothing received',lambda:None); expiry('source not selected',lambda:(push(RO,'21.5'),push(OU,'5.5')),tempSource=0,OutTempSrc=6)
    seq=[]
    for first,vals in((None,['0']),(None,['']),(None,['abc']),(None,['nan']),(None,['inf']),(None,['null']),(None,['21,5']),(None,[' 21.5 ']),(None,['21.5C']),(None,['-300']),('20',['0','0','0']),('20',['29.9','30','10.1','10','10']),('20',['31','20','31','31']),('0',['20','0','0.9','30']),('-0.9',['5']),('20',['','abc','nan'])):
        k.restore(S0); k.imp(tempSource=1); loop(); out=[]
        if first: s.now+=1000; push(RO,first)
        for v in vals: s.now+=1000; push(RO,v); out.append([v,'accepted' if s.rd(RO+0x10)==s.now else 'ignored',R(s.rf(RO+0xc)) if s.rd(RO+0x10) else None])
        seq.append([first,out])
    # ---- value used for outside temperature by source; OpenTherm value 0 counts as missing
    src=[]
    for v in(5.5,0.0,0.004,-39.9,-40.0,-40.1,49.9,50.0,4095.9):
        for known in(1,0):
            k.restore(S0); k.imp(OutTempSrc=6); s.hooks[0x4202bdb0]=lambda s,a,known=known:known; loop(); s.wf(APP+0x28,v); s.call(0x4202bfd4,APP); src.append([v,bool(known),R(s.rf(APP+0x7a8))]); del s.hooks[0x4202bdb0]
    ini=[]
    for o in range(7): k.restore(S0); k.imp(OutTempSrc=o); s.hooks[0x4202bdb0]=lambda s,a:1; loop(); ini.append([o,R(s.rf(APP+0x7a8))]); del s.hooks[0x4202bdb0]
    # ---- millisecond counter wraps 30 s after the value; value older than one whole turn of the counter (49.7 days)
    wrap=[]; W=1<<32
    for n,start,steps in(('counter wraps 30 s after the value',W-30000,(0,29000,31000,120000,120001,130000)),('last value 49.7 days old',1000000,(0,120001,86400000,W-1000,W,W+60000,W+120001))):
        k.restore(S0); k.imp(tempSource=1); loop(); s.now=start; push(RO,'21.5')
        for x in steps: s.now=(start+x)%W; loop(); wrap.append([n,x,{'room':R(s.rf(APP+0x7a4)),'room_failed':s.rd(APP+0x7ae,1)}])
    dump('03-pushed-values.json',{'about':ABOUT+'Room and outside temperature received by MQTT or /api/set. Times in ms after the value.','expiry':exp,'values_in_sequence':[['first value','then [value, result, stored value]']]+seq,'outside_from_opentherm':[['message 27','message known to be supported','value used, null = none']]+src,'counter_wrap':[['case','ms after the value','state']]+wrap,'outside_before_any_value':[['outsideSource','value used']]+ini})
if __name__=='__main__':
    for n in sys.argv[1:] or ['schedule','hold','http','mqtt','pushed']: globals()[n]()
