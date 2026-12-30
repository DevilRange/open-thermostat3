#!/usr/bin/env python3
"""Fast version of xtemu for long runs: the interpreter is xtfast.c, compiled with the system C compiler on first use.

    from xtfast import Fast, f2b, b2f
    e = Fast(open('reference/firmware/3.0.0-stock.bin','rb').read())      # one image at a time per process
    e.wr(e.R+0x100, f2b(21.5), 4); e.rd(addr, n); e.get(addr, n); e.put(addr, bytes)
    r = e.call(0x42022524, obj, f2b(x), ...)      # result as 32-bit int; more than 6 arguments go to the stack
    e.stub(0x42013188, 0)                          # calls to this address return 0; e.calls() lists them with arguments
    e.now(12345)                                   # what the firmware's millisecond clock (0x40377540) returns

RAM is 0x3fc80000-0x3fcfffff, preset with the image's data segment; e.R = 0x3fcb0000 is free scratch space.
Self-test: python3 tools/re/xtfast.py   (compares with xtemu.py on random inputs of the PID)
"""
import ctypes, os, struct, subprocess, sys, tempfile
H = os.path.dirname(os.path.abspath(__file__))
b2f = lambda b: struct.unpack('<f', struct.pack('<I', b & 0xffffffff))[0]
f2b = lambda f: 0x7fc00000 if f != f else struct.unpack('<I', struct.pack('<f', f))[0]
def _lib():
    src = os.path.join(H, 'xtfast.c'); so = os.path.join(tempfile.gettempdir(), f'xtfast-{os.getuid()}-{int(os.stat(src).st_mtime)}.so')
    d = os.environ.get('XTFAST_DIR')
    if d: so = os.path.join(d, os.path.basename(so))
    if not os.path.exists(so):
        tmp = so + f'.{os.getpid()}'
        subprocess.run(['cc', '-O2', '-ffp-contract=off', '-mfma', '-shared', '-fPIC', '-o', tmp, src, '-lm'], check=True); os.replace(tmp, so)
    return ctypes.CDLL(so)
class Fast:
    R = 0x3fcb0000
    def __init__(s, fw):
        s.l = _lib(); s.l.xt_rd.restype = ctypes.c_uint32; s.err = ctypes.create_string_buffer(256)
        if s.l.xt_init(fw, len(fw)): raise ValueError('image too large')
    def rd(s, a, n): return s.l.xt_rd(ctypes.c_uint32(a), n)
    def wr(s, a, v, n): s.l.xt_wr(ctypes.c_uint32(a), ctypes.c_uint32(v & 0xffffffff), n)
    def get(s, a, n): b = ctypes.create_string_buffer(n); s.l.xt_get(ctypes.c_uint32(a), b, n); return b.raw
    def put(s, a, b): s.l.xt_put(ctypes.c_uint32(a), bytes(b), len(b))
    def stub(s, a, r=0): s.l.xt_stub(ctypes.c_uint32(a), ctypes.c_uint32(r))
    def now(s, ms): ctypes.c_uint32.in_dll(s.l, 'xt_now_ms').value = ms & 0xffffffff
    def call(s, pc, *args, wide=False):
        A = (ctypes.c_uint32 * max(1, len(args)))(*[x & 0xffffffff for x in args]); r = (ctypes.c_uint32 * 2)()
        if s.l.xt_call(ctypes.c_uint32(pc), A, len(args), r): raise RuntimeError((ctypes.c_char * 256).in_dll(s.l, 'xt_err').value.decode())
        return (r[0] | r[1] << 32) if wide else r[0]
    def calls(s):
        n = min(ctypes.c_int.in_dll(s.l, 'xt_ncalls').value, 256); o = (ctypes.c_uint32 * 7)(); out = []
        for i in range(n): s.l.xt_call_log(i, o); out.append((o[0], list(o)[1:]))
        return out
if __name__ == '__main__':
    import random, time
    sys.dont_write_bytecode = True; sys.path.insert(0, H); from xtemu import Emu
    fw = open(os.path.join(H, '../../reference/firmware/3.0.0-stock.bin'), 'rb').read(); a = Emu(fw); b = Fast(fw); random.seed(1); n = 300
    for i in range(n):
        st = [f2b(random.uniform(0, 40)), f2b(random.uniform(0, .1)), 10 | 80 << 8, f2b(random.uniform(10, 80))]; x = [f2b(random.uniform(5, 30)), f2b(random.uniform(5, 30))]
        res = []
        for e in (a, b):
            for j, v in enumerate(st): e.wr(e.R + 0x100 + 4 * j, v, 4)
            res.append((e.call(0x42022524, e.R + 0x100, *x), [e.rd(e.R + 0x100 + 4 * j, 4) for j in range(4)]))
        assert res[0] == res[1], (st, x, res)
    t = time.time(); k = 20000
    for i in range(k): b.call(0x42022524, b.R + 0x100, *x)
    print(f'xtfast ok: PID identical to xtemu on {n} random inputs; {k/(time.time()-t):.0f} PID calls/s')
