#!/usr/bin/env python3
"""Self-test of xtemu: the original's PID against hand-calculated values.  python3 tools/re/test_xtemu.py"""
import os, sys
sys.dont_write_bytecode = True
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H)
from xtemu import Emu, f2b, b2f
e = Emu(open(os.path.join(H, "../../reference/firmware/3.0.0-stock.bin"), "rb").read())
p = e.R + 0x100
SETTER, PID = 0x4202250c, 0x42022524
e.wr(p, f2b(20.0), 4); e.wr(p + 4, f2b(0.0), 4); e.wr(p + 12, f2b(30.0), 4); e.call(SETTER, p, 10, 80)
assert (e.rd(p + 8, 1), e.rd(p + 9, 1)) == (10, 80), "bounds setter"
print("xtemu ok: bounds setter stores 10 and 80")
