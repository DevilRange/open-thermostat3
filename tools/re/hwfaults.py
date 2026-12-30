#!/usr/bin/env python3
"""Reproduces suspected hardware faults of the original 3.0.0 in the emulator.

    tools/run/heavy.sh python3 -I tools/re/hwfaults.py start-race [delay in ms ...]     H1 a: UART set up while the panel commands run
    tools/run/heavy.sh python3 -I tools/re/hwfaults.py start-race-warm [delay ...]      the same after esp_restart(), which keeps the pin routing
    tools/run/heavy.sh python3 -I tools/re/hwfaults.py screen-wake [offset in ms ...]   H1 b: screen wakes while the STM32 link works
    nice python3 -I tools/re/hwfaults.py flash-wake [ms]                                H3: screen touched this long after the STM32 update began (0 = not at all)
    nice python3 -I tools/re/hwfaults.py aht20 [seconds]                                H2: I2C device entries while the sensor is missing
    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/re/hwfaults.py failed-start WHAT [MS] a part cannot be started; WHAT = none, nvs-init, nvs-open, bus, frame-buffer, draw-buffer, touch

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/re/hwfaults.py screen-request DIM OFF [off]   Home Assistant asks for "dim" (or "off"); DIM, OFF = the two time-outs in s
    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/re/hwfaults.py console LINE ...               lines typed at the USB console

Code takes no time in this emulator. Only delays, time-outs and simulated devices do, so times are lower limits of the real ones.
"""
import os, sys
sys.dont_write_bytecode = True
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H)
from multiprocessing import Pool
from hwenv import Board
JOBS = min(4, int(os.environ.get('OT3_JOBS', 4)))
def start_race_warm(ms):
    b = Board(wifi=True); b.run(1000); return start_race(ms, b)
def start_race(ms, before=None):
    """setup() reaches the UART ms later than in the undisturbed run: the extra time is spent in esp_wifi_init()."""
    b = Board(wifi=True, before=before, reset_reason='restart' if before else 'power on'); b.wifi_init_ms = ms; b.run(1500); T = b.trace
    at = lambda call, **k: [e['t'] for e in T if e['call'] == call and all(e.get(x) == y for x, y in k.items())]
    cs = at('gpio_set_level', gpio=1, level=1)[0]; uart = at('uart_set_pin')[0]; first = at('panel_command')[0]; on = at('panel_command', cmd='29')
    ok = on and at('uart_read_bytes') and not b.lost
    text = f'delay {ms:3d}: panel commands from {first:g}, chip select high at {cs:g}, UART pins at {uart:g} ms; display on: {"at %g ms" % on[0] if on else "never sent"}; frames from the STM32: {len(at("uart_read_bytes"))}, lost: {len(b.lost)} -> {"good" if ok else "BAD"}'
    b.close()
    if before: before.close()
    return text
def screen_wake(offset):
    b = Board(wifi=True, nvs={'ot-thermostat': {'DispDimTout': ('u8', 2), 'DispOffTout': ('u8', 4), 'mqttIdTopics': ('u8', 1)}}); b.run(10000 + offset)
    n = len(b.trace); b.touch_at(240, 400); b.run(600); b.touch_up(); b.run(5000)
    wake = [e['t'] for e in b.trace[n:] if e['call'] == 'panel_command']; rx = [e['t'] for e in b.trace if e['call'] == 'uart_read_bytes' and e['t'] > 9000]
    text = f'offset {offset:3d}: ' + (f'panel commands {wake[0]:g} to {wake[-1]:g} ms' if wake else 'not woken') + f'; longest time without a frame {max(y - x for x, y in zip(rx, rx[1:])):.0f} ms; lost: ' + (', '.join(f'{x[1]} at {x[0]:g}' for x in b.lost) or 'nothing')
    b.close(); return text
def flash_wake(ms):
    b = Board(wifi=True, nvs={'ot-thermostat': {'DispDimTout': ('u8', 2), 'DispOffTout': ('u8', 4), 'mqttIdTopics': ('u8', 1)}}); b.run(8000)
    image = bytes((i * 7 + 3) & 255 for i in range(12000)); b.request('/fw-upload-stm', 'POST', image)
    if ms: b.run(ms); b.touch_at(240, 400); b.run(600); b.touch_up(); b.run(14000 - ms - 600)
    else: b.run(14000)
    got = b''.join(v for k, v in sorted(b.stm['flash'].items()))[:len(image)]; wake = [e['t'] - 8000 for e in b.trace if e['call'] == 'panel_command' and e['t'] > 8000]
    print('panel commands ' + (f'{wake[0]:g} to {wake[-1]:g} ms after the request' if wake else 'none'), f'; lost on the line: {len(b.lost)}; written to the STM32: {len(got)} of {len(image)} bytes, {"identical" if got == image else "INCOMPLETE"}')
    print('answer of the web page:', b.answers if hasattr(b, 'answers') else '-'); print(*[l[2] for l in b.log if 'STMF' in l[2]][-4:], sep='\n'); print('messages from the STM32 in the last 2 s:', sum(e['call'] == 'uart_read_bytes' and e['task'] == 'main' and e['t'] > b.now() - 2000 for e in b.trace))
    b.close()
def screen_request(dim, off, which):
    """"dim" (0x42015d04) or "off" (0x42015d58), as Home Assistant and MQTT ask for it, while the screen is on, dimmed and off."""
    b = Board(wifi=True, nvs={'ot-thermostat': {'DispDimTout': ('u8', dim), 'DispOffTout': ('u8', off), 'mqttIdTopics': ('u8', 1)}}); s = b.s; old = s.hooks[0x4209df64]; D = 0x3fca51dc; ask = []
    def feed(s, a):                                                                                            # from another task than the main loop, as in the original
        if b.cur.name == 'ha-mqtt' and ask: ask.pop(); s.call(0x42015d58 if which == 'off' else 0x42015d04, D, sp=s.cursp - 256)
        return old(s, a)
    s.hooks[0x4209df64] = feed; print(f'dim after {dim} s, off after {off} s, request: {which}')
    for at in (1500, 1000 * (dim + 1) if dim else 3000, 1000 * (max(off, dim) + 2)):
        b.run(max(0, at - b.now())); n = len(b.trace); at = b.now(); print(f'  {at:g} ms: screen {"off" if s.rd(D + 0x1c, 1) else "on"}, light {s.rd(0x3fca7270 + 0xfc, 1)}', end=''); ask.append(1); b.run(3000)
        light = [e for e in b.trace[:n] if e['call'] == 'ledc_set_duty'][-1:] + [e for e in b.trace[n:] if e['call'] == 'ledc_set_duty']
        print('; then', ', '.join(f'duty {y["duty"]} at +{y["t"] - at:g} ({y["task"]})' for x, y in zip(light, light[1:]) if x['duty'] != y['duty']) or 'no change of the light', f'; panel commands: {sum(e["call"] == "panel_command" for e in b.trace[n:])}; after 3 s: {"off" if s.rd(D + 0x1c, 1) else "on"}, light {s.rd(0x3fca7270 + 0xfc, 1)}')
        b.touch_at(240, 400); b.run(100); b.touch_up(); b.run(200)
    b.close()
def console(lines):
    """Lines typed at the USB console, one after the other, 100 ms apart; then 7 s. Prints what comes back and what is stored."""
    b = Board(wifi=True); b.run(12000); n = len(b.trace); m = len(b.log); t0 = b.now()
    for l in lines:
        if b.ended: break
        b.stdin += l.encode() + b'\r'; b.run(100)
    if not b.ended: b.run(7000)
    if not b.ended: b.run(60000 - (b.now() - t0) + 500 + 100 * len(lines))
    for l in b.log[m:]: print(f'  +{l[0] - t0:g}', l[1], repr(l[2])[:200])
    for e in b.trace[n:]:
        if e['call'].startswith('nvs_') or e['call'] in ('esp_restart', 'esp_pm_configure', 'esp_wifi_set_config') or e.get('name') == 'console-rx': print(f'  +{e["t"] - t0:g}', str({k: v for k, v in e.items() if k not in ('t', 'seq')})[:300])
    print('  ended:', b.ended or f'no, at +{b.now() - t0:g} ms'); b.close()
def failed_start(what, ms):
    """One part cannot be started. Prints what the original does then, and whether the main loop and OpenTherm run."""
    b = Board(wifi=True); h = b.s.hooks; hit = []
    def fail(a, code, when=lambda s, x: True):
        old = h[a]
        def f(s, x):
            if not when(s, x): return old(s, x)
            hit.append(b.now()); return code
        h[a] = f
    if what in ('nvs-init', 'nvs-open'):
        fail(0x420a2a6c, 0x1101 if what == 'nvs-init' else 0x1105); fail(0x420a29ec, 0x1101 if what == 'nvs-init' else 0x1105)       # not initialised; no space for a new namespace
        for a in [a for a in h if 0x420a2a80 <= a <= 0x420a3400]: fail(a, 0x1107, lambda s, x: not 0 < x[0] <= len(b.handles))   # wrong handle
        if what == 'nvs-init': fail(0x420a29dc, 0x110d); fail(0x420b786c, 0x1101)                                                # no free pages; esp_wifi_init needs NVS [public knowledge]
    elif what == 'bus': fail(0x420989a0, 0x101)
    elif what == 'frame-buffer': fail(0x40375f38, 0, lambda s, x: x[0] == 460800)
    elif what == 'draw-buffer': fail(0x4038a780, 0, lambda s, x: x[0] == 28800)
    elif what == 'touch': fail(0x42131880, 0x103, lambda s, x: s.rb(x[1], 2) == b'\x80\x47')
    elif what != 'none': sys.exit(__doc__)
    try: b.run(ms); end = b.ended or 'still running'
    except BaseException as e: end = f'stopped: {e!r}'[:300]
    T = b.trace; first = lambda ok: next((e['t'] for e in T if ok(e)), None)
    fed = [e['t'] for e in T if e['call'] == 'esp_task_wdt_reset' and e.get('watched') == 'main']; tx = [e for e in T if e['call'] == 'uart_write_bytes']; ot = [e for e in tx if e['data'].startswith('a00004')]; rx = [e['t'] for e in T if e['call'] == 'uart_read_bytes']
    print(f'{what}: failed {len(hit)}x, first at {hit[0] if hit else None} ms; run ended at {b.now():g} ms: {end}')
    print(f'  main loop from {first(lambda e: e["call"] == "i2c_master_probe" and e["address"] == 0x38)} ms; main feeds its watchdog {len(fed)}x, last at {fed[-1] if fed else None} ms (limit 30000 ms)')
    print(f'  OpenTherm requests {len(ot)}, first at {ot[0]["t"] if ot else None}, distances {sorted({round(y["t"] - x["t"]) for x, y in zip(ot, ot[1:])})[:8]}; answers read {len(rx)}, first at {rx[0] if rx else None}')
    print('  requests:', ' '.join(f'{e["t"] / 1000:.1f}s:' + bytes.fromhex(e['data'][7:22:2])[::-1].hex() for e in ot[:14]))                                                  # nibble frames, spec 02
    print(f'  display on: {first(lambda e: e["call"] == "panel_command" and e["cmd"] == "29")}, light last {[e["duty"] for e in T if e["call"] == "ledc_set_duty"][-1:]}; written to the flash: {sorted({e["key"] for e in T if e["call"].startswith("nvs_set")})}')
    seen = []
    for l in b.log:
        if ('E (' in l[2] or 'W (' in l[2] or 'aiting' in l[2] or 'complete' in l[2] or 'CFG' in l[2]) and l[2] not in seen: seen.append(l[2]); print('  log:', f'{l[0]:g}', l[1], l[2][:150])
        if len(seen) > 25: break
    b.close()
def aht20(seconds):
    b = Board(aht20=False)
    for t in range(10, seconds + 1, 10): b.run(10000); print(f'{t} s: {b.i2c_devices().count(0x38)} device entries for the AHT20 on the I2C bus', flush=True)
    b.close()
if __name__ == '__main__':
    what = sys.argv[1] if len(sys.argv) > 1 else ''; n = [int(x) for x in sys.argv[2:] if what not in ('failed-start', 'console') and x.isdigit()]
    if what == 'aht20': aht20(n[0] if n else 60)
    elif what == 'screen-request': screen_request(n[0], n[1], 'off' if sys.argv[-1] == 'off' else 'dim')
    elif what == 'console': console(sys.argv[2:])
    elif what == 'failed-start': failed_start(sys.argv[2] if len(sys.argv) > 2 else 'none', int(sys.argv[3]) if len(sys.argv) > 3 else 12000)
    elif what == 'flash-wake': flash_wake(n[0] if n else 2500)
    elif what in ('start-race', 'start-race-warm', 'screen-wake'):
        f, d = (start_race if what == 'start-race' else start_race_warm, [0, 190, 191, 192, 193, 250, 309, 310, 311, 312]) if what != 'screen-wake' else (screen_wake, range(0, 5000, 500))
        with Pool(JOBS) as p:
            for x in p.imap(f, n or d): print(x, flush=True)
    else: sys.exit(__doc__)
