#!/usr/bin/env python3
"""Shows that the original 3.0.0 only starts heating if the image holds this unit's number (MAC); published files have it empty and sleep 600 s after each start.

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/re/unit_number.py blank|ok    blank = as published, ok = number filled in (F08, section 7)
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hwenv

if len(sys.argv) != 2 or sys.argv[1] not in ('blank', 'ok'): sys.exit(__doc__)
b = hwenv.Board(wifi=True, touch='GT911')                    # Board fills the number in
if sys.argv[1] == 'blank': b.s.wb(hwenv.MAC_BLOCK + 3, bytes(6))
try:
    b.run(3000)
except BaseException as e:
    print('ended:', type(e).__name__, str(e)[:300])
print(len(b.trace), 'hardware calls in 3 s; the last ones:')
for x in b.trace[-6:]: print({k: v if len(str(v)) < 80 else '...' for k, v in x.items()})
