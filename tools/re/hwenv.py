#!/usr/bin/env python3
"""Boots the complete original 3.0.0 on a PC and records every call it makes into the ESP-IDF drivers.

    from hwenv import Board
    b = Board(wifi=True, touch='GT911')        # hardware around the ESP32: network, touch controller, AHT20, STM32, boiler
    b.run(3000)                                # start app_main and run 3000 ms of virtual time, all tasks included
    b.trace                                    # [{"t": ms, "task": name, "call": ESP-IDF function, ...arguments}, ...]
    b.touch_at(240, 240); b.run(500); b.touch_up(); b.log; b.nvs

The original's own code runs from app_main on: every task, LVGL, LovyanGFX, the AHT20 library. Hooked is what lies below: FreeRTOS, the ESP-IDF
drivers, network and Bluetooth stacks, C library functions that live in ROM. Peripheral registers are a memory that notes writes.

What the clock can and cannot show: code takes no time, only delays, timeouts and simulated devices do. Among tasks that are ready, the one with the
highest priority runs first until it waits. So the order inside a task is exact; the order between two tasks is one possible order.
Builds on xtsim.py. Nothing here talks to a network or to hardware.
"""
import os, re, struct, sys, threading
sys.dont_write_bytecode = True
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H)
from xtsim import f2b, b2f, sx, M, p2d, d2p
from xtui import Big
import ifenv
from hwdrivers import Drivers, caps_text
from hwnet import Network
FW = os.path.join(H, '../../reference/firmware/3.0.0-stock.bin')
threading.stack_size(64 << 20); sys.setrecursionlimit(200000)
CONSTRUCTORS = (0x42011e30, 0x42019664, 0x4201e744, 0x42022348, 0x4202bd04, 0x4202d010, 0x420332bc, 0x4203a0ec, 0x4203d1f4, 0x420462f0)   # table at 0x3c229040, vendor's part
MAC_BLOCK = 0x3fc9dda8                                       # per-unit block of the image; the MAC address stands at +3
FOREVER = 0xffffffff
PICTURE = 480 * 480 * 2                                      # bytes of the frame buffer
APP_CODE = ((0x4200e400, 0x42046ed4), (0x42120000, 0x42124200), (0x40377540, 0x40377614), (0x403774e8, 0x4037753d))    # vendor code, LovyanGFX, AHT20 library
ERR = {0: 'ESP_OK', 0x105: 'ESP_ERR_NOT_FOUND', 0x107: 'ESP_ERR_TIMEOUT', 0x103: 'ESP_ERR_INVALID_STATE'}
class Cpu(ifenv.S2, Big):
    """xtsim with PSRAM, RTC memory and peripheral registers."""
    PS = 0x3c800000; PSLEN = 0x800000; RTC = 0x600fe000; SLOW = 0x50000000                 # RTC fast and RTC slow memory; the slow one survives a restart
    def __init__(s, fw, board):
        s.board = board; s.ps = bytearray(s.PSLEN); s.rtc = bytearray(0x2000); s.slow = bytearray(0x2000); s.reg = {}; s.ret = 0
        super().__init__(fw); s.ur = {0xe7: 0x3fcaf000}
        for v, e, o in s.rom: s._load_rtc(v, fw[v + o:e + o])
        s.rom = [x for x in s.rom if x[0] >> 24 not in (0x60, 0x50)]
    def _load_rtc(s, v, d):
        if v >> 24 == 0x60: s.rtc[v - s.RTC:v - s.RTC + len(d)] = d
        if v >> 24 == 0x50: s.slow[v - s.SLOW:v - s.SLOW + len(d)] = d; s.slow_loaded = (v - s.SLOW, len(d))
    def _where(s, a):
        if s.PS <= a < s.PS + s.PSLEN: return s.ps, a - s.PS
        if s.RTC <= a < s.RTC + len(s.rtc): return s.rtc, a - s.RTC
        if s.SLOW <= a < s.SLOW + len(s.slow): return s.slow, a - s.SLOW
        return None, 0
    def rb(s, a, n):
        m, o = s._where(a)
        return bytes(m[o:o + n]) if m is not None else super().rb(a, n)
    def rd(s, a, n=4):
        o = a - s.RAM
        if 0 <= o < len(s.ram): return int.from_bytes(s.ram[o:o + n], 'little')
        o = a - s.PS
        if 0 <= o < s.PSLEN: return int.from_bytes(s.ps[o:o + n], 'little')
        if 0x60000000 <= a < s.RTC: return s.board.reg_read(a)
        return int.from_bytes(s.rb(a, n), 'little')
    def wr(s, a, v, n=4):
        o = a - s.RAM
        if 0 <= o < len(s.ram):
            if a % n: raise Exception(f'unaligned write {a:#x}')
            s.ram[o:o + n] = (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'); return
        if 0x60000000 <= a < s.RTC: s.board.reg_write(a, v & M); return
        m, o = s._where(a)
        if m is None: raise Exception(f'bad write {a:#x}')
        m[o:o + n] = (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little')
    def wb(s, a, b):
        m, o = s._where(a)
        if m is None: m, o = s.ram, a - s.RAM
        if not 0 <= o <= len(m) - len(b): raise Exception(f'bad write {a:#x}')
        m[o:o + len(b)] = b
    def decode(s, pc):
        w = int.from_bytes(s.rb(pc, 3).ljust(3, b'\0'), 'little')
        if w & 0xffffff == 0x03eb00 | (w & 0xf0) and w >> 16 == 3 and w >> 8 & 255 == 235:                     # rsr PRID: bit 13 = core
            t = w >> 4 & 15; return 3, lambda a: a.__setitem__(t, 0xabab if s.board.core() else 0xcdcd)
        return super().decode(pc)
    def _enter(s, pc, a):
        s.ret = a[0]; b = s.board
        if pc not in s.hooks and b.strict: b.check(pc, a[0])
        return super()._enter(pc, a)
class Stop(BaseException): pass
class Task:
    def __init__(t, b, name, prio, stack, core, fn, arg):
        t.b, t.name, t.prio, t.stack, t.core, t.fn, t.arg = b, name, prio, stack, core, fn, arg
        t.go = threading.Semaphore(0); t.state = 'ready'; t.wake = None; t.waits = None; t.result = 0; t.seq = b.next_seq(); t.ctx = None
        t.handle = b.s.malloc(16); b.task_by_handle[t.handle] = t; t.sp = b.new_stack()
        t.thread = threading.Thread(target=t.main, daemon=True); t.thread.start()
    def main(t):
        t.go.acquire(); b = t.b
        try:
            if b.stopping: return
            t.fn(b.s) if callable(t.fn) else b.s.call(t.fn, t.arg, sp=t.sp)
            raise Exception(f'task {t.name} returned')
        except Stop: pass
        except BaseException as e:
            b.error = b.error or e; b.host.release()
class Board(Drivers, Network):
    def __init__(b, fw=None, nvs=None, wifi=False, touch='GT911', aht20=True, stm32=True, boiler=True, reset_reason='power on', state='valid', rtc=None, before=None):
        fw = bytearray(fw or open(FW, 'rb').read()); b.trace = []; b.log = []; b.us = 0; b.strict = True; b.unknown = {}
        b.nvs = nvs if nvs is not None else {}; b.net = dict(present=wifi, connected=False, started=False); b.touch = touch; b.point = None; b.aht = aht20
        b.stm = dict(present=stm32, boiler=boiler, rx=b'', reset=1, answer_ms=100, sensors_ms=5000, seen=[], boot=False, want=None, part=b'', flash={}); b.ota_state = state; b.unix = 0; b.reset_reason = reset_reason
        b.tasks = []; b.seq = 0; b.task_by_handle = {}; b.cur = None; b.host = threading.Semaphore(0); b.stopping = False; b.error = None; b.events = []; b.ended = None
        b.queues = {}; b.stacks = 0; b.size = {}; b.free = {}; b.pins = {}; b.spi = {}; b.driver = 0; b.lost = []; b.isr = {}; b.evh = []; b.locks = {}; b.uart_open = False; b.wdt = {}
        b.temperature = 21.0; b.humidity = 45.0; b.aht_ready = 0; b.stdin = b''; b.regs_seen = []; b.gt_reg = 0; b.gt_config = bytearray(185); b.gt_config[1:5] = struct.pack('<HH', 480, 480); b.gt_config[184] = -sum(b.gt_config) & 255; b.mute = 0
        s = b.s = Cpu(bytes(fw), b); s.limit = 1 << 60; s.heap = 0x3fcb0000; b.psheap = s.PS
        s.malloc = lambda n: b.alloc(n, 0x800)
        if rtc:                                                                                                # RTC slow memory of the run before; the boot loader loads only its own part
            o, n = s.slow_loaded; keep = s.slow[o:o + n]; s.slow[:] = rtc; s.slow[o:o + n] = keep
        if before:                                                                                             # warm restart: esp_restart() only resets the CPUs and a few units, not GPIO, GPIO matrix and IO MUX
            s.reg.update({a: v for a, v in before.s.reg.items() if 0x60004000 <= a < 0x60005000 or 0x60009000 <= a < 0x6000a000}); b.pins.update(before.pins)
        s.wb(MAC_BLOCK + 3, bytes(range(0xa1, 0xa7))); b.mac = bytes(range(0xa1, 0xa7))
        b._library(); b._rtos(); b._drivers(); b._network()
        sp = b.new_stack()
        for f in reversed(CONSTRUCTORS): s.call(f, sp=sp)
        if stm32: b.after(3000, b.stm_sensors)
        b.main = b.spawn('main', 1, 4608, 0, 0x42010fe0, 0)
    # ---- memory
    def alloc(b, n, caps=0x800):
        n = (n + 23) & ~15; p = b.free.get((n, caps & 0x400), [])
        if p: p = p.pop()
        elif caps & 0x400: p = b.psheap; b.psheap += n + 64 & ~63
        else:
            p = b.s.heap; b.s.heap += n
            if p + n > 0x3fd00000: raise Exception('internal heap full')
        b.size[p] = (n, caps & 0x400); return p
    def release(b, p):
        if p in b.size: b.free.setdefault(b.size.pop(p), []).append(p)
    def new_stack(b):  # there is room for 48; the original makes a task for every question to a weather service, so those of ended tasks are used again
        for t in b.tasks:
            if t.state == 'dead' and t.sp: sp, t.sp = t.sp, None; return sp
        b.stacks += 1; return 0x3fd00000 + b.stacks * 0x8000 - 0x100
    # ---- trace
    def now(b): return round(b.us / 1000, 3)
    def ev(b, call, **k):
        if b.mute: return
        if 'cmd' in b.spi and call != 'panel_command': b.flush()                                               # a panel command ends where the next event starts
        t = b.now(); b.trace.append({'t': int(t) if t == int(t) else t, 'task': b.cur.name if b.cur else 'interrupt' if b.tasks else 'start', 'call': call, **k})
    def app(b, a=None):
        """True if the call being hooked comes from vendor code or LovyanGFX, not from inside a library."""
        a = (b.s.ret if a is None else a) & 0x3fffffff | 0x40000000
        return any(lo <= a < hi for lo, hi in APP_CODE)
    NATIVE = ((0x42071930, 0x420986fc), (0x42111c00, 0x42112300), (0x4211a500, 0x42120000), (0x42124200, 0x42130000), (0x4200a000, 0x4200a600))  # LVGL, C++ and C library: run as they are
    def check(b, pc, ret):
        if b.driver or any(lo <= pc < hi for lo, hi in APP_CODE + b.NATIVE): return
        if pc not in b.unknown: b.unknown[pc] = ret
        raise Exception(f'unhooked function {pc:#x} called from {ret & 0x3fffffff | 0x40000000:#x} in {b.cur.name if b.cur else "-"}')
    def native(b, addr, note):
        """Traces a driver function and then runs the original's own copy of it, so that registers and lists end up as on the board."""
        def f(s, a):
            a0, sp = s.ret, s.cursp; note(s, a); A = [0] * 16; A[0], A[1] = a0, sp; A[2:8] = a[:6]; b.driver += 1
            try: s.run(addr, A)
            finally: b.driver -= 1
            return A[2], A[3]
        b.s.hooks[addr] = f
    # ---- scheduler: one task runs at a time; time moves only when all wait
    def next_seq(b): b.seq += 1; return b.seq
    def core(b): return 1 if b.cur and b.cur.core == 1 else 0
    def spawn(b, name, prio, stack, core, fn, arg):
        t = Task(b, name, prio, stack, core, fn, arg); b.tasks.append(t); return t
    def after(b, ms, fn): b.events.append((b.us + int(ms * 1000), b.next_seq(), fn))
    def save(b): s = b.s; return s.f[:], s.b, s.sar, s.acc, s.cursp, dict(s.ur), s.ret
    def load(b, c): s = b.s; s.f[:], s.b, s.sar, s.acc, s.cursp = c[:5]; s.ur.clear(); s.ur.update(c[5]); s.ret = c[6]
    def _pick(b):
        while True:
            if b.error or b.stopping or b.ended: return None
            r = [t for t in b.tasks if t.state == 'ready']
            if r: return min(r, key=lambda t: (-t.prio, t.seq))
            times = [e[0] for e in b.events] + [t.wake for t in b.tasks if t.state == 'wait' and t.wake is not None]
            if not times: raise Exception('nothing left to do')
            n = min(times)
            if n > b.stop_at: b.us = b.stop_at; return None
            b.us = max(b.us, n)
            due = sorted(e for e in b.events if e[0] <= b.us)
            if due:
                b.events.remove(due[0]); c, b.cur = b.cur, None; ctx = b.save(); due[0][2](); b.load(ctx); b.cur = c; continue
            for t in b.tasks:
                if t.state == 'wait' and t.wake is not None and t.wake <= b.us: b.ready(t, 0)
    def ready(b, t, result):
        if t.waits is not None and t in t.waits: t.waits.remove(t)
        t.state = 'ready'; t.wake = None; t.waits = None; t.result = result; t.seq = b.next_seq()
    def _switch(b, me):
        """Hands the processor to the next task (or to the host). Returns when `me` runs again."""
        ctx = b.save()
        try: n = b._pick()
        except Exception as e: b.error = e; n = None
        if n is me and me is not None: return
        if n: b.cur = n; n.go.release()
        else: b.host.release()
        if me is None: return
        me.go.acquire()
        if b.stopping: raise Stop()
        b.cur = me; b.load(ctx)
    def wait(b, ms, queue=None):
        """The current task waits; result 0 = time is up."""
        t = b.cur; t.state = 'wait'; t.wake = None if ms == FOREVER else b.us + int(ms * 1000); t.waits = queue
        if queue is not None: queue.append(t)
        b._switch(t); return t.result
    def yield_(b):
        """After something became ready: a higher priority runs at once."""
        t = b.cur
        if t and any(x.state == 'ready' and x.prio > t.prio for x in b.tasks if x is not t): b._switch(t)
    def run(b, ms):
        """Runs until `ms` later, a restart, or deep sleep."""
        b.stop_at = b.us + int(ms * 1000)
        if b.ended: return b
        c = b.cur; b.cur = None
        try: n = b._pick()
        except Exception as e: b.error = e; n = None
        if n: b.cur = n; n.go.release(); b.host.acquire()
        b.cur = None
        if b.error: e = b.error; b.close(); raise e
        return b
    def close(b):
        b.stopping = True
        for t in b.tasks: t.go.release()
        for t in b.tasks: t.thread.join(5)
    def interrupt(b, fn, arg):
        """Runs an interrupt handler of the firmware now."""
        ctx = b.save(); b.s.call(fn, arg, sp=0x3fdf0000); b.load(ctx)
    def end(b, why):
        b.ended = why; b.cur.state = 'dead'; b.host.release(); b.cur.go.acquire(); raise Stop()
    # ---- FreeRTOS
    def _rtos(b):
        s = b.s; h = s.hooks; arg = lambda i: s.rd(s.cursp + 4 * (i - 6))
        def create(s, a):
            name = s.cstr(a[1]); core = arg(6); core = core if core in (0, 1) else None
            b.ev('xTaskCreatePinnedToCore', name=name, stack=a[2], priority=a[4], core=core)
            t = b.spawn(name, a[4], a[2], core, a[0], a[3])
            if a[5]: s.wr(a[5], t.handle)
            b.yield_(); return 1
        h[0x40387094] = create
        def delay(s, a):
            if b.app(): b.ev('vTaskDelay', ms=a[0])
            if a[0]: b.wait(a[0])
            return 0
        h[0x403865cc] = delay
        def delete(s, a):
            t = b.task_by_handle[a[0]] if a[0] else b.cur; b.ev('vTaskDelete', name=t.name); t.state = 'dead'
            if t is b.cur: b._switch(t)
            return 0
        h[0x403864dc] = delete
        h[0x4038619c] = lambda s, a: b.cur.handle if b.cur else 0
        h[0x40386484] = lambda s, a: 1000                                                                     # uxTaskGetStackHighWaterMark
        def qnew(n, size, count=0): p = s.malloc(16); b.queues[p] = dict(n=n, size=size, q=[b''] * count, rx=[], tx=[], owner=None, depth=0); return p
        b.qnew = qnew
        def q_create(s, a):
            p = qnew(a[0], a[1])
            if b.app(): b.ev('xQueueCreate', length=a[0], item_size=a[1])
            return p
        h[0x40383f84] = q_create
        def mutex(s, a):
            if b.app(): b.ev('xSemaphoreCreateMutex')
            return qnew(1, 0, 1)
        h[0x403841fc] = mutex
        def send(s, a):
            Q = b.queues[a[0]]; item = s.rb(a[1], Q['size']) if Q['size'] else b''
            while len(Q['q']) >= Q['n']:
                if not a[2] or not b.wait(a[2], Q['tx']): return 0
            Q['q'].insert(0, item) if a[3] == 1 else Q['q'].append(item)
            if Q['rx']: b.ready(Q['rx'][0], 1); b.yield_()
            return 1
        h[0x40384084] = send; h[0x4038422c] = lambda s, a: send(s, [a[0], a[1], 0, 0])
        def recv(s, a, buf=True):
            Q = b.queues[a[0]]; w = a[2] if buf else a[1]; end = None if w == FOREVER else b.us + w * 1000
            while not Q['q']:
                left = FOREVER if end is None else (end - b.us) / 1000
                if left <= 0 or not b.wait(left, Q['rx']): return 0
            x = Q['q'].pop(0)
            if buf and Q['size']: s.wb(a[1], x)
            if Q['tx']: b.ready(Q['tx'][0], 1); b.yield_()
            return 1
        h[0x4038436c] = recv; h[0x40384580] = lambda s, a: recv(s, [a[0], a[1], 0]); h[0x40384434] = lambda s, a: recv(s, a, False)
        h[0x403845f4] = lambda s, a: len(b.queues[a[0]]['q']); h[0x40384648] = lambda s, a: b.queues.pop(a[0], None) and 0
        def rtake(s, a):
            Q = b.queues[a[0]]
            if Q['owner'] is not b.cur or not Q['depth']:
                if not recv(s, a, False): return 0
                Q['owner'] = b.cur
            Q['depth'] += 1; return 1
        def rgive(s, a):
            Q = b.queues[a[0]]; Q['depth'] -= 1
            if not Q['depth']: Q['owner'] = None; send(s, [a[0], 0, 0, 0])
            return 1
        h[0x403841bc] = rgive; b.rtake = rtake
        h[0x40383fd8] = lambda s, a: b.queues[a[0]]['owner'].handle if b.queues[a[0]]['owner'] else 0
        for x in (0x4038479c,): h[x] = lambda s, a: 0                                                         # xPortInIsrContext
        # std::mutex on pthread: created on first use
        b.pmutex = {}
        def plock(s, a):
            q = b.pmutex.setdefault(a[0], None) or qnew(1, 0, 1); b.pmutex[a[0]] = q; recv(s, [q, FOREVER], False); return 0
        def punlock(s, a): send(s, [b.pmutex[a[0]], 0, 0, 0]); return 0
        h[0x4200a24c] = plock; h[0x4200a26c] = punlock; h[0x4200a158] = h[0x4200a1dc] = lambda s, a: 0
        # C++ guards of function-local statics
        h[0x4200a488] = lambda s, a: 0 if s.rd(a[0], 1) else 1; h[0x4200a5bc] = lambda s, a: s.wr(a[0], 1, 1)
        h[0x4037722c] = h[0x403772c4] = lambda s, a: 0                                                        # retarget locks of the C library
    # ---- C library parts that live in ROM or are quicker here (names: esp32s3.rom*.ld)
    def _library(b):
        s = b.s; h = s.hooks
        q64 = lambda v: (v & M, v >> 32 & M); U = lambda a, i=0: a[i + 1] << 32 | a[i]; I = lambda a, i=0: sx(U(a, i), 64)
        tdiv = lambda x, y: abs(x) // abs(y) * (1 if (x < 0) == (y < 0) else -1); D = lambda a: p2d(a[0], a[1]); cmp3 = lambda x, y: (x > y) - (x < y)
        find = lambda a, i: a + i if i >= 0 else 0; body = lambda p, n: s.rb(p, n).split(b'\0')[0]; w32 = lambda x: sx(x, 32)
        def mv(s, a): s.wb(a[0], s.rb(a[1], a[2]) if a[2] else b''); return a[0]
        def scpy(s, a): s.wb(a[0], s.cstr(a[1]).encode('latin1') + b'\0'); return a[0]
        h.update({
            0x40001200: mv, 0x4000120c: lambda s, a: cmp3(s.rb(a[0], a[2]), s.rb(a[1], a[2])) if a[2] else 0, 0x40001218: scpy,
            0x4000123c: lambda s, a: cmp3(body(a[0], a[2]), body(a[1], a[2])), 0x40001254: lambda s, a: find(a[0], s.cstr(a[0]).find(s.cstr(a[1]))),
            0x40001344: lambda s, a: find(a[0], s.rb(a[0], a[2]).find(bytes([a[1] & 255]))) if a[2] else 0, 0x400013f8: lambda s, a: len(body(a[0], a[1])),
            0x4000138c: lambda s, a: find(a[0], (s.cstr(a[0]) + '\0').find(chr(a[1] & 255))),
            0x400013bc: lambda s, a: find(a[0], (s.cstr(a[0]) + '\0').rfind(chr(a[1] & 255))),
            0x40001464: lambda s, a: (tdiv(w32(a[0]), w32(a[1])) & M, (w32(a[0]) - w32(a[1]) * tdiv(w32(a[0]), w32(a[1]))) & M),
            0x400021b4: lambda s, a: q64(U(a) << (a[2] & 63)), 0x400023d0: lambda s, a: q64(U(a) >> (a[2] & 63)), 0x400021c0: lambda s, a: q64(I(a) >> (a[2] & 63)),
            0x400021d8: lambda s, a: int.from_bytes((a[0] & M).to_bytes(4, 'little'), 'big'),
            0x4000225c: lambda s, a: q64(tdiv(I(a), I(a, 2))), 0x400023f4: lambda s, a: q64(I(a) - I(a, 2) * tdiv(I(a), I(a, 2))), 0x40002574: lambda s, a: q64(U(a) % U(a, 2)),
            0x40002424: lambda s, a: q64(U(a) * U(a, 2)), 0x40002478: lambda s, a: (a[0], a[1] ^ 1 << 31),
            0x40002328: lambda s, a: f2b(float(I(a))), 0x40002358: lambda s, a: f2b(float(U(a))), 0x4000231c: lambda s, a: d2p(float(I(a))), 0x4000234c: lambda s, a: d2p(float(U(a))),
            0x400022d4: lambda s, a: int(D(a)), 0x400022f8: lambda s, a: int(D(a)), 0x400022c8: lambda s, a: q64(int(D(a))), 0x400022e0: lambda s, a: q64(int(b2f(a[0])))})
        def fetch(n, op):
            def f(s, a): o = s.rd(a[0], n); s.wr(a[0], op(o, a[1]) & (1 << 8 * n) - 1, n); return o
            return f
        h.update({0x4038a890: fetch(1, lambda o, x: o + x), 0x4038a978: fetch(4, lambda o, x: o + x), 0x4038a9c4: fetch(4, lambda o, x: o - x),
            0x4038a930: fetch(4, lambda o, x: x), 0x4038a7d8: fetch(1, lambda o, x: x), 0x4038aaf8: lambda s, a: (s.rd(a[0]), s.rd(a[0] + 4))})
        def inc64(s, a): v = (s.rd(a[0]) | s.rd(a[0] + 4) << 32) + (a[2] | a[3] << 32); s.wr(a[0], v & M); s.wr(a[0] + 4, v >> 32 & M)
        h[0x4038aa10] = inc64
        # memory
        def caps_malloc(s, a):
            p = b.alloc(a[0], a[1])
            if b.app(): b.ev('heap_caps_malloc', size=a[0], caps=caps_text(a[1]))
            if a[0] == PICTURE: b.fb = p
            return p
        def realloc(s, a, caps=0x800):
            p = b.alloc(a[1], caps)
            if a[0]: s.wb(p, s.rb(a[0], min(a[1], b.size[a[0]][0] - 8))); b.release(a[0])
            return p
        h[0x40375f38] = caps_malloc; h[0x403761f8] = h[0x4038a7a0] = h[0x42111c84] = lambda s, a: b.release(a[0])
        h[0x40376108] = lambda s, a: realloc(s, a, a[2]); h[0x4038a78c] = realloc
        def plain(s, a):
            if b.app() and a[0] >= 4096: b.ev('malloc', size=a[0])
            return b.alloc(a[0])
        h[0x4038a780] = plain; h[0x42111cb4] = lambda s, a: b.alloc(a[0])
        def calloc(s, a, caps=0x800): p = b.alloc(a[0] * a[1], caps); s.wb(p, bytes(a[0] * a[1])); return p
        h[0x4038a7ac] = calloc; h[0x40376184] = lambda s, a: calloc(s, a, a[2])
        # text output goes to b.log
        def put(t): b.log.append((b.now(), b.cur.name if b.cur else '-', re.sub('\x1b\\[[0-9;]*[mK]?', '', t).rstrip('\n')))
        def log(first, va):
            def f(s, a): s._va = va; put(s.printf(s.cstr(a[first]), a[first + 1:6], s.cursp)); return 0
            return f
        h[0x42013188] = log(0, 1); h[0x4211c8b0] = log(0, 1); h[0x4038a450] = log(2, 3); h[0x4211c8f4] = lambda s, a: put(s.cstr(a[0])) or 0
        h[0x4211e7a0] = lambda s, a: 0
        def fail(n):
            def f(s, a): raise Exception(f'{n}: ' + ' '.join(hex(x) for x in a) + (' ' + s.cstr(a[4]) if n == 'ESP_ERROR_CHECK' else ''))
            return f
        for x, n in ((0x40383a8c, 'stack check'), (0x403839e4, 'ESP_ERROR_CHECK'), (0x42112074, 'bad_function_call'), (0x42111f8c, 'logic_error'), (0x42111fc4, 'length_error'), (0x4038a67c, 'assert'), (0x4038a5e8, 'abort')): h[x] = fail(n)
        shim = b._ifenv_hooks()
        for x in (0x4211c9a4, 0x4211ca08, 0x4211ca5c, 0x4211caa4, 0x4211bcbc): h[x] = shim[x]                  # snprintf, sprintf, sscanf, strtof, strftime
        h[0x4211a6dc] = lambda s, a: 0                                                                        # __cxa_atexit
        # time
        h[0x40377320] = lambda s, a: (b.us & M, b.us >> 32); h[0x4038a528] = lambda s, a: b.us // 1000 & M
        h[0x4211bcd4] = lambda s, a: ((s.wr(a[0], b.time() & M), s.wr(a[0] + 4, b.time() >> 32)) if a[0] else None, q64(b.time()))[1]
        # console: standard input and output over the USB Serial/JTAG unit
        def getc(s, a):
            if not b.stdin: return M
            c, b.stdin = b.stdin[0], b.stdin[1:]; return c
        h[0x4211c570] = getc; h[0x4211c6e0] = lambda s, a: b.alloc(0xcc); h[0x4211c95c] = h[0x4211c534] = h[0x4211c5a4] = h[0x4200bfa8] = lambda s, a: 0
    def _ifenv_hooks(b):
        """printf and scanf of ifenv.py, bound to this simulator."""
        s = b.s; k = ifenv.If.__new__(ifenv.If); k.s = s; out = {}
        def snp(s, a):
            s._va = 3; t = k.fmt(s.cstr(a[2]), a[3:6]).encode('latin1', 'replace')
            if a[1]: s.wb(a[0], t[:a[1] - 1] + b'\0')
            return len(t)
        def spr(s, a): s._va = 2; t = k.fmt(s.cstr(a[1]), a[2:6]).encode('latin1'); s.wb(a[0], t + b'\0'); return len(t)
        def ssc(s, a):
            t = s.cstr(a[0]); f = s.cstr(a[1]); ptr = lambda i: a[2 + i] if i < 4 else s.rd(s.cursp + 4 * (i - 4)); i = j = n = 0
            for m in re.finditer(r'%(\d*)(hh|h|l)?(\[\^?\]?[^\]]*\]|[duxn])|(.)', f):  # %[..] and %n: the time zone is read with them
                if m[4]:
                    if t[j:j + 1] != m[4]: break
                    j += 1; continue
                size, c, most = {'hh': 1, 'h': 2}.get(m[2], 4), m[3], m[1] or 99
                if c == 'n': s.wr(ptr(i), j, size); i += 1; continue
                x = re.compile('((?:%s){1,%s})' % (c, most) if c[0] == '[' else r'\s*([+-]?%s{1,%s})' % ('[0-9a-fA-F]' if c == 'x' else r'\d', most)).match(t, j)
                if not x: break
                if c[0] == '[': s.wb(ptr(i), x[1].encode() + b'\0')
                else: s.wr(ptr(i), int(x[1], 16 if c == 'x' else 10) & (1 << 8 * size) - 1, size)
                j = x.end(); i += 1; n += 1
            return n if n or t else M
        def stf(s, a):
            t = s.cstr(a[0]); m = re.match(r'\s*[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?', t)
            if a[1]: s.wr(a[1], a[0] + (m.end() if m else 0))
            return f2b(float(m.group())) if m else 0
        out.update({0x4211c9a4: snp, 0x4211ca08: spr, 0x4211ca5c: ssc, 0x4211caa4: stf, 0x4211bcbc: lambda s, a: (s.wb(a[0], b'<time>\0'), 6)[1]}); return out
    def time(b): return b.unix + b.us // 1000000 if b.unix else b.us // 1000000
if __name__ == '__main__':
    import json
    b = Board(wifi='wifi' in sys.argv)
    try: b.run(float(sys.argv[1]) if len(sys.argv) > 1 else 1000)
    finally:
        for x in b.trace: print(json.dumps(x))
    b.close()
