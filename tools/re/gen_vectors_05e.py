#!/usr/bin/env python3
"""Records what the original 3.0.0 asks of the hardware and writes it to specs/vectors/05e-*.json (spec 05e).

    tools/run/heavy.sh python3 -I tools/re/gen_vectors_05e.py [scenario ...]        # all scenarios; at most OT3_JOBS (4) at a time
    python3 -I tools/re/gen_vectors_05e.py --list

Each scenario boots the complete original in hwenv.py with a simulated board and gives it stimuli from outside only: devices, network, stored settings, requests.
The run is deterministic: a second run writes the same files. Read and compare the files with tools/hw/compare_traces.py.
"""
import os, struct, sys
sys.dont_write_bytecode = True
H = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [H, os.path.join(H, '../hw')]
from multiprocessing import Pool
from hwenv import Board
from compare_traces import save, lanes, devices_of
OUT = os.path.join(H, '../../specs/vectors')
PREFS = 'ot-thermostat'
ORDER = {'isr': dict(first=dict(task='gpio-isr-init', call='gpio_install_isr_service'), then=dict(task='main', call='gpio_isr_handler_add'), why='app_main waits for the task, 0x42010fe0'),
         'panel': dict(first=dict(task='Display Setup', call='panel_command', cmd='29'), then=dict(task='main', call='uart_write_bytes'), why='setup() waits for the display task before the main loop starts, 0x42010ad8'),
         'wifi': dict(first=dict(task='main', call='esp_wifi_start'), then=dict(task='sys_evt', call='esp_wifi_connect'), why='the event handler connects when the station has started')}
START = [ORDER['isr'], ORDER['panel'], ORDER['wifi']]
def cut(b, start, end=None, devices=None):
    """Events of a time window; optionally only those of some devices (a delay goes with the device touched before)."""
    if devices:
        named = [{'call': e['call'], 'args': e, 'task': e['task']} for e in b.trace]; keep = set()
        for task in {e['task'] for e in named}: keep |= {id(e['args']) for d, e in devices_of([e for e in named if e['task'] == task]) if d in devices}
    return [e for e in b.trace if e['t'] >= start and (end is None or e['t'] <= end) and (not devices or id(e) in keep)]
def settings(**k): return {PREFS: {'mqttIdTopics': ('u8', 1), **k}}
def boot(ms, **k):
    b = Board(**{'wifi': True, 'nvs': settings(), **k}); b.run(ms); return b
def cold_start(b=None):
    b = boot(12000, nvs={}); return 'First start with empty settings, Wi-Fi known: 0 to 12 s', cut(b, 0), START
def setup_mode():
    b = boot(3000, wifi=False); return 'Start without a stored network: set-up mode, 0 to 3 s', cut(b, 0), START[:2]
def restart():
    b = boot(11000); b.request('/restart', 'POST', b'{}'); b.run(5000); assert b.ended == 'restart'
    return 'Restart from the web page: from the request at 11 s to esp_restart()', cut(b, 11000), []
def start_after_restart():
    b = boot(11000); b.request('/restart', 'POST', b'{}'); b.run(5000); assert b.ended == 'restart'
    c = Board(wifi=True, nvs=b.nvs, rtc=bytes(b.s.slow), before=b, reset_reason='restart'); c.run(12000); b.close()
    return 'Start after esp_restart(), settings, RTC memory, GPIO and pin routing kept: 0 to 12 s', cut(c, 0), START
def normal_minute():
    b = boot(75000, nvs=settings(DispOffTout=('u8', 10))); return 'One minute of normal operation, 15 to 75 s after the start. Screen off (after 10 s, shortened setting), built-in sensor, boiler answers after 100 ms', cut(b, 15000), []
def sensor_missing():
    b = boot(17000, aht20=False); return 'AHT20 does not answer: 0.4 to 17 s, only I2C and AHT20', cut(b, 400, devices=('aht20', 'i2c')), []
def stm32_silent():
    b = boot(15000, stm32=False); return 'STM32 never answers: 0.4 to 15 s, only the STM32 link', cut(b, 400, devices=('stm32',)), []
def screen_off_on():
    b = boot(14000, nvs=settings(DispDimTout=('u8', 5), DispOffTout=('u8', 8))); b.touch_at(240, 400); b.run(600); b.touch_up(); b.run(2400)
    return 'Screen: dims at 5 s and goes off at 8 s (shortened settings), touch from 14.0 to 14.6 s wakes it: 4 to 17 s', cut(b, 4000), []
def light_sleep():
    b = boot(30000, nvs=settings(DispOffTout=('u8', 10))); held = {}; since = None; windows = []
    for e in b.trace:                                                                                          # times at which no lock of the application forbids light sleep
        if e['call'] == 'esp_pm_lock_acquire': held[e['name']] = held.get(e['name'], 0) + 1
        elif e['call'] == 'esp_pm_lock_release' and 'result' not in e: held[e['name']] -= 1
        else: continue
        free = not any(held.values())
        if free and since is None: since = e['t']
        if not free and since is not None: windows.append([since, e['t']]); since = None
    w = [x for x in windows if x[0] >= 20000]; share = round(100 * sum(y - x for x, y in w) / 10000, 1)
    text = f'Light sleep: set-up at the start, then the locks from 20 to 30 s with the screen off (after 10 s, shortened setting). No lock of the application is held during {share} % of these 10 s; Wi-Fi and Bluetooth hold locks of their own that are not visible here'
    return text, cut(b, 0, 1000, ('power',)) + [e for e in cut(b, 20000) if e['call'].startswith('esp_pm')], []
def update(result=0):
    b = boot(11000); b.ota_result = result; b.request('/do-fwupdate', 'POST', b'{"version":"3.0.1"}'); b.run(25000); return b
def ota_start():
    b = update(); assert b.ended == 'restart'; return 'Update by download: from the request at 11 s to the restart. Download simulated: 20 blocks of 500 ms', cut(b, 11000), []
def ota_failed():
    b = update(0x1503); return 'Update by download whose image is refused (ESP_ERR_OTA_VALIDATE_FAILED): from the request at 11 s to 36 s, only update, storage and tasks', cut(b, 11000, devices=('update', 'storage', 'tasks')), []
def first_start_after_update():
    b = boot(62000, state='pending verify', reset_reason='restart'); return 'First start of a new image: confirmed after 60 s. Only update and storage', cut(b, 0, devices=('update', 'storage')), []
def stm32_update():
    b = boot(11000); b.request('/fw-upload-stm', 'POST', bytes((i * 7 + 3) & 255 for i in range(1000))); b.run(9000)
    return 'Update of the STM32 with 1000 bytes: from the request at 11 s to 20 s, only the STM32 link. Boot loader simulated', cut(b, 11000, devices=('stm32',)), []
def touch(kind, ms, devices=('touch', 'i2c')):
    def f():
        b = boot(ms, touch=kind); b.touch_at(240, 240); b.run(200); b.touch_up(); b.run(200)
        return f'Touch controller {kind or "missing"}: start, then a finger for 200 ms. Only touch and I2C', cut(b, 0, devices=devices), []
    return f
def bluetooth():
    b = boot(13000, nvs=settings(tempSource=('i32', 2), bleSensorAddr=('str', 'a4:c1:38:01:02:03'))); return 'Bluetooth thermometer as room source: 0 to 13 s, only Bluetooth', cut(b, 0, devices=('bluetooth',)), []
def heating(ms, mode, touches=()):
    """Room 19.0, target 21.0, PID with its defaults, a boiler that burns when asked. touches: (time in ms, x, y), 200 ms each. Returns the calls, the inputs and the OpenTherm words."""
    f = lambda x: ('blob', struct.pack('<f', x).hex())
    b = Board(wifi=True, nvs=settings(chMode=('str', mode), HeatingAlgo=('u8', 0), roomSp=f(21.0), pidKp=f(30.0), pidKi=f(0.01), tempSource=('i32', 0)))
    b.temperature = 19.0; b.stm['burner'] = True; values = {i: f'{v:04x}' for i, v in sorted(b.BOILER.items())}; stored = dict(b.nvs[PREFS])
    for t, x, y in touches: b.run(t - b.now()); b.touch_at(x, y); b.run(200); b.touch_up()
    b.run(ms - b.now()); words = []
    for e in b.trace:                                                                                          # frames 4 (request) and 5 (answer) of spec 02: one half byte per byte, lowest byte of the word first
        d = bytes.fromhex(e['data']) if e['call'] in ('uart_write_bytes', 'uart_read_bytes') and isinstance(e.get('data'), str) else b''
        while len(d) > 11 and d[0] == 0xa0:
            if d[2] in (4, 5): words.append([e['t'], 'request' if d[2] == 4 else 'answer', bytes(d[i] << 4 | d[i + 1] for i in range(3, 11, 2))[::-1].hex()])
            d = d[d.index(0x60) + 1:]
    return cut(b, 0), {'inputs': {'stored_settings': stored, 'room_temperature': 19.0, 'humidity': 45.0, 'network': 'known, connected at 2000 ms', 'touches': [[t, t + 200, x, y] for t, x, y in touches],
        'boiler': {'answers_after_ms': 100, 'values': values, 'unknown_ids': 'all others: answer type 7', 'while_heating_on_is_asked': {'0': '000a', '17': '2800'}}},
        'opentherm': words}
def heat_cold_room():
    events, inputs = heating(60000, 'heat'); return 'Start in mode heat, PID, target 21.0, room 19.0 (built-in sensor); the boiler burns as soon as it is asked: 0 to 60 s', events, START, inputs
def heat_target_by_touch():
    events, inputs = heating(45000, 'off', ((20000, 172, 386), (30000, 278, 440), (30600, 278, 440)))
    return 'Mode off, target 21.0, room 19.0; "heat" touched at 20.0 s, "+" at 30.0 and 30.6 s, 200 ms each; the boiler burns as soon as it is asked: 0 to 45 s', events, START, inputs
SCENARIOS = {'heat-cold-room': heat_cold_room, 'heat-target-by-touch': heat_target_by_touch, 'cold-start': cold_start, 'setup-mode': setup_mode, 'restart': restart, 'start-after-restart': start_after_restart, 'normal-minute': normal_minute, 'sensor-missing': sensor_missing,
             'stm32-silent': stm32_silent, 'screen-off-on': screen_off_on, 'light-sleep': light_sleep, 'ota-start': ota_start, 'ota-failed': ota_failed, 'first-start-after-update': first_start_after_update,
             'stm32-update': stm32_update, 'touch-ft6xxx': touch('FT6xxx', 1500), 'touch-missing': touch(None, 1500), 'bluetooth': bluetooth}
def one(name):
    text, events, order, *more = SCENARIOS[name]()
    if not events: raise Exception(f'{name}: empty trace')
    save(os.path.join(OUT, f'05e-{name}.json'), {'scenario': name, 'what': text, 'firmware': '3.0.0', 'evidence': 'E', 'made_by': 'tools/re/gen_vectors_05e.py',
         'limits': 'Code takes no time; delays, time-outs and simulated devices do. The order between tasks is one possible order. Answers of devices and network are simulated.', **(more[0] if more else {})}, events, order)
    return name, len(events)
if __name__ == '__main__':
    names = sys.argv[1:]
    if names == ['--list']: print(*SCENARIOS, sep='\n'); sys.exit()
    bad = [n for n in names if n not in SCENARIOS]
    if bad: sys.exit(f'unknown scenario: {", ".join(bad)}')
    with Pool(min(4, int(os.environ.get('OT3_JOBS', 4))), maxtasksperchild=1) as p:
        for n, k in p.imap_unordered(one, names or list(SCENARIOS)): print(f'{n}: {k} calls', flush=True)
        p.close(); p.join()
