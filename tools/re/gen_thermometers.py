#!/usr/bin/env python3
"""Writes tests/data/ble/thermometers.json. The expected states come from the machine code of 3.0.0 (the class Ble of tools/re/gen_vectors_05_ble.py)."""
import json, os, struct, sys
from pathlib import Path

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
src = open(f'{ROOT}/tools/re/gen_vectors_05_ble.py').read()
top, conn_part = src.split("out={'source'")[0], src[src.index('class Done('):src.index('c=[]\n')]
env = {'__file__': f'{ROOT}/tools/re/gen_vectors_05_ble.py', '__name__': 'gen'}
exec(top + conn_part, env)          # only the class and the functions, nothing is written
Ble, conn = env['Ble'], env['conn']

A = lambda n: f'a4:c1:38:0a:0b:{n:02x}'
rev = lambda m: bytes.fromhex(m.replace(':', ''))[::-1]
fwd = lambda m: bytes.fromhex(m.replace(':', ''))
FLAGS = bytes([2, 1, 6])
def custom(mac, t, h, mv, cnt, flags=True, sw=0x0F, level=None, div=7):
    level = max(0, min(100, (mv - 2200) // div)) if level is None else level   # 7: versions 4.1 to 4.6, 8: newer, 9: older
    return (FLAGS if flags else b'') + bytes([18, 0x16, 0x1A, 0x18]) + rev(mac) + struct.pack('<hHHBBB', t, h, mv, level, cnt & 255, sw)
def atc(mac, t10, h, lv, mv, cnt, flags=False):
    return (FLAGS if flags else b'') + bytes([16, 0x16, 0x1A, 0x18]) + fwd(mac) + struct.pack('>hBBHB', t10, h, lv, mv, cnt & 255)
def bt_temp(t, h, lv, cnt): return FLAGS + bytes([14, 0x16, 0xD2, 0xFC, 0x40, 0, cnt & 255, 1, lv, 2]) + struct.pack('<h', t) + b'\3' + struct.pack('<H', h)
def bt_volt(mv, cnt, sw=0): return FLAGS + bytes([11, 0x16, 0xD2, 0xFC, 0x40, 0, cnt & 255, 0x0C]) + struct.pack('<H', mv) + bytes([0x10, sw])
def mi_plain(mac, t10, h10, cnt): return bytes([21, 0x16, 0x95, 0xFE, 0x50, 0x30, 0x5B, 0x05, cnt & 255]) + rev(mac) + b'\x0d\x10\x04' + struct.pack('<hH', t10, h10)
name = lambda text: bytes([len(text) + 1, 9]) + text.encode()
atc_name = lambda mac: name('ATC_' + mac.replace(':', '')[6:].upper())
new_stock = lambda mac: FLAGS + bytes.fromhex('111695fe30585b0501') + rev(mac) + bytes.fromhex('280100')
idle = lambda mac, cnt: FLAGS + bytes.fromhex('0f1695fe30585b05') + bytes([cnt]) + rev(mac) + b'\x08'
cipher = lambda mac, cnt, tail: FLAGS + bytes.fromhex('1a1695fe58585b05') + bytes([cnt]) + rev(mac) + bytes.fromhex(tail)

SRC, AIR, DER = "from the firmware's source", 'seen on the air', 'derived'
def adv(at, data, every=2500, count=1, origin=SRC, what=None):
    e = dict(from_ms=at)
    if count > 1: e.update(every_ms=every, count=count)
    e.update(data=data.hex(), origin=origin)
    if what: e['what'] = what
    return e
def thermometer(n, advertising, rssi=-62, scan_response=None, mac=None, **more):
    d = dict(address=mac or A(n), rssi=rssi, pdu='ADV_IND', phy='1M'); d.update(more); d['advertising'] = advertising
    if scan_response: d['scan_response'] = scan_response.hex()
    return d
cases = []
def case(id, what, source, devices, checks, configured=None, note=None):
    c = dict(id=id, what=what, source=source, configured_address=configured or devices[0]['address'], thermometers=devices)
    events = []
    for d in devices:
        for e in d['advertising']:
            for i in range(e.get('count', 1)):
                events.append((e['from_ms'] + i * e.get('every_ms', 0), d['address'], d['rssi'], bytes.fromhex(e['data']), d['phy'], d['pdu']))
    events.sort(key=lambda x: x[0])
    k = Ble(c['configured_address']); r = []; todo = list(events)
    for t in sorted(checks):
        while todo and todo[0][0] <= t:
            at, mac, rssi, data, phy, pdu = todo.pop(0); k.s.now = 1000 + at
            if phy == '1M' and pdu != 'ADV_EXT_IND': k.adv(mac, rssi, data)
        k.s.now = 1000 + t; s = k.state(); fresh = k.fresh()
        x = dict(at_ms=t, state='not ready' if not s['ready'] else 'good' if fresh else 'failed')
        if s['ready']: x.update(temperature=round(s['temperature'], 2), humidity=s['humidity'], battery_mv=s['battery_mv'], battery_level=s['battery_level'], received=s['received'], lost=s['lost'])
        if s['connect_wanted']: x['connected_mode'] = True
        r.append(x)
    c['expected_original'] = r
    if note: c['note'] = note
    cases.append(c); return c
def series(mac, start, first_cnt, values, period=10000, per=4, every=2500, origin=DER, make=custom, **kw):
    return [adv(start + i * period, make(mac, t, h, mv, first_cnt + i, **kw), every, per, origin) for i, (t, h, mv) in enumerate(values)]

P46 = '[P12] tag v4.6: src/app.c, src/ble.c, src/custom_beacon.c'
m = A(1)
room = [(2091, 4496, 2807), (2093, 4490, 2807), (2096, 4481, 2806), (2095, 4483, 2806), (2098, 4470, 2806), (2101, 4466, 2805), (2104, 4460, 2805), (2108, 4452, 2805), (2107, 4455, 2805), (2111, 4441, 2805), (2113, 4437, 2804), (2116, 4430, 2804)]
a = series(m, 0, 0x20, room, div=9); a[0].update(origin=AIR, what='packet of the ble_monitor tests, other address')
case('custom-normal', 'pvvx custom format with flags element, 2.5 s between packets, a new value every 10 s: what the vendor recommends', P46 + '; ble_monitor test_custom.py', [thermometer(1, a, scan_response=atc_name(m))], [0, 9000, 10000, 60000, 119000])

m = A(2); v = [(1705, 4457, 2998), (1704, 4460, 2998), (1702, 4461, 2998), (1701, 4463, 2997), (1700, 4466, 2997), (1698, 4470, 2997), (1697, 4471, 2997), (1695, 4473, 2997), (1694, 4475, 2996), (1692, 4478, 2996), (1690, 4480, 2996), (1689, 4483, 2996)]
a = series(m, 0, 0xF7, v, flags=False, sw=0x0D, div=9); a[0].update(origin=AIR, what='other address')
case('custom-no-flags-element-counter-wraps', 'pvvx custom format of versions up to 4.1, or with AdFlags off: 19 bytes. The counter goes from 255 to 0 at 90 s', '[P12] tag v4.1; Theengs decoder tests', [thermometer(2, a, scan_response=atc_name(m))], [0, 80000, 90000, 100000, 119000])

m = A(3); a = series(m, 0, 0xCC, [(-670, 5053, 3143), (-681, 5060, 3143), (-1012, 5102, 2890), (-2003, 5310, 2461)], flags=False); a[0].update(origin=AIR, what='packet of the Theengs tests, other address')
case('custom-below-zero', 'below 0 °C; the display shows L below -9.9 °C, the packets go on', '[P12] src/app.c; Theengs decoder tests', [thermometer(3, a, scan_response=atc_name(m))], [0, 20000, 30000])

m = A(4); a = []
for i, got in enumerate(['1111', '0100', '0010', '1001', '0000', '0000', '1000', '0001', '1100', '0110']):
    for j, x in enumerate(got):
        if x == '1': a.append(adv(i * 10000 + j * 2500, custom(m, 2140 + i, 4700, 2950, 100 + i), origin=DER))
a += series(m, 205000, 120, [(2163, 4690, 2949), (2164, 4690, 2949)])
case('custom-lost-packets', 'bad reception: only what arrives is listed. Between 95 s and 205 s nothing arrives', 'reports V01#2, pvvx #328', [thermometer(4, a, rssi=-93, scan_response=atc_name(m))], [30000, 60000, 97500, 185000, 200000, 205000, 215000])

m = A(5); a = series(m, 0, 50, [(2010, 5000, x) for x in (2224, 2216, 2205, 2150, 2090, 2030)])
a += series(m, 180000, 1, [(2002, 5010, x) for x in (2210, 2120, 2040)]) + series(m, 330000, 1, [(1996, 5010, x) for x in (2204, 2100)])
case('custom-battery-nearly-empty', 'below 2.0 V the thermometer sleeps for 2 minutes (3 minutes in newer versions), starts again if the battery has recovered to 2.2 V, counter from 1', P46 + ' (check_battery, low_vbat)', [thermometer(5, a, scan_response=atc_name(m))], [0, 59000, 147000, 148000, 180000, 209000, 297000, 298000, 330000])

m = A(6); a = series(m, 0, 200, [(2050, 4800, 2870), (2052, 4800, 2870), (2053, 4800, 2870)]) + series(m, 45000, 1, [(2049, 4820, 3010), (2050, 4815, 3008), (2051, 4810, 3008)])
case('custom-restart-settings-kept', 'battery taken out and put back: 15 s of silence, counter from 1', P46, [thermometer(6, a, scan_response=atc_name(m))], [29000, 45000, 55000, 74000])

def bthome(start, cnt, vals):
    r = []
    for i, (t, h, mv) in enumerate(vals):
        lv = max(0, min(100, (mv - 2200) // 8)); at = start + i * 10000
        r += [adv(at, bt_temp(t, h, lv, cnt + i), 5000, 2, SRC, 'temperature, humidity, battery %'), adv(at + 2500, bt_volt(mv, cnt + i), 5000, 2, SRC, 'voltage and switch, no temperature')]
    return r
m = A(7); a = series(m, 0, 77, [(2011, 5000, 2105), (2010, 5000, 2080), (2010, 5000, 2061)]) + bthome(100000, 1, [(2006, 5030, 3012), (2007, 5028, 3010), (2009, 5021, 3010)])
case('settings-lost-with-the-battery', 'the battery ran empty and was replaced: all settings are gone, the format is BTHome from now on', '[P12] src/app.c (def_cfg), reports pvvx #585, V01#8', [thermometer(7, a, scan_response=atc_name(m))], [29000, 100000, 117000, 129000, 179000])

m = A(8); a = bthome(0, 1, [(2079, 7188, 3010), (2081, 7180, 3010), (2084, 7172, 3009), (2085, 7170, 3009)])
case('bthome-new', 'freshly flashed pvvx 4.7 or newer (default BTHome v2): temperature and voltage packets in turn, both with the same counter', '[P12] src/bthome_beacon.c, commit 1ba0980; first temperature and humidity from the Theengs tests', [thermometer(8, a, scan_response=atc_name(m))], [0, 39000])

m = A(9); a = [adv(i * 60000, atc(m, t, h, lv, mv, c), 1875, 32, o) for i, (t, h, lv, mv, c, o) in enumerate([(162, 47, 95, 3064, 0x19, AIR), (163, 47, 95, 3064, 0x1A, DER)])]
case('atc1441', 'the older firmware by atc1441, or pvvx set to that format: 17 bytes, 0.1 °C, new data every 60 s', '[P13] ble.c, app.c, app_config.h; ble_monitor tests', [thermometer(9, a, scan_response=atc_name(m))], [0, 119000])

m = 'a4:c1:38:aa:bb:cc'
case('encrypted', 'encryption switched on: custom format, atc1441 format, BTHome (address, key and packets of the pvvx test code)', '[P12] tests, see ble-thermometers.md 5 and 6.2',
    [thermometer(0, [adv(0, FLAGS + bytes.fromhex('0e161a18bd86c53ffab900c1515859'), 2500, 4), adv(10000, FLAGS + bytes.fromhex('0b161a18bde9b75db856f303'), 2500, 4), adv(20000, FLAGS + bytes.fromhex('1416d2fc4195b0efda789dd953b02600009341626f'), 2500, 4)], mac=m)], [0, 29000])

m = A(11); a = []
for i, (t, h, mv) in enumerate([(2130, 4500, 2960), (2131, 4498, 2960), (2133, 4490, 2959)]):
    a += [adv(i * 10000, atc(m, t // 10, h // 100, (mv - 2200) // 8, mv, 5 + i)), adv(i * 10000 + 2500, custom(m, t, h, mv, 5 + i, False)), adv(i * 10000 + 5000, mi_plain(m, t // 10, h // 10, 5 + i), 2500, 2)]
case('all-formats-in-turn', 'pvvx up to 3.1 with its default "all": each packet in the next format (atc1441, custom, Xiaomi, Xiaomi)', '[P12] tag v3.1: src/ble.c set_adv_data', [thermometer(11, a, scan_response=atc_name(m))], [0, 2500, 29000])

m = A(12); case('long-range', 'custom format with LongRange on: extended advertising on the coded PHY, invisible to an ordinary scan', '[P12] src/ble.c (BLE_EXT_ADV)', [thermometer(12, series(m, 0, 9, room[:3], origin=SRC), pdu='ADV_EXT_IND', phy='coded')], [0, 29000],
    note='An ordinary radio does not report these packets. If the test radio cannot act so, leave the case out.')

m = A(13); a = series(m, 0, 30, [(1880, 5200, 2900), (1878, 5200, 2900)]) + [adv(20000, custom(m, 1877, 5200, 2900, 32), 2500, 232, SRC, 'the sensor chip no longer answers: the last value and counter for ever')]
case('frozen-value', 'pvvx up to 4.7 (4.6 is recommended by the vendor) with a dead sensor chip: the last packet is repeated for ever', P46 + ' (app_advertise_prepare_handler, WakeupLowPowerCb)', [thermometer(13, a, scan_response=atc_name(m))], [20000, 200000, 597500],
    note='The original goes on using the old value for heating. This is the case for a counter that stands still.')

m = A(14); a = [adv(0, custom(m, 0, 0, 2987, 1), 2500, 40, DER)]
case('zero-from-the-start', 'the same versions if the chip has not answered since the start: 0.00 °C, 0 %, the counter stays 1', P46, [thermometer(14, a, scan_response=atc_name(m))], [0, 97500], note='The original takes it for 0 °C.')

m = A(15); a = series(m, 0, 30, [(1880, 5200, 2900), (1878, 5200, 2900), (1877, 5200, 2900)]) + [adv(30000, FLAGS + atc_name(m), 2500, 60, SRC, 'the sensor chip no longer answers: only the name')]
case('sensor-dead-name-only', 'pvvx 4.8 or newer with a dead sensor chip: packets without a value', '[P12] tag v4.8: src/ble.c', [thermometer(15, a, scan_response=atc_name(m))], [29000, 117000, 118000, 177500])

m = A(16); g = custom(m, 2150, 4800, 2900, 61, False)
a = [adv(0, custom(m, 2150, 4800, 2900, 60, False), origin=DER), adv(2500, g[:12], origin=DER, what='cut off'), adv(5000, bytes([19]) + g[1:], origin=DER, what='length too large'), adv(7500, bytes([17]) + g[1:], origin=DER, what='length too small'),
    adv(10000, b'', origin=DER, what='empty'), adv(12500, b'\xff' * 31, origin=DER, what='only ff'), adv(15000, bytes(31), origin=DER, what='only zeros'), adv(17500, g + b'\0', origin=DER, what='one byte more at the end'), adv(20000, custom(m, -4500, 0, 2900, 62, False), origin=DER, what='wrong single value -45.00 °C in a correct packet'), adv(30000, custom(m, 2151, 4800, 2900, 63, False), origin=DER)]
case('damaged', 'broken packets. A real radio drops these by their checksum, so this tests the parser; single wrong values have been reported by users', 'pvvx #317, #442', [thermometer(16, a)], [0, 15000, 17500, 20000, 30000])

m = A(17); a = [adv(i * 250000, custom(m, 1990 + 10 * i, 5000, 2950, 7 + i), 10000, 25, SRC) for i in range(3)]
case('custom-slowest-setting', 'the slowest setting allowed: a packet every 10 s, a new value every 250 s. The counter stands still for 250 s without a fault', '[P12] src/app.c (test_config)', [thermometer(17, a, scan_response=atc_name(m))], [240000, 250000, 740000])

m, n, o = A(18), A(19), A(20)
case('two-thermometers', 'the chosen thermometer, a neighbour with the same format and one with BTHome', DER, [thermometer(18, series(m, 0, 10, [(2100, 5000, 2900), (2101, 5000, 2900), (2102, 5000, 2900)]), scan_response=atc_name(m)),
    thermometer(19, series(n, 700, 200, [(1500, 6500, 3000), (1499, 6500, 3000), (1498, 6500, 3000)]), rssi=-48, scan_response=atc_name(n)), thermometer(20, bthome(1400, 90, [(2650, 3000, 2800)] * 3), rssi=-55, scan_response=atc_name(o))], [1400, 11000, 29900])

m = A(21); base = custom(m, 2212, 4400, 2888, 41, False)
relay = lambda c, t: bytes([18, 0x16, 0x1A, 0x18]) + rev(m)[:3] + b'\1\1\1' + custom(m, t, 4400, 2888, c, False)[10:18] + b'\1'
RP = 'from the repeater'
a = [adv(0, base, 2500, 4, DER), adv(700, relay(41, 2212), 190, 5, SRC, RP), adv(1800, relay(41, 2212), 50, 10, SRC, RP), adv(10700, relay(42, 2214), 190, 5, SRC, RP + ', own packet not received'), adv(11800, relay(42, 2214), 50, 10, SRC, RP)]
case('repeater', "the vendor's ble-repeater: it sends each new value under the thermometer's address for 1.5 s, with 1 in place of the address bytes in the data", 'https://github.com/diyless/ble-repeater commit 5ace28a', [thermometer(21, a)], [0, 2300, 12300])

SERVICE = dict(service='ebe0ccb0-7a0a-4b0c-8a1a-6ff2997da3a6', characteristic='ebe0ccc1-7a0a-4b0c-8a1a-6ff2997da3a6', properties=['read', 'notify'])
def reads(*vals):
    r = []
    for h, origin, what in vals:
        x = conn(bytes.fromhex(h)); z = x['after']; e = dict(value=h, origin=origin)
        if what: e['what'] = what
        e['expected_original'] = dict(accepted=x['accepted'], next_read_in_ms=x['next_attempt_in_ms'])
        if x['accepted']: e['expected_original'].update(temperature=round(z['temperature'], 2), humidity=z['humidity'], battery_mv=z['battery_mv'], battery_level=z['battery_level'])
        r.append(e)
    return r
once = 'one packet is enough: the original connects, reads once, disconnects and reads again after 120 s (specs/05b-sensors.md, 7.5). While connected the thermometer sends no packets.'
LY = name('LYWSD03MMC')
m = A(22); case('stock-new', 'stock firmware, never added to the Xiaomi app: always the same 21 bytes; the value comes by connection without a key', 'packets and values published by users, see bluetooth-thermometers.md',
    [thermometer(22, [adv(0, new_stock(m), 1700, 360, AIR)], scan_response=LY, connection=dict(SERVICE, reads=reads(('59092b9a0a', AIR, None), ('36092af60b', AIR, None), ('35092af60b', AIR, None), ('33092af60b', AIR, None), ('06091f150c', AIR, None))))], [0], note=once)
m = A(23); case('stock-odd-values', 'stock firmware, unusual answers to the read', 'three zeros: GATT dump of 2020-04, see bluetooth-thermometers.md',
    [thermometer(23, [adv(0, new_stock(m), 1700, 360, AIR)], scan_response=LY, connection=dict(SERVICE, reads=reads(('000000', AIR, 'three zeros: too short'), ('0000000000', DER, 'five zeros: taken for 0 °C with an empty battery'), ('', DER, 'empty'), ('92fe2b9a0a', DER, 'below zero'), ('59092b9a0a', AIR, None))))], [0], note=once)
m = A(24); case('stock-connection-fails', 'stock firmware, the connection fails in every way', 'specs/05b-sensors.md, 7.5; https://github.com/LarsArtmann/SystemNix docs/services/home-assistant.md (a connection is accepted only now and then)',
    [thermometer(24, [adv(0, new_stock(m), 1700, 360, AIR)], scan_response=LY, connection=dict(SERVICE, attempts=['no answer to the connection request', 'connection lost before the service is found', 'service missing', 'characteristic missing', 'no answer to the read', 'connection lost during the read', 'value 59092b9a0a'], origin=DER))], [0],
    note='The original tries again after 2 s, or 5 s once a value exists; 0.5 s more if a connection was open.')
m = A(25); b = []
for i in range(2): b += [adv(i * 60000, idle(m, 0xBF + 2 * i), 1700, 34, AIR, 'no value'), adv(i * 60000 + 58000, cipher(m, 0xC0 + 2 * i, '95ef58763c26000097e2abb5'), 100, 20, AIR, 'encrypted value, sent as a quick burst')]
case('stock-added-to-the-app', 'stock firmware after it was added to the Xiaomi app: 19 bytes without a value, sometimes 30 bytes encrypted. The name comes only as scan response', 'Magalex2x14/LYWSD03MMC-info commit 62f7bf99; Home Assistant and xiaomi-ble tests; the times are shortened, really about 10 minutes', [thermometer(25, b, scan_response=LY)], [0, 119000],
    note='Not found by the original, which scans passively and wants 19 + 12 = 31 bytes in one packet. The cipher text belongs to another address, so it cannot be decrypted.')
m = A(26); case('stock-31-bytes-in-one-packet', 'the 31 bytes the original looks for: the packet without a value and the name in one. No proof that a thermometer sends them in one packet', 'specs/05b-sensors.md, 7.2', [thermometer(26, [adv(0, idle(m, 1) + LY, 1700, 10, DER)], connection=dict(SERVICE, reads=reads(('59092b9a0a', AIR, None))))], [0], note=once)

# ---- checks of our own
def elements(d):
    r = []; i = 0
    while i < len(d):
        n = d[i]
        if n == 0 or i + 1 + n > len(d): return None
        r.append((d[i + 1], d[i + 2:i + 1 + n])); i += n + 1
    return r
total = 0
for c in cases:
    for d in c['thermometers']:
        assert d['address'].startswith('a4:c1:38:')
        for e in d['advertising']:
            b = bytes.fromhex(e['data']); total += e.get('count', 1); assert len(b) <= 31, c['id']
            if c['id'] == 'damaged': continue
            el = elements(b); assert el, c['id']
            for ty, body in el:
                if ty == 0x16 and body[:2] == b'\x1a\x18' and len(body) == 17 and RP not in e.get('what', ''): assert body[2:8] == rev(d['address']), c['id']
                if ty == 0x16 and body[:2] == b'\x1a\x18' and len(body) == 15: assert body[2:8] == fwd(d['address'])
                if ty == 0x16 and body[:2] == b'\x95\xfe': assert body[7:13] == rev(d['address'])
        if 'scan_response' in d: assert elements(bytes.fromhex(d['scan_response']))
head = dict(about='Play-back list for a radio that acts as Bluetooth thermometers towards the firmware. All addresses are invented. Background: docs/research/bluetooth-thermometers.md',
    fields={'advertising': 'data = the whole advertising data; sent at from_ms, count times in all, every_ms apart (a real thermometer adds 0 to 10 ms at random). Times count from the start of the case',
        'scan_response': 'only for an active scan', 'connection': 'answers one after the other, one per read or attempt; the last one stays',
        'origin': [SRC, AIR, DER], 'expected_original': 'what the stock firmware 3.0.0 holds after the packets up to at_ms, computed with its machine code (class Ble of tools/re/gen_vectors_05_ble.py); '
        'failed = too old, connected_mode = the original will connect. For reads: the result of that read alone on a fresh start'}, cases=cases)
def dump(x, ind=0):
    one = json.dumps(x, ensure_ascii=False)
    if not isinstance(x, (dict, list)) or len(one) + ind <= 150 and not (isinstance(x, dict) and ('cases' in x or 'thermometers' in x)): return one
    pad = ' ' * (ind + 1)
    if isinstance(x, dict): return '{\n' + ',\n'.join(f'{pad}{json.dumps(k)}: {dump(v, ind + 1)}' for k, v in x.items()) + '\n' + ' ' * ind + '}'
    return '[\n' + ',\n'.join(pad + dump(v, ind + 1) for v in x) + '\n' + ' ' * ind + ']'
text = dump(head) + '\n'; assert json.loads(text) == json.loads(json.dumps(head))
os.makedirs(f'{ROOT}/tests/data/ble', exist_ok=True); open(f'{ROOT}/tests/data/ble/thermometers.json', 'w').write(text)
print(len(cases), 'cases', total, 'packets', len(text), 'bytes')
for c in cases:
    print(c['id'])
    for x in c['expected_original']: print('   ', x)
    for d in c['thermometers']:
        for x in d.get('connection', {}).get('reads', []): print('    read', x['value'], x['expected_original'])
