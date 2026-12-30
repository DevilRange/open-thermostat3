#!/usr/bin/env python3
"""Writes specs/vectors/05-sensors.json by running the room and outside sensor code of 3.0.0.   python3 tools/re/gen_vectors_05_sensors.py [-v]

Executed originals (through ctlenv.Ctl, with virtual clock and I2C): settings to sensors 4202c1e4, sensor choice 4202c100, main-loop part of the
manager 4202c34c, AHT20 reader 4203a07c/42039f88 with its library 42043b20.., external sensor 4202a5b4, pushed value 4201f730/4201f5bc.
"""
import json, os, struct, sys
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from ctlenv import Ctl, AHT, EXT, PUSH, PUSHOUT, APP, PREFS, f2b, b2f
r3=lambda v:None if v!=v else round(v,4)
def flags(c): return dict(room=r3(c.af(0x7a4)),ready=c.ab(0x7ad),error=c.ab(0x7ae))
def aht(c): s=c.s; return dict(temperature=r3(s.rf(AHT+12)),humidity=s.rd(AHT+16,1),has_ever_worked=s.rd(AHT+10,1))
out={'source':'3.0.0-stock.bin, machine code run by tools/re/gen_vectors_05_sensors.py','spec':'specs/05b-sensors.md','clock':'milliseconds since start, 32 bit'}
def fresh(**kw):
    now=kw.pop('now',3000); a=kw.pop('aht',(21.5,45)); inst=kw.pop('instant',True)
    c=Ctl(now=now); c.set(roomSource=0,**kw) if 'roomSource' not in kw else c.set(**kw); c.aht=a; c.instant=inst; return c
# 1 conversion of the raw values (20 bit each)
v=[]
for T,RH in [(0,0),(0x40000,0x80000),(0x5b852,0x73333),(0x7ffff,0x80000),(0xfffff,0x80000),(0xccccc,0x80000),(0x333,0x80000),(0xcccc,0x80000),(0xcccd,0x80000),(0xccce,0x80000),
             (0xe0000,0x80000),(0xe0001,0x80000),(0xe0002,0x80000),(0x5b852,0xfffff),(0x5b852,0),(0x5b852,0x28f5c),(0x5b852,0x28f5d)]:
    c=fresh(aht=(33.0,10)); c.apply(); c.s.now+=5001; c.apply(); b=aht(c); c.aht=[T,RH]; c.s.now+=5001; c.apply(); c.s.now+=5001; n=len(c.log); c.apply(); a=aht(c)
    v.append(dict(raw_temperature=T,raw_humidity=RH,accepted=not any('implausible' in t for _,t in c.log[n:]),before=b,after=a))
out['aht20_conversion']=v
# 2 offsets: setting unit 0.05 degrees, signed 8 bit
v=[]
for o in (0,1,-1,20,-20,126,-126,127,-128):
    c=fresh(intOffset=o); c.apply(); c.s.now+=5001; c.apply(); d=dict(offset_setting=o,built_in=aht(c)['temperature'])
    c=fresh(intOffset=o,extOffset=0,roomSource=3,outSource=6); c.apply(); c.s.call(0x4202a5b4,EXT,f2b(20.0),7); d['external_as_room_sensor']=r3(c.s.rf(EXT+12))
    c=fresh(extOffset=o,roomSource=0,outSource=0); c.apply(); c.s.call(0x4202a5b4,EXT,f2b(20.0),7); d['external_as_outside_sensor']=r3(c.s.rf(EXT+12))
    v.append(d)
c=fresh(intOffset=20,extOffset=-20,roomSource=3,outSource=0); c.apply(); c.s.call(0x4202a5b4,EXT,f2b(20.0),7); out['external_used_for_both']=dict(int_offset=20,ext_offset=-20,sensor=20.0,value=r3(c.s.rf(EXT+12)))
out['offsets']=v
# 3 AHT20 timelines, one line whenever something changes
def timeline(name,events,secs,**kw):
    c=fresh(**kw); t0=c.s.now; prev=None; L=[]; tx=[0]; h=c.s.hooks; o1=h[0x4213180c]; o2=h[0x42131978]
    def crcbad(s,a): r=o2(s,a); (a[2]==7 and s.wr(a[1]+6,s.rd(a[1]+6,1)^c.crc,1)); return r
    c.crc=0; h[0x42131978]=crcbad; h[0x4213180c]=lambda s,a:(tx.__setitem__(0,tx[0]+1),o1(s,a))[1]
    for i in range(secs*10):
        t=c.s.now-t0
        for e in events:
            if e[0]*1000==i*100:
                L.append(dict(at_ms=t,event=e[1])); e[2](c)
        c.apply(); st=dict(flags(c),**aht(c))
        if st!=prev: L.append(dict(at_ms=t,**st)); prev=st
        c.s.now=t0+(i+1)*100
    return dict(name=name,step_ms=100,steps=L,measurements_started=tx[0])
q=[]
q.append(timeline('normal start: 0.0 is reported as valid until the first real reading',[],25))
q.append(timeline('sensor absent from the start, connected later',[(20,'sensor connected',lambda c:setattr(c,'aht',(21.5,45)))],35,aht=None))
q.append(timeline('sensor dies: value stays and is never reported as failed',[(20,'every transfer fails',lambda c:setattr(c,'aht','fail')),(300,'sensor back at 25.0',lambda c:setattr(c,'aht',(25.0,45)))],330))
q.append(timeline('checksum errors',[(20,'checksum wrong, 25.0',lambda c:(setattr(c,'crc',1),setattr(c,'aht',(25.0,45)))),(60,'checksum right',lambda c:setattr(c,'crc',0))],80))
q.append(timeline('all data bytes 0 with a right checksum (-50 degrees)',[(20,'zeros',lambda c:setattr(c,'aht',[0,0]))],60))
q.append(timeline('other source selected (MQTT): the sensor is not read',[(30,'source changed to built-in',lambda c:c.set(roomSource=0))],50,roomSource=1))
q.append(timeline('source changed away and back: the old value is used at once',[(20,'source changed to MQTT',lambda c:c.set(roomSource=1)),(200,'source changed to built-in, sensor now at 25.0',lambda c:(c.set(roomSource=0),setattr(c,'aht',(25.0,45))))],220))
out['aht20_timelines']=q
# 4 external sensor (STM32)
c=fresh(roomSource=3,outSource=6); c.apply(); c.poll_sensor(); L=[dict(at_ms=0,**flags(c))]; t0=c.s.now
for dt,x in ((1000,21.0),(6000,-55.0),(6000,-55.01),(6000,125.0),(6000,125.01),(6000,4095.94),(6000,float('nan')),(6000,float('inf')),(6000,85.0),(6000,-127.0),(6000,22.0),(3600000,None)):
    c.s.now+=dt
    if x is not None: c.s.call(0x4202a5b4,EXT,f2b(x),7)
    c.poll_sensor(); L.append(dict(at_ms=c.s.now-t0,sensor='nothing received' if x is None else str(x),**flags(c)))
out['external_as_room_sensor']=L
# 5 pushed values
def push(name,steps,now=3000,src=1):
    c=fresh(roomSource=src,now=now); c.apply(); s=c.s; L=[]; tp=s.malloc(64)
    s.wb(tp,s.cstr(s.rd(PUSH+0x18)).encode()+b'\0') if s.rd(PUSH+0x18) else None
    for t,x in steps:
        s.now=now+t; before=s.rd(PUSH+0x10); d=dict(at_ms=t)
        if x is not None:
            b=x.encode(); p=s.malloc(len(b)+1); s.wb(p,b+b'\0'); s.call(0x4201f730,PUSH,tp,p,len(b)); d['text']=x; d['accepted']=s.rd(PUSH+0x10)!=before
        s.call(0x4201f878,PUSH); c.poll_sensor(); d.update(value=r3(s.rf(PUSH+12)),fresh=int(s.call(s.rd(s.rd(PUSH+4)+4),PUSH+4)),**flags(c)); L.append(d)
    return dict(name=name,steps=L)
q=[]
q.append(push('formats',[(1000*(i+1),x) for i,x in enumerate(['21.5',' 21.5','21.5 ','21,5','+21.5','2.15e1','21.5C','','  ','nan','inf','1e40','null','{"t":21.5}','21'])]))
q.append(push('jump filter: more than 50 % away from the last value',[(1000,'20'),(2000,'30'),(3000,'30.1'),(4000,'30.1'),(5000,'20'),(6000,'60'),(7000,'20'),(8000,'5'),(9000,'6'),(10000,'0'),(11000,'0'),(12000,'0.5'),(13000,'500'),(14000,'-500'),(15000,'-500')]))
q.append(push('value ages',[(1000,'20'),(120999,None),(121000,None),(121001,None),(200000,None),(201000,'20.5')]))
q.append(push('no value after the start',[(1000,None),(110000,None),(116999,None),(117000,None),(117001,None),(130000,None),(131000,'20')]))
q.append(push('no plausibility limits',[(1000,'1000'),(2000,'-300')]))
out['pushed_as_room_sensor']=q
p=os.path.join(H,'../../specs/vectors/05-sensors.json'); json.dump(out,open(p,'w'),indent=1); print('->',os.path.normpath(p))
if '-v' in sys.argv:
    for k in('aht20_conversion','offsets','external_used_for_both','external_as_room_sensor'): print(k); [print('  ',x) for x in (out[k] if isinstance(out[k],list) else [out[k]])]
    for k in('aht20_timelines','pushed_as_room_sensor'):
        for x in out[k]: print(x['name'],x.get('measurements_started','')); [print('    ',y) for y in x['steps']]
