#!/usr/bin/env python3
"""Faults of the original 3.0.0 around the network and the saving of settings, shown with its own code (docs/original-bugs.md).

    python3 -I tools/re/netfaults.py portal|routes|retry|saving|login
portal    B149: set-up page after a wrong password; what ESP-IDF's reset function changes; what the next start does with the data kept
routes    B150: memory left behind by every stop and start of the web server
retry     B151: does the 30 s retry ever run?
saving    B154: a change between the saving pass and the next one
login     B153: answer to a page without a session, by length of the `Accept` header
One core, less than 2 minutes each: OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/re/netfaults.py ...
Stand-ins: Wi-Fi driver, sockets, NVS, clock. Everything named above is the original's code, the provisioning manager and the HTTP library's route table included.
"""
import collections, itertools, os, sys
sys.dont_write_bytecode=True; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from ifenv import *
NET=0x3fca5f1c; WIFI,PROV=0x42003dcc,0x42003dc8                                      # Wi-Fi manager object; +4 link lost, +5 has a network, +6 set-up closed, +7 scan. Pointers to the event names
class Portal(If):
    def __init__(k):
        super().__init__(); s=k.s; k.kept=b''; k.queue=[]; s.hooks.pop(0x42013228,None)
        c=k.ctx=k.alloc(0x200); s.wb(c,bytes(0x200)); s.wr(0x3fca85fc,c); s.wr(0x3fca8600,0x3fcaff10); s.wr(c+0x30,2)          # provisioning manager: started, waits for data
        for a in (0x420ed31c,0x4037df40,0x420edabc,0x420b79b0): s.hooks[a]=lambda s,a:0
        s.hooks[0x420ed948]=lambda s,a:setattr(k,'kept',s.rb(a[1],0xb8)) or 0; s.hooks[0x420ed9b0]=lambda s,a:s.wb(a[1],k.kept.ljust(0xb8,b'\0')) or 0
        s.hooks[0x4201359c]=lambda s,a:k.cs('host'); s.hooks[0x42005e3c]=lambda s,a:k.cs('ESP_FAIL' if a[0]==0xffffffff else hex(a[0]))
        def event(s,a): p=k.alloc(256); s.wb(p,s.rb(a[1],min(a[2],200)) if a[1] else bytes(8)); k.queue.append((a[0],p)); return 0
        s.hooks[0x42049bbc]=event; s.wr(NET+4,1,1); s.wr(NET+5,0,1); s.wr(NET+6,0,1)
    def data(k): return tuple(x.split(b'\0')[0].decode() for x in (k.kept[:32],k.kept[32:96]))
    def base(k,p): return k.s.rd(k.s.rd(p))
    def deliver(k):
        while k.queue: i,p=k.queue.pop(0); k.s.call(0x420342f0,NET,k.base(PROV),i,p)
    def request(k,h,body=b''): s=k.s; k.req={'b':body,'h':{}}; k.res={'status':'200 OK','h':[],'body':None}; r=k.alloc(0x240); s.wb(r,bytes(0x240)); s.wr(r+0x20c,len(body)); s.call(h,r); k.deliver(); return k.res['body'].decode()
    def configure(k,ssid,pw): return k.request(0x42034fb4,json.dumps({'ssid':ssid,'password':pw},separators=(',',':')).encode())
    def lost(k,reason): s=k.s; p=k.alloc(64); s.wb(p,bytes(39)+bytes([reason])+bytes(24)); s.call(0x42049fd8,0,k.base(WIFI),5,p); s.call(0x420342f0,NET,k.base(WIFI),5,p); k.deliver(); return k.request(0x4203514c)
def portal():
    for reset in (0,1):
        k=Portal(); print('with wifi_prov_mgr_reset_sm_state_on_failure() after each failure' if reset else 'as it is'); fail=lambda r:(k.lost(r),reset and k.s.call(0x4204ba00))[0]
        print('  wrong name     ',k.configure('hme','right'),fail(201),'kept:',k.data()); print('  wrong password ',k.configure('home','wrong'),fail(15),'kept:',k.data()); print('  right          ',k.configure('home','right'),'kept:',k.data(),flush=True)
    for kept in (b'home',b''):
        k=If(); s=k.s; got=[]; s.hooks.pop(0x42013228,None); s.wr(0x3fca8600,0x3fcaff10); s.hooks[0x4201359c]=lambda s,a:k.cs('host')
        for a,n in ((0x42033ae8,'set-up portal'),(0x42033db0,0),(0x4204ad54,0),(0x4204afc8,0),(0x42033a40,0),(0x4203386c,0),(0x420124c4,0),(s.rd(0x42003dc0),'station'),(s.rd(0x42003df8),0),(s.rd(0x42003df4),0)): s.hooks[a]=lambda s,a,n=n:got.append(n) or 0 if n else 0
        s.hooks[0x420ed9b0]=lambda s,a:s.wb(a[1],kept.ljust(0xb8,b'\0')) or 0; s.call(0x42033e78,NET,1); print('next start, network name kept:',kept,'->',got)
def routes():
    k=If(); s=k.s; net=[1]; asked={}; alloc=k.alloc; count=[]
    def al(n): p=alloc(n); asked[p]=n; return p
    k.alloc=s.malloc=al; s.hooks[0x42013228]=lambda s,a:net[0]; s.hooks.pop(0x420c31b4)                                                    # real httpd_register_uri_handler
    def start(s,a): h=k.alloc(0x320); s.wb(h,bytes(0x320)); t=k.alloc(288); s.wb(t,bytes(288)); s.wr(h+0x80,t); s.wr(h+0x1e,72,2); s.wr(a[0],h); return 0
    def stop(s,a): t=s.rd(a[0]+0x80); count.append(sum(s.rd(t+4*i)>0 for i in range(72))); s.call(0x420c338c,a[0]); k.release(t); k.release(a[0]); return 0      # real removal of all routes
    s.hooks[0x420c15d8]=start; s.hooks[0x420c1974]=stop; s.hooks[0x4203c0c8]=lambda s,a:0; s.wr(0x3fca7f0c,0,1); old=set(k.size)
    for i in range(4):
        for net[0] in (1,0): s.call(0x4202d9e8,WEB); s.now+=1000
        new=[asked[p] for p in k.size if p not in old]; old=set(k.size); heap=sum(max(12,(n+3)&~3)+4 for n in new)
        print(f'Wi-Fi back and lost, {i+1}: {count[-1]} routes; left behind {len(new)} blocks, {sum(new)} bytes, {heap} with 4 bytes of the heap per block',dict(collections.Counter(new)),flush=True)
    for kb in (95,150): print(kb,'KB free: used up after',kb*1024//heap,'losses; 40 KB left after',(kb-40)*1024//heap)
def retry():
    k=If(); s=k.s; s.hooks.pop(0x42013228,None); S0=k.snap(); c=[]; s.hooks[0x420b79b0]=lambda s,a:c.append(s.now) or 0x3002; s.hooks[0x4204b908]=lambda s,a:0
    for f in itertools.product((0,1),repeat=4):
        k.restore(S0); c.clear(); [s.wr(NET+4+i,x,1) for i,x in enumerate(f)]
        for _ in range(600): s.call(0x42033bdc,NET); s.now+=500
        print(dict(zip(('link lost','has network','set-up closed','scan'),f)),'connected',s.call(0x42013228),'retries in 5 min',len(c),flush=True)
    k.restore(S0); c.clear(); s.wr(NET+4,0,1); s.wr(NET+5,1,1); s.wr(NET+6,1,1); p=k.alloc(64); s.wb(p,bytes(39)+bytes([200])+bytes(24)); s.call(0x420342f0,NET,s.rd(s.rd(WIFI)),5,p)
    for _ in range(7200): s.call(0x42033bdc,NET); s.now+=500
    print('connection lost, driver refuses the new attempt: attempts within an hour',len(c),'connected',s.call(0x42013228))
def saving():
    for name,change,late in (('no change',None,0),('same setting',{'pidKp':26.0},0),('another setting',{'chMin':41.0},0),('same setting, one pass later',{'pidKp':26.0},1)):
        k=If(); k.vals(); k.save(); s=k.s; loop=lambda n:[(s.call(0x420137cc,PREFS),setattr(s,'now',s.now+100)) for _ in range(n)]
        loop(1); k.http('POST','/save-config',{'pidKp':25.0})
        while k.dirty(): loop(1)
        loop(late); change and k.http('POST','/save-config',change); loop(6000); k.http('POST','/save-config',{'pidKi':0.02}); loop(6000); print('after the saving pass:',name,'-> unsaved 20 min later:',k.dirty(),flush=True)
def login():
    k=If(); k.http('POST','/save-config',{'webAuthEn':True,'webAuthPass':'example'}); page='text/html,application/xhtml+xml,application/xml;q=0.9,'
    for n,a in (('Chrome 159',page+'image/jxl,image/avif,image/webp,image/apng,*/*;q=0.8,application/signed-exchange;v=b3;q=0.7'),('Safari, Firefox',page+'*/*;q=0.8')): x=k.http('GET','/',headers={'Accept':a}); print(n,len(a),'characters:',x[0],[v for h,v in x[1] if h=='Location'],x[2])
if __name__=='__main__': {f.__name__:f for f in (portal,routes,retry,saving,login)}[sys.argv[1]]()
