#!/usr/bin/env python3
"""How long after a loss does the original send the first ID 0 with CH enable 0? 66 start times, 50 ms apart, answers after 100 and 239 ms.

    python3 -I tools/re/sim_loss_delay_02.py
Uses the scenario code of gen_vectors_02.py up to its first polling run.
"""
import sys, os, tempfile
H=os.path.dirname(os.path.abspath(__file__)); G=os.path.join(H,'gen_vectors_02.py'); sys.argv=[G,tempfile.gettempdir()]
g={'__file__':G,'__name__':'gen'}; exec(compile(open(G).read().split('pl=[run(')[0],G,'exec'),g)
run,full,no_boiler,no_stm=(g[x] for x in ('run','full','no_boiler','no_stm'))
for lat in (100,239):
    for name,dead in (('boiler silent',no_boiler),('STM32 silent',no_stm)):
        r=[]
        for ph in range(0,3300,50):
            L=30000+ph; q=run('x',full,L+420000,lat=lat,events=[(L,'lost',dead)])['sent']
            r.append([t for t,w in q if int(w,16)>>16&255==0 and not int(w,16)>>8&1][0]-L)
        print(f'answers after {lat} ms, {name}: first "CH off" word after {min(r)/1000:.1f} to {max(r)/1000:.1f} s')
