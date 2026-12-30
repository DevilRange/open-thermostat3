#!/usr/bin/env python3
"""Generates specs/vectors/03-settings.json by running the original 3.0.0 settings code in the emulator (ifenv.py).
Schedule, hold, HTTP and MQTT vectors: gen_vectors_03b.py.   python3 -I tools/re/gen_vectors_03.py"""
import os, sys, json, struct
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from ifenv import If, PREFS
OUT=os.path.join(H,'../../specs/vectors/')
def f32hex(v): return struct.pack('<f',v).hex()
def dump(name,d):
    def c(v): return json.dumps(v,ensure_ascii=True,allow_nan=False)
    L=['{']
    for i,(a,v) in enumerate(d.items()):
        e=',' if i<len(d)-1 else ''
        if isinstance(v,list) and v: L.append(f' {c(a)}: ['); L+=['  '+c(x)+(',' if j<len(v)-1 else '') for j,x in enumerate(v)]; L.append(' ]'+e)
        elif isinstance(v,dict) and v: L.append(f' {c(a)}: {{'); L+=['  '+c(b)+': '+c(x)+(',' if j<len(v)-1 else '') for j,(b,x) in enumerate(v.items())]; L.append(' }'+e)
        else: L.append(f' {c(a)}: {c(v)}'+e)
    open(OUT+name,'w').write('\n'.join(L+['}'])+'\n'); print(name,sum(len(v) for v in d.values() if isinstance(v,(list,dict))),'entries')
# JSON field of /save-config -> storage key, in the order of the spec
FIELDS=dict(chMin='chMin',chMax='chLimit',pidKp='pidKp',pidKi='pidKi',heatingAlgorithm='HeatingAlgo',hysteresisTop='HysteresisTop',hysteresisBot='HysteresisBot',curveOffset='CurveOffset',curveSlope='CurveSlope',
 heatOnSensorFailure='heatSensFail',sensorFailureSp='sensorFailSp',roomSpStep='RoomSpStep',roomSpMin='RoomSpMin',roomSpMax='RoomSpMax',intSensorOffset='IntSensOffs',extSensorOffset='ExtSensOffs',
 sensorFaultChangeThreshold='OwFaultThrsh',sensorFaultCountIgnore='OwFaultCntIgn',outsideSource='OutTempSrc',useFeelsLikeTemp='usePerceivTemp',locationLat='locationLat',locationLng='locationLng',
 weatherApiKey='weatherApi',openWeatherMapApiKey='openWeatherApi',mqttAddress='mqttIp',mqttPort='mqttPort',mqttUser='mqttUser',mqttPassword='mqttPass',mqttUseTls='mqttUseTls',mqttUseUniqueTopics='mqttIdTopics',
 mqttHaStatePeriod='HaStatePeriod',mqttConnectionTimeout='mqttTimeout',otMqttPub='OtMqttOut',otSerialOut='otPrint',telemetryEn='telemetryEn',dispActBrightness='DispActBright',dispDimBrightness='DispDimBright',
 dispDimTimeout='DispDimTout',dispOffTimeout='DispOffTout',applType='applType',flowAtDesign='flowAtDesign',emitExp='emitExp',trimAuth='trimAuth',kpBase='kpBase',minBurnSec='minBurnSec',minOffSec='minOffSec',maxCyclesH='maxCyclesH',
 dmRelease='dmRelease',rampLimit='rampLimit',condTarget='condTarget',heatLimitD='heatLimitD',quickSetback='quickSetback',frostProt='frostProt',frostTemp='frostTemp',outFilterH='outFilterH',bldTimeConstH='bldTimeConstH',
 emitterCap='emitterCap',boilerFloor='boilerFloor',pwmLowLoad='pwmLowLoad',adaptCurve='adaptCurve',optStart='optStart',maxPreheatMin='maxPreheatMin',legionellaEn='legionellaEn',legionellaDay='legionellaDay',
 sntpServer1='sntpSrv1',sntpServer2='sntpSrv2',sntpServer3='sntpSrv3',remoteBrokerUri='remoteBrkUri',remoteTopicPrefix='rmtTopicPfx',remoteUser='remoteUser',remotePassword='remotePass')
PROBE=[-1,0,0.5,1,5,9.9,10,11,30,31,100,255,256,70000,-0.5,'7','',True,False,None,[]]
OTHER={'bool':(True,False),'u8':(77,78),'i32':(77,78),'float':(77.5,78.5),'str':('one','two')}
def main():
    k=If(); k.vals(); S0=k.snap(); D=k.vals(); T={n:t for n,(t,_) in k.lay.items()}
    nt={'bool':'u8','u8':'u8','i32':'i32','float':'blob','str':'str'}
    def imp(**d): assert k.http('POST','/upload-config',d)[0]=='200 OK'
    def diff(a,b): return {n:b[n] for n in b if b[n]!=a[n]}
    items=[{'key':n,'type':T[n],'nvs':nt[T[n]],'default':D[n]} for n in D]
    # ---- every field of /save-config against every probe value, from two different start values: accepted if the result does not depend on the start
    probe={}
    for f,n in FIELDS.items():
        acc=[]; ign=[]; odd=[]
        for v in PROBE:
            r=[]
            for st in OTHER[T[n]]:
                k.restore(S0); imp(**{n:st}); k.http('POST','/save-config',{f:v}); r.append((k.val(n),st))
            if r[0][0]==r[1][0]: acc.append([v,r[0][0]])
            elif all(a==b for a,b in r): ign.append(v)
            else: odd.append([v,[a for a,_ in r]])
        probe[f]={'key':n,'stored':acc,'ignored':ign}
        if odd: probe[f]['depends_on_old_value']=odd
    # ---- limits and side effects
    def case(body,pre={},url='/save-config'):
        k.restore(S0); imp(**pre); a=k.vals(); st,h,b=k.http('POST',url,body); return {'url':url,'before':pre,'body':body,'status':int(st[:3]),'text':(b or b'').decode('latin1'),'changes':diff(a,k.vals())}
    lim=[case(b,p) for b,p in [
      ({'chMin':9.99},{}),({'chMin':10},{}),({'chMin':35},{}),({'chMin':9},{'chMin':35.0}),({'chMin':60},{'chLimit':45}),({'chMin':45},{'chLimit':45,'manualSetpoint':40}),({'chMin':60},{'chLimit':45,'manualSetpoint':40}),({'chMin':5},{'manualSetpoint':0}),
      ({'chMin':200},{}),({'chMax':0},{}),({'chMax':0},{'chLimit':60}),({'chMax':45},{}),({'chMax':55},{}),({'chMax':30},{'chMin':35}),({'chMax':-4},{}),({'chMax':1000},{}),({'chMin':50,'chMax':40},{}),({'chMin':50,'chMax':0},{'chLimit':45}),
      ({'roomSpMin':25,'roomSpMax':10},{}),({'roomSpMin':25},{'roomSp':21}),({'roomSpMax':18},{'roomSp':21}),({'sensorFailureSp':0},{}),({'webAuthEn':True},{}),({'webAuthEn':True,'webAuthPass':'x'},{}),({'webAuthEn':True},{'webAuthHash':'00'*48}),({'webAuthEn':1},{'webAuthHash':'00'*48}),({'webAuthPass':''},{'webAuthHash':'00'*48}),({'pidIntegral':0},{}),({'flowAtDesign':45},{'learnFad':50,'learnTflow':3})]]
    off=[[v,case({'intSensorOffset':v})['changes'].get('IntSensOffs',0)] for v in (0.02,0.025,0.026,0.03,0.049,0.05,0.07,0.075,0.08,1.5,6.3,6.31,6.35,-0.02,-0.03,-0.075,-0.08,-1.5,-6.3,-6.31)]
    rng={f:[[v,next(iter(case({f:v})['changes'].values()),'unchanged')] for v in vs] for f,vs in dict(roomSpStep=(0,0.009,0.01,0.1,1,1.01),roomSpMin=(4.9,5.9,6,29.9,30,30.1),roomSpMax=(4.9,5,5.9,29.9,30.1),sensorFaultChangeThreshold=(-0.1,0,10,10.1),sensorFaultCountIgnore=(-1,0,10,11,2.0)).items()}
    other=[case(b,p,u) for u,b,p in [('/save-max-mod-level',{'maxRelModLevel':50,'loopMaxRelModLevel':False},{}),('/save-max-mod-level',{'maxRelModLevel':101,'loopMaxRelModLevel':False},{}),('/save-max-mod-level',{'maxRelModLevel':50},{}),
      ('/save-max-mod-level',{'loopMaxRelModLevel':False},{}),('/save-max-mod-level',{'maxRelModLevel':'50','loopMaxRelModLevel':False},{}),('/save-member-id',{'memberId':5},{}),('/save-member-id',{'memberId':256},{}),('/save-member-id',{},{}),
      ('/save-sensor-config',{'mode':'Bluetooth','selectedDevice':'a4:c1:38:00:00:01'},{}),('/save-sensor-config',{'mode':'MQTT','selectedDevice':'x'},{'bleSensorAddr':'keep'}),('/save-sensor-config',{'mode':'External'},{}),('/save-sensor-config',{'mode':'bluetooth'},{}),('/save-sensor-config',{'mode':'Bluetooth'},{'bleSensorAddr':'keep'}),
      ('/save-schedule',{'tz_id':1,'tz':'UTC0'},{}),('/save-schedule',{'tz_id':1},{}),('/save-schedule',{'tz':'UTC0'},{}),('/save-schedule',{'skd_en':True},{}),('/save-schedule',{'skd_en':1},{}),('/save-schedule',{'skd':'{"mo":[]}'},{}),('/save-schedule',{'skd':{'mo':[{'t':'07:00','v':18.5}]}},{}),('/save-schedule',{'skd':'not json'},{}),('/save-schedule',{'skd':None},{}),
      ('/upload-config',{'chMin':500,'HaStatePeriod':0,'chMode':'nonsense'},{}),('/upload-config',{'mqttPort':1883.5},{'mqttPort':1}),('/upload-config',{'mqttPort':-5},{}),('/upload-config',{'HaStatePeriod':256},{}),('/upload-config',{'otPrint':1},{}),('/upload-config',{'chMin':'35'},{}),('/upload-config',{'unknown':1},{}),('/upload-config',{'mqttIp':None},{'mqttIp':'keep'})]]
    # ---- storage: load, migration, write
    load=[]
    for n,p in (('empty',{}),('existing broker, no mqttIdTopics',{'mqttIp':('str','10.0.0.2')}),('old floor setting',{'floorModeTemp':('blob',f32hex(35)),'floorModeHi':('blob',f32hex(1)),'floorModeLo':('blob',f32hex(1))}),('old floor setting is NaN',{'floorModeTemp':('blob','0000c07f')}),
                ('typical values',{'chMin':('blob',f32hex(35)),'pidKi':('blob',f32hex(0.02)),'HaStatePeriod':('u8',10),'mqttPort':('i32',8883),'scheduleEn':('u8',1),'schedule':('str','{"mo":[{"t":"06:00","v":21}]}'),'IntSensOffs':('u8',236)}),
                ('wrong type in storage',{'chMin':('i32',35),'mqttPort':('u8',5)}),('out of range is not corrected',{'chMin':('blob',f32hex(500)),'chMode':('str','nonsense')})):
        x=If(nvs={'ot-thermostat':dict(p)}); load.append({'case':n,'stored':p,'values':diff(D,x.vals()),'stored_after':x.nvs['ot-thermostat']})
    longs=[]
    for n in(20,24,25,40):
        import json as J
        sk=J.dumps({d:[{'t':'%02d:%02d'%(i//2,i%2*30),'v':21} for i in range(n)] for d in('mo','tu','we','th','fr','sa','su')},separators=(',',':')); x=If(); x.vals(); r=x.http('POST','/save-schedule',{'skd':sk}); live=x.val('schedule')==sk; x.save(); y=x.nvs['ot-thermostat'].get('schedule'); x.http('POST','/save-config',{'chMin':35}); x.save()
        longs.append([n,len(sk),int(r[0][:3]),live,bool(y and y[1]==sk),x.nvs['ot-thermostat']['chMin'][1]==f32hex(35)])
    k.restore(S0); k.http('POST','/save-config',{'chMin':35}); r0=k.s.now; k.http('POST','/restart',{}); rst={'changed':'chMin','restart_due_ms_after_request':k.s.rd(0x3fca4dd0+0x38)-r0,'saved_by_the_request':'chMin' in k.nvs['ot-thermostat']}
    k.restore(S0); before=dict(k.nvs['ot-thermostat']); k.http('POST','/save-config',{'chMin':35,'mqttUser':'me','mqttHaStatePeriod':10,'mqttPort':8883,'otSerialOut':True,'extSensorOffset':-1}); k.save(); enc={n:v for n,v in k.nvs['ot-thermostat'].items() if n not in before}
    # ---- save delay: main loop pass every 100 ms, second change after 3 s
    k.restore(S0); times=[]; t0=k.s.now
    for i in range(140):
        if i in(0,30): k.http('POST','/save-config',{'chMin':30+i/10})
        if i==80: k.http('POST','/save-config',{'pidKp':20})
        v=dict(k.nvs['ot-thermostat']); k.s.call(0x420137cc,PREFS)
        w=sorted(x for x,y in k.nvs['ot-thermostat'].items() if v.get(x)!=y)
        if w: times.append([k.s.now-t0,w])
        k.s.now+=100
    k.restore(S0); imp(chMin=35,mqttPass='p',roomSp=25,chMode='heat',mqttIdTopics=False,learnM0=50,tz='UTC0'); k.http('POST','/reset-config',{}); rest=diff(D,k.vals())
    k.restore(S0); imp(mqttPass='secret',remoteJwt='j',webAuthHash='h'); ex=json.loads(k.http('GET','/download-config')[2])
    dump('03-settings.json',{'about':'Settings of the original firmware 3.0.0, generated by tools/re/gen_vectors_03.py; every line comes from running the original code. Types: bool, u8, i32, float (32 bit), str. NVS namespace ot-thermostat; float is a 4-byte little-endian blob (hex here).',
      'items':items,'save_config_fields':probe,'save_config_limits':rng,'sensor_offset_steps':off,'save_config_effects':lim,'other_requests':other,'storage_load':load,'storage_write':enc,'restart_request_with_unsaved_change':rst,'long_schedule':[['points a day','characters','status','in use','stored','a later change of another setting is stored']]+longs,
      'save_times_ms':[{'changes_at_ms':{'0':'chMin','3000':'chMin','8000':'pidKp'},'written':times}],'left_after_reset':rest,'export_contains_secrets':{n:ex[n] for n in('mqttPass','remoteJwt','webAuthHash')},'export_keys':[list(ex)==list(D),len(ex)]})
if __name__=='__main__': main()
