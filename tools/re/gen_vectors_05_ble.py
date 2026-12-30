#!/usr/bin/env python3
"""Writes specs/vectors/05-ble.json by running the BLE thermometer code of 3.0.0 in tools/re/xtsim.py.   python3 tools/re/gen_vectors_05_ble.py

Executed originals: constructor 4203a354, set address 4203aff0, advertisement parser 4203a8d0 (called as the BLE event 4203aae4 does),
value store 4203a7fc, loss counter 4203a798, loss percentage 4203af10, "data still fresh" test 4203b648, connected-mode task 4203ab08.
Hooked (not executed): clock, logging, mutexes, snprintf, the NimBLE calls of the connected-mode task.
"""
import json, os, struct, sys
sys.dont_write_bytecode=True
H=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,H)
from xtsim import Sim, b2f, sx
fw=open(os.path.join(H,'../../reference/firmware/3.0.0-stock.bin'),'rb').read()
MAC='a4:c1:38:01:02:03'
class Ble:
    def __init__(k,addr=MAC):
        s=k.s=Sim(fw); s.now=1000; h=s.hooks; nul=lambda s,a:0
        h[0x40377540]=lambda s,a:s.now; h[0x4038a528]=lambda s,a:s.now; h[0x42013188]=nul        # clock, log
        h[0x403847e0]=nul; h[0x40384928]=nul                                                       # mutex take, give
        def snp(s,a): s._va=3; t=s.printf(s.cstr(a[2]),a[3:6],s.cursp); s.wb(a[0],t.encode()[:a[1]-1]+b'\0'); return len(t)
        h[0x4211c9a4]=snp
        k.o=s.R; s.call(0x4203a354,k.o); s.wr(k.o+0x28,1,1)
        k.addr=s.R+0x1000; s.wb(k.addr,addr.encode()+b'\0'); s.call(0x4203aff0,k.o,k.addr)
    def adv(k,addr,rssi,data,length=None,event=0):
        s=k.s; ev=s.R+0x1100; dp=s.R+0x1200; s.wb(dp,data+bytes(64))
        a=bytes.fromhex(addr.replace(':',''))[::-1]
        s.wb(ev,bytes(64)); s.wr(ev,7,1)                                                           # event type: advertisement
        s.wb(ev+4,bytes([event,len(data) if length is None else length,0])+a+struct.pack('b',rssi)); s.wr(ev+4+12,dp)
        s.call(0x4203aae4,ev,k.o)
    def state(k):
        s,o=k.s,k.o; t=s.rd(o+4)
        return dict(ready=s.rd(o+0x1c,1),temperature=b2f(t),temperature_bits=f'{t:08x}',humidity=s.rd(o+0x10,1),battery_mv=s.rd(o+8,2),battery_level=s.rd(o+10,1),
            rssi=sx(s.rd(o+0xc),32),last_seen_ms=s.rd(o+0x14),avg_interval_ms=s.rd(o+0x18),received=s.rd(o+0x170),lost=s.rd(o+0x174),
            loss_percent=s.call(0x4203af10,o),connect_wanted=s.rd(o+0x178,1))
    def fresh(k): return k.s.call(0x4203b648,k.o)
    def scan_list(k):
        s,o=k.s,k.o; r=[]
        for i in range(s.rd(o+0x15c)):
            b=s.rb(o+0x44+28*i,28); t,mv,bl,rs,hu=struct.unpack('<fHBbB',b[:9])
            r.append(dict(address=b[9:27].split(b'\0')[0].decode(),temperature=t,humidity=hu,battery_mv=mv,battery_level=bl,rssi=rs,connectable=b[27]))
        return r
def pv(t,h,mv,bl,cnt,flags=0,mac=MAC): return bytes([18,0x16,0x1a,0x18])+bytes.fromhex(mac.replace(':',''))[::-1]+struct.pack('<hHHBBB',t,h,mv,bl,cnt,flags)
def atc(t10,h,bl,mv,cnt,mac=MAC): return bytes([16,0x16,0x1a,0x18])+bytes.fromhex(mac.replace(':',''))+struct.pack('>hBBHB',t10,h,bl,mv,cnt)
FL=bytes([2,1,6]); xi=lambda n:bytes([n+3,0x16,0x95,0xfe])+bytes(range(0x50,0x50+n))
out={'source':'3.0.0-stock.bin, machine code run in tools/re/xtsim.py by tools/re/gen_vectors_05_ble.py','spec':'specs/05b-sensors.md','configured_address':MAC}
g=[]
def one(name,data,addr=MAC,rssi=-60,length=None,event=0,scan=False,conf=None):
    k=Ble(conf or MAC); b=k.state(); k.s.now=5000
    if scan: k.s.wr(k.o+0x29,1,1)
    k.adv(addr,rssi,data,length,event); a=k.state()
    c=dict(name=name,address=addr,rssi=rssi,event_type=event,data=data.hex(),length=len(data) if length is None else length,scan_mode=scan,accepted=a['last_seen_ms']==5000,after=a)
    if conf: c['configured_address']=conf
    if scan: c['scan_list']=k.scan_list()
    g.append(c)
one('custom format, no flags field',pv(2137,4567,2987,88,1))
one('custom format after a flags field (longer than the usual packet)',FL+pv(2137,4567,2987,88,1))
for t in (0,1,-1,5,-5,999,-1000,2150,2149,3333,8500,8501,-4000,-4001,32767,-32768,6553): one(f'temperature raw {t}',pv(t,5000,3000,100,7))
for h in (0,99,100,9999,10000,25599,25600,65535): one(f'humidity raw {h}',pv(2000,h,3000,100,7))
one('battery extremes low',pv(2000,5000,0,0,0)); one('battery extremes high',pv(2000,5000,65535,255,255,255))
one('address inside the payload differs from the sender',pv(2000,5000,3000,100,7,mac='a4:c1:38:ff:ff:ff'))
one('other sender with the accepted prefix',pv(2000,5000,3000,100,7),addr='a4:c1:38:01:02:04')
one('configured address requires the prefix a4:c1:38',pv(2000,5000,3000,100,7),addr='a4:c1:39:01:02:03')
one('rssi extremes',pv(2000,5000,3000,100,7),rssi=127); one('rssi extremes',pv(2000,5000,3000,100,7),rssi=-127)
one('scan response event',pv(2000,5000,3000,100,7),event=4)
one('ATC1441 format',atc(213,45,88,2987,1)); one('ATC1441 format after flags',FL+atc(213,45,88,2987,1))
one('BTHome v2',FL+bytes.fromhex('0e16d2fc4000580260090304a013'))
one('BTHome v2 with address and name',bytes.fromhex('020106 0a16d2fc4002c4090303bf13'.replace(' ','')))
one('custom format encrypted (11 bytes)',bytes([14,0x16,0x1a,0x18])+bytes(range(11)))
one('Xiaomi FE95, 14 byte payload, 21 bytes in all',FL+xi(14)); one('Xiaomi FE95, 12 byte payload, 31 bytes in all',FL+xi(12)+bytes([11,9])+b'LYWSD03MMC')
one('Xiaomi FE95, 14 byte payload, 18 bytes in all',xi(14)); one('Xiaomi FE95, 12 byte payload, 19 bytes in all',FL+xi(12))
one('empty',b''); one('one byte',b'\x01'); one('zero length field first',b'\0'+pv(2000,5000,3000,100,7))
p=pv(2000,5000,3000,100,7)
for n in (1,2,3,4,10,17,18): one(f'custom format cut to {n} bytes',p[:n])
one('length field too large',bytes([19])+p[1:]); one('length field too small',bytes([17])+p[1:]); one('custom format with one extra byte in the field',bytes([19])+p[1:]+b'\0')
one('length field ff',b'\xff'+p[1:]); one('custom format followed by junk',p+b'\x05\x09ab')
one('other service data before the custom format',bytes([4,0x16,0x0f,0x18,0x64])+p); one('other field types before the custom format',bytes([2,0x0a,0])+bytes([3,3,0x1a,0x18])+p)
one('service data field too short, then the custom format',bytes([2,0x16,0])+p); one('service data field with only the UUID, then the custom format',bytes([3,0x16,0x1a,0x18])+p)
one('scan mode: custom format is listed',p,scan=True); one('scan mode: unknown sender is listed',p,addr='a4:c1:38:01:02:04',scan=True)
one('scan mode: FE95 is listed as connectable',FL+xi(14),scan=True)
# published example packets (sources in docs/research/ble-thermometers.md); the configured address is that of the packet
M2='a4:c1:38:aa:bb:cc'
for n,h in (('published [P12]: ATC1441','10161a18a4c138aabbcc00ce33430a6ec3'),('published [P12]: custom format, 19.00 degrees','12161a18ccbbaa38c1a46c07fa13d60a52090f'),
    ('published [P12] with flags field before it: custom format','02010612161a18ccbbaa38c1a46c07fa13d60a52090f'),('derived from [P12]: custom format without the last byte (device without trigger function)','11161a18ccbbaa38c1a46c07fa13d60a5209'),
    ('published [P12]: custom format, encrypted','0e161a18bd86c53ffab900c1515859'),('published [P12]: ATC format, encrypted','0b161a18bde9b75db856f303'),
    ('published [P12]: BTHome v2, temperature packet','0e16d2fc4000d60150028007038a13'),('published [P12]: BTHome v2, voltage packet','0b16d2fc4000d90cd10a1000'),
    ('published [P12]: BTHome v2, encrypted','1416d2fc4195b0efda789dd953b02600009341626f'),('published [P11]: BTHome v1','0b161c182302c4090303bf13'),
    ('published [P12]: stock MiBeacon, plain','151695fe50585b051bccbbaa38c1a40d1004be000002'),('published [P12]: stock MiBeacon, encrypted','1a1695fe58585b05f4ccbbaa38c1a413df92a81cb30000acc46fda')):
    one(n,bytes.fromhex(h),addr=M2,conf=M2)
out['single_packets']=g
def seq(name,steps,addr=MAC):
    k=Ble(addr); r=[]
    for st in steps:
        k.s.now=st['at_ms']
        if 'data' in st: k.adv(st.get('address',MAC),st.get('rssi',-60),bytes.fromhex(st['data']))
        r.append(dict(st,fresh=k.fresh(),after=k.state()))
    return dict(name=name,steps=r)
P=lambda t,c,**kw:dict(at_ms=t,data=pv(2100,5000,3000,100,c).hex(),counter=c,**kw)
W=lambda t:dict(at_ms=t)
q=[]
q.append(seq('interval average, every packet received',[P(1000+10000*i,10+i) for i in range(8)]))
q.append(seq('interval average with lost packets',[P(1000,1),P(21000,3),P(61000,7),P(71000,8),P(101000,11)]))
q.append(seq('repeated packet',[P(1000,5),P(1100,5),P(1200,5),P(11000,6)]))
q.append(seq('counter wraps',[P(1000,254),P(11000,255),P(21000,0),P(31000,1)]))
q.append(seq('counter wraps with a loss',[P(1000,253),P(31000,1)]))
q.append(seq('counter goes back (sensor restarted)',[P(1000,200),P(11000,3)]))
for d in (1,2,31,32,33,34,128,254): q.append(seq(f'counter jump {d}',[P(1000,10),P(1000+10000*d,(10+d)&255)]))
q.append(seq('two packets in the same millisecond',[P(1000,1),P(1000,2)]))
q.append(seq('silence, average interval 60 s (start value)',[P(1000,1)]+[W(1000+t) for t in (89999,90000,90001,179999,180000,180001,480000,480001)]))
q.append(seq('silence after fast packets',[P(1000+2500*i,i) for i in range(20)]+[W(48500+t) for t in (89999,90000,90001,120000)]))
q.append(seq('silence after slow packets',[P(1000+600000*i,i) for i in range(6)]+[W(3001000+t) for t in (479999,480000,480001)]))
q.append(seq('loss percentage',[P(1000,1),P(2000,3),P(3000,6),P(4000,16)]))
out['sequences']=q
class Done(Exception): pass
def conn(raw,rssi=-70,fail=None,prev=None):
    k=Ble(); s,h=k.s,k.s.hooks; s.now=5000; G=0x3fca8300; s.wr(0x3fca8328,k.o)
    s.wb(0x3fca8320,b'\0'+bytes.fromhex(MAC.replace(':',''))[::-1]); s.wr(0x3fca8327,1,1); s.wr(0x3fca831c,1); s.wr(0x3fc9de3e,0xffff,2)
    ok=lambda s,a:0
    for f in (0x42052ba0,0x42053450,0x42053044,0x403865cc): h[f]=ok
    h[0x40384434]=lambda s,a: 1 if a[1] else 0                                                     # semaphore: empty when polled, given when waited for
    def connect(s,a): s.wr(0x3fca831a,fail!='connect',1); s.wr(0x3fc9de3e,1,2); return 0
    def svc(s,a): s.wr(0x3fca8312,fail!='service',1); return 0
    def chr_(s,a): s.wr(0x3fca8311,fail!='characteristic',1); return 0
    def read(s,a): s.wr(0x3fca8308,fail!='read',1); s.wr(0x3fca830a,min(5,len(raw)),2); s.wb(0x3fca830c,raw[:5]); return 0
    def getrssi(s,a): s.wr(a[1],rssi&255,1); return 0
    h[0x42052dc4]=connect; h[0x420523e4]=ok; h[0x42050f84]=svc; h[0x42050ffc]=chr_; h[0x42051084]=read; h[0x4205374c]=getrssi
    def done(s,a): raise Done
    h[0x403864dc]=done
    try: s.call(0x4203ab08)
    except Done: pass
    r=k.state(); return dict(value=raw.hex(),rssi=rssi,failure=fail,accepted=r['last_seen_ms']==5000,next_attempt_in_ms=s.rd(0x3fca8338)-s.now,after=r)
c=[]
for t in (0,1,-1,2137,2150,-1000,3333,32767,-32768): c.append(conn(struct.pack('<hBH',t,45,2987)))
for mv in (0,2199,2200,2201,2208,2209,2650,3098,3099,3100,3101,65535): c.append(conn(struct.pack('<hBH',2000,45,mv)))
c.append(conn(struct.pack('<hBH',2000,255,3000))); c.append(conn(b'\1\2\3\4')); c.append(conn(b'')); c.append(conn(b'\1\2\3\4\5\6'))
for f in ('connect','service','characteristic','read'): c.append(conn(struct.pack('<hBH',2000,45,3000),fail=f))
out['connected_mode']=c
p=os.path.join(H,'../../specs/vectors/05-ble.json')
json.dump(out,open(p,'w'),indent=1); print(len(g),'single,',len(q),'sequences,',len(c),'connected ->',os.path.normpath(p))
if '-v' in sys.argv:
    for x in g: print(x['accepted'],x['name'],{a:b for a,b in x['after'].items() if a in('temperature','humidity','battery_mv','battery_level','rssi','connect_wanted','received','lost')},x.get('scan_list',''))
    for x in q:
        print(x['name'])
        for y in x['steps']: print('   ',y['at_ms'],y.get('counter'),'fresh' if y['fresh'] else 'STALE',{a:b for a,b in y['after'].items() if a in('avg_interval_ms','received','lost','loss_percent')})
    for x in c: print(x['value'],x['failure'],x['accepted'],x['next_attempt_in_ms'],{a:b for a,b in x['after'].items() if a in('temperature','humidity','battery_mv','battery_level','rssi','received','lost','ready')})
