"""What goes wrong in a house, with the real unit, and its own page. For whole_unit.py."""
import json
import time
from datetime import datetime
from zoneinfo import ZoneInfo

from house import OWN, vendor_weather, wait_until
from living_boiler import HEAT
from real_unit import CH_MAX, FILTER_S, FLOOR, KP, PATIENCE, ROOM, ROOT, SECOND_ROOM, climates, compare, differs, nearly, obeys, truth_of_boiler, truth_of_the_rest, web_check

RECORDED = 'A1B2C3D4E5F6'  # the thermostat of the vectors
PUSHED_LASTS_S, WIRED_LASTS_S = 16 * 60, 2 * 60  # core/include/ot3/fallback_limits.h


def check_announcements(house, unit):
    """The same topics as the original, kept by the broker, without its weather service (3d-17) and with our own two; each one is an entity."""
    with open(ROOT / 'specs/vectors/03-mqtt.json', encoding='utf-8') as file:
        recorded = json.load(file)['discovery'][1:]
    original = {topic.replace(RECORDED, unit.mac) for topic, payload, *_ in recorded if payload and '/dlOutSen' not in topic}
    ours = {f'homeassistant/switch/diyless_{unit.mac}/boost/config', f'homeassistant/binary_sensor/diyless_{unit.mac}/roomFallback/config'}  # Boost, F01; those of F05 only while it is on, see features.py
    last = {}
    wait_until(lambda: len({m[1] for m in unit.sent if m[1].endswith('/config')}) >= len(original | ours), 30 * PATIENCE)
    for _, topic, data, retained in unit.sent:
        if topic.endswith('/config') and data:
            last[topic] = retained
    house.report.check(f'the {len(original)} announcements of the original and {len(ours)} of ours, none more', set(last) == original | ours, set(last) ^ (original | ours))
    house.report.check('the broker keeps all of them', all(last.values()), [topic for topic, retained in last.items() if not retained])
    announced = set(house.announced(unit))
    known = {unique for unique in house.ha.entities() if unit.mac in unique}
    house.report.check(f'Home Assistant has made an entity of each ({len(known)})', known == announced and {text.format(unit.mac) for text in OWN} <= known and not vendor_weather(unit.mac) & known, known ^ announced)


def as_truth(value, by):
    """A value of the page as `compare` wants it."""
    if value is None or value == '':
        return 'unknown'
    return value if isinstance(value, bool) else nearly(value, by) if isinstance(value, (int, float)) else str(value)


def check_page(house, unit, name):
    """Home Assistant shows the same as the page of the unit, for everything that both have."""
    def pairs():
        control, system, config = web_check.state('/config-thermostat-state'), web_check.state('/system-status'), web_check.state('/config-state')
        slow = 8 * PATIENCE  # numbers that count seconds: the page is asked now, the last state may be 5 s old
        rows = {'otCHSetpoint': (control, 'chTarget'), 'otCHTemperature': (control, 'chTemp'), 'outdoorTemp': (control, 'outsideTemp'), 'otOutdoorTemp': (control, 'outsideOtTemp'),
                'stmExtSenTemp': (control, 'onewireTemp'), 'stmExtSenLastSeen': (control, 'onewireLastSeen', slow), 'mqttOutSenTemp': (control, 'mqttOutTemp'),
                'mqttOutSenConnState': (control, 'mqttOutConnected'), 'mqttOutSenLastSeen': (control, 'mqttOutLastSeen', slow),
                'otCHUpper': (system, 'boilerUpper'), 'otCHMax': (system, 'boilerMax'), 'otFlameLevel': (system, 'relModLevel'), 'otFlameState': (system, 'flameOn'),
                'mqttSenLastSeen': (system, 'sensorLastSeen', slow), 'uptime': (system, 'uptime', slow), 'piFactorI': (system, 'pidIntegralCurrent'),
                'otCHPressure': (system, 'chWaterPressure'), 'otDhwTemp2': (system, 'dhw2Temperature'), 'otExhaustTemp': (system, 'exhaustTemperature'),
                'otFaultCode': (system, 'faultCode'), 'otFaultFlags': (system, 'faultFlags'), 'dispOnLvl': (config, 'dispActBrightness'), 'dispDimLvl': (config, 'dispDimBrightness')}
        missing.clear()
        missing.extend(f'{entity} ({key})' for entity, (page, key, *_) in rows.items() if key not in page)
        # The page has one decimal for some of them.
        found = {entity: as_truth(page[key], by[0] if by else 0.06) for entity, (page, key, *by) in rows.items() if key in page}
        if 'stmExtSenTemp' in found and house.ha.state(unit.entity('diyless_{}_stmExtSenTemp'))['state'] in ('unknown', 'unavailable'):
            for entity in ('stmExtSenTemp', 'stmExtSenLastSeen'):  # Home Assistant only gets them while this sensor is the source, as with the original
                found.pop(entity, None)
        return found
    missing = []
    compare(house, unit, f'the page of the unit, {name}', pairs, 40)
    house.report.check(f'the page has all of these, {name}', not missing, missing)
    heating, water = (house.ha.state(unit.entity(f'diyless_{prefix}_{{}}')) for prefix in ('heat', 'dhw'))
    browser = web_check.Browser()
    page = browser.state()
    browser.close()
    shown = [f'{float(state["attributes"][key]):.1f}' for state in (heating, water) for key in ('current_temperature', 'temperature')]
    shown += [heating['state'], heating['attributes']['hvac_action'], water['attributes']['hvac_action']]
    live = [f'{float(page[key]):.1f}' for key in ('c_current', 'c_target', 'w_current', 'w_target')] + [page['c_mode'], page['c_action'], page['w_action']]
    house.report.check(f'the climates show the same as the page, {name}', shown == live, f'shown {shown}, page {live}')


def check_late(house, unit, name, start, before):
    """Not one pushed value may count as too old. That happened to every second one when it came later than the time of the loop pass. Without the time in
    which the unit is not at the broker, and only while it takes the room temperature from there."""
    after = [(topic, json.loads(data)) for when, topic, data, _ in list(unit.sent) if when >= start and data and topic.endswith(('/avail', '/properties'))]
    seen = [content for topic, content in after if topic.endswith('/avail')]
    lost = {group: sum(old['climate'] == new['climate'] == old[group] == 'online' and new[group] == 'offline' for old, new in zip(seen, seen[1:])) for group in ('mqttSensor', 'mqttOutSensor')}
    states = [content for topic, content in after if topic.endswith('/properties')]
    failed = sum(content.get('SensorError') is True for content in states)
    sent = unit.pushed - before
    arrived = [content for content in seen if content['mqttSensor'] == 'online']
    house.report.check(f'{name}: the pushed room temperature counts, in {len(arrived)} of {len(seen)} messages about the availability, with {len(states)} states', arrived and states)
    house.report.check(f'{name}: {sent} pushed values, none was called too old (room {lost["mqttSensor"]}, outside {lost["mqttOutSensor"]}, states with a sensor error {failed})',
                       sent and not failed and not any(lost.values()))


def check_pushes(house, unit, minutes):
    """Nothing but many pushed values."""
    heating = unit.entity('diyless_heat_{}')
    began = wait_until(lambda: unit.boiler.order(HEAT) and house.ha.state(heating)['attributes']['current_temperature'] == unit.room, 120 * PATIENCE)
    house.report.check('it heats with the pushed room temperature', began, unit.boiler.flow_order)
    start, before = time.monotonic(), unit.pushed
    time.sleep(minutes * 60)
    check_late(house, unit, f'{minutes:.0f} minutes', start, before)
    off = [new['attributes'].get('hvac_action') for when, entity, _, new in list(house.ha.changes) if when >= start and entity == heating and new and new['attributes'].get('hvac_action') != 'heating']
    house.report.check('the heating stayed on in Home Assistant', not off, f'{len(off)} times not')


def check_schedule(house, unit):
    """The weekly schedule in a time zone of its own. PID, room 20, target 20.2, with a clock."""
    print('--- the weekly schedule, in a time zone two hours or more from that of Home Assistant', flush=True)
    boiler, report, ha = unit.boiler, house.report, house.ha
    heating, boost, schedule = unit.entity('diyless_heat_{}'), unit.entity('diyless_boost_{}'), unit.entity('diyless_schedulesw_{}')
    zone = ZoneInfo('Europe/Athens')

    def orders(target):
        return boiler.order(HEAT) and abs((boiler.flow_order or 0) - FLOOR - KP * (target - ROOM)) <= 1

    def shows(target, preset='none'):
        return {heating: {'state': 'heat', 'temperature': float(target), 'preset_mode': preset}, boost: {'state': 'on' if preset == 'boost' else 'off'}}

    def store(*wanted):
        points = sorted(({'t': datetime.fromtimestamp(when, zone).strftime('%H:%M'), 'v': value} for when, value in wanted), key=lambda point: point['t'])
        plan = {'tz_id': 353, 'tz': 'EET-2EEST,M3.5.0/3,M10.5.0/4', 'skd': {day: points for day in ('su', 'mo', 'tu', 'we', 'th', 'fr', 'sa')}}
        report.check('the page takes the schedule', web_check.ask('POST', '/save-schedule', json.dumps(plan), web_check.JSON)[0] == 200)

    def switch(state):
        ha.call(f'switch.turn_{state}', schedule)
        done = wait_until(lambda: ha.state(schedule)['state'] == ha.state(unit.entity('diyless_{}_scheduleState'))['state'] == state, 30 * PATIENCE)
        report.check(f'switched {state} in Home Assistant, on the page too', done and web_check.state('/schedule-state')['enabled'] == int(state == 'on'), ha.state(schedule))

    # Without the optimum start every point comes at its time. The one in force is that of the day before (spec 03b, 8.1).
    web_check.save(optStart=False)
    first = (int(time.time() + 120) // 60 + 1) * 60
    second = first + 240
    store((first, 20.8), (second, 19.8))
    switch('on')
    report.check('the point in force counts at once, 19.8: heating off', wait_until(lambda: not boiler.order(HEAT) and not differs(house, shows(19.8)), 60), differs(house, shows(19.8)))
    time.sleep(max(0, first - 3 - time.time()))
    report.check('until the next point nothing changes', not boiler.order(HEAT) and not differs(house, shows(19.8)), differs(house, shows(19.8)))
    came = wait_until(lambda: orders(20.8), 60 + 30 * PATIENCE, 0.2)
    late = time.time() - first
    report.check(f'the first point, 20.8: at the boiler {late:.0f} s after its time', came and 0 <= late <= 25 + 10 * PATIENCE, boiler.flow_order)
    report.check('and in Home Assistant', wait_until(lambda: not differs(house, shows(20.8)), 10 * PATIENCE, 0.2), differs(house, shows(20.8)))
    minutes = int(second - time.time()) // 60 + 2
    obeys(house, unit, f'boost to 20.6 for {minutes} minutes, over the second point', lambda: unit.publish('hold', json.dumps({'mode': 'boost', 'temp': 20.6, 'minutes': minutes})),
          lambda: orders(20.6), shows(20.6, 'boost'))
    time.sleep(max(0, second + 40 - time.time()))
    report.check('the second point waits for the end of the boost', orders(20.6) and not differs(house, shows(20.6, 'boost')), differs(house, shows(20.6, 'boost')))
    ended = wait_until(lambda: not boiler.order(HEAT) and not differs(house, shows(19.8)), minutes * 60 + 30 * PATIENCE, 0.2)
    report.check('after it the second point counts, 19.8: heating off', ended, f'{boiler.flow_order} {differs(house, shows(19.8))}')
    switch('off')

    # With it (the default) the unit takes about 35 minutes for 0.8 K at -4.5 degrees outside, so a point in 20 minutes begins now.
    web_check.save(optStart=True)
    store((time.time() + 20 * 60, 20.8), (time.time() + 40 * 60, 19.8))
    switch('on')
    report.check('optimum start: 20.8 long before its time', wait_until(lambda: orders(20.8) and not differs(house, shows(20.8)), 60 + 30 * PATIENCE), differs(house, shows(20.8)))
    switch('off')
    obeys(house, unit, 'target 20.2 after the schedule', lambda: ha.call('climate.set_temperature', heating, temperature=20.2), lambda: orders(20.2), shows(20.2))


def check_failures(house, unit):
    """After check_commands: PID, room by MQTT, target 20.2."""
    unit.room = unit.room_now = ROOM
    unit.target = 20.2
    boiler, report, ha = unit.boiler, house.report, house.ha
    heating, boost = unit.entity('diyless_heat_{}'), unit.entity('diyless_boost_{}')

    def heats(value):
        return boiler.order(HEAT) and abs((boiler.flow_order or 0) - value) <= 1

    def warm(target, preset='none'):
        return {heating: {'state': 'heat', 'temperature': float(target), 'preset_mode': preset}, boost: {'state': 'on' if preset == 'boost' else 'off'}}

    def everything(source='mqtt'):
        return lambda: {**truth_of_boiler(unit), **truth_of_the_rest(unit, source)}

    def hold_end():
        end = ha.state(heating)['attributes'].get('hold_end')
        return end and datetime.fromisoformat(end).timestamp()

    usual = FLOOR + KP * 0.2
    report.check('20 degrees again: it heats', wait_until(lambda: heats(usual), FILTER_S), boiler.flow_order)
    began, before = time.monotonic(), unit.pushed

    print('--- a hold that is changed, and its end by time', flush=True)
    obeys(house, unit, 'hold: boost to 20.6 for 45 minutes', lambda: unit.publish('hold', '{"mode":"boost","temp":20.6,"minutes":45}'), lambda: heats(FLOOR + KP * 0.6), warm(20.6, 'boost'))
    begin = time.monotonic()
    obeys(house, unit, 'the running hold is changed: 20.8 for 1 minute', lambda: unit.publish('hold', '{"mode":"boost","temp":20.8,"minutes":1}'), lambda: heats(FLOOR + KP * 0.8), warm(20.8, 'boost'))
    ended = wait_until(lambda: heats(usual), 60 + 30 * PATIENCE, 0.2)
    lasted = time.monotonic() - begin
    report.check(f'it ends by itself after {lasted:.0f} s, at the boiler', ended and 55 <= lasted <= 60 + 15 * PATIENCE, boiler.flow_order)
    shown = wait_until(lambda: (lambda now: now['preset_mode'] == 'none' and now['temperature'] == 20.2)(ha.state(heating)['attributes']), 10 * PATIENCE, 0.2)
    report.check('and in Home Assistant, with the old target', shown and ha.state(boost)['state'] == 'off', ha.state(heating))

    print('--- a clock from now on', flush=True)
    report.check('the unit asks the time server', unit.start_clock())
    asked = time.time()
    obeys(house, unit, 'boost to 20.6 for 45 minutes, with a clock', lambda: unit.publish('hold', '{"mode":"boost","temp":20.6,"minutes":45}'), lambda: heats(FLOOR + KP * 0.6), warm(20.6, 'boost'))
    end = wait_until(hold_end, 30 * PATIENCE)
    report.check(f'hold_end is in 45 minutes ({ha.state(heating)["attributes"].get("hold_end")})', end and abs(end - asked - 45 * 60) <= 10 * PATIENCE, end)
    obeys(house, unit, 'preset none, with a clock', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='none'), lambda: heats(usual), warm(20.2))
    report.check('then there is no hold_end', hold_end() is None, hold_end())

    print('--- the broker is away for 40 s', flush=True)
    house.broker.stop()
    gone = time.monotonic()
    time.sleep(40)
    asked = [word for when, word in boiler.words if when > gone + 5]
    report.check(f'the unit goes on heating without a broker ({len(asked)} messages to the boiler)', len(asked) > 10 and heats(usual), boiler.flow_order)
    house.broker.start()
    back = time.monotonic()
    report.check('the heating is there again', house.wait_for_life(unit, 90 * PATIENCE))
    report.note(f'after {time.monotonic() - back:.0f} s')
    # Home Assistant still has its old values, so they prove nothing before the unit has told new ones.
    fresh = wait_until(lambda: any(when > back and not retained for when, _, _, retained in unit.states), 30 * PATIENCE)
    report.check('a new state of the unit has come', fresh)
    compare(house, unit, 'broker back', everything(), 90)
    others = [line for line in house.new_log() if 'The connection was lost' not in line]
    report.check('the lost connection is the only warning in Home Assistant\'s log', not others, others)
    obeys(house, unit, 'a command after it, target 20.7', lambda: ha.call('climate.set_temperature', heating, temperature=20.7), lambda: heats(FLOOR + KP * 0.7), warm(20.7))
    obeys(house, unit, 'target 20.2 again', lambda: ha.call('climate.set_temperature', heating, temperature=20.2), lambda: heats(usual), warm(20.2))

    print('--- power cut during a boost', flush=True)
    obeys(house, unit, 'boost to 20.6 for 45 minutes', lambda: unit.publish('hold', '{"mode":"boost","temp":20.6,"minutes":45}'), lambda: heats(FLOOR + KP * 0.6), warm(20.6, 'boost'))
    time.sleep(20)
    end = hold_end()
    unit.cut_power()
    cut = time.monotonic()
    entities = {unique: row['entity_id'] for unique, row in ha.entities().items() if unit.mac in unique}

    def alive():
        now = ha.states()
        return [entity for entity in entities.values() if now[entity]['state'] != 'unavailable']
    dead = wait_until(lambda: not alive(), 40 * PATIENCE, 0.5)
    report.check(f'without power all {len(entities)} entities are unavailable after {time.monotonic() - cut:.1f} s', dead, alive())
    unit.launch(keeps_flash=True)
    report.check('it comes back by itself', house.wait_for_life(unit, 120 * PATIENCE))
    report.check('and orders heat as before: the boost goes on', wait_until(lambda: heats(FLOOR + KP * 0.6), 120 * PATIENCE), f'{boiler.flow_order} {boiler.orders}')
    unit.target = 20.6
    compare(house, unit, 'after the power cut', everything(), 90)
    now = ha.state(heating)
    report.check('Home Assistant shows the boost', now['attributes']['preset_mode'] == 'boost' and now['attributes']['temperature'] == 20.6 and ha.state(boost)['state'] == 'on', now)
    kept = wait_until(lambda: end and hold_end() and abs(hold_end() - end) <= 2, 90 * PATIENCE)
    report.check('with the same end as before', kept, f'{end} {hold_end()}')
    obeys(house, unit, 'preset none', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='none'), lambda: heats(usual), warm(20.2))
    unit.target = 20.2

    check_schedule(house, unit)
    check_late(house, unit, 'failures', began, before)

    print('--- no more room temperature by MQTT from now on; until it is too old, a restart of Home Assistant and a silent wired sensor', flush=True)
    unit.pushes_room = False
    time.sleep(1)
    last = max(message[0] for message in house.ear.messages if message[1].endswith('/properties/temperature'))
    ha.restart()
    report.check('Home Assistant restarted: the heating is there again', house.wait_for_life(unit, 60 * PATIENCE))
    compare(house, unit, 'Home Assistant restarted', lambda: {**everything()(), 'mqttSenLastSeen': nearly(time.monotonic() - last, 9 * PATIENCE)}, 90)
    obeys(house, unit, 'a command after it, target 20.7', lambda: ha.call('climate.set_temperature', heating, temperature=20.7), lambda: heats(FLOOR + KP * 0.7), warm(20.7))
    obeys(house, unit, 'target 20.2 again', lambda: ha.call('climate.set_temperature', heating, temperature=20.2), lambda: heats(usual), warm(20.2))

    boiler.now['wired'] = SECOND_ROOM
    unit.publish('tempSource', 'External')
    report.check('the wired sensor as the source, 18.5: it heats more', wait_until(lambda: heats(CH_MAX), 90 * PATIENCE), boiler.flow_order)
    boiler.wired_is_silent = True
    silent = time.monotonic()
    off = wait_until(lambda: not boiler.order(HEAT), WIRED_LASTS_S + 60 * PATIENCE, 0.5)
    lasted = time.monotonic() - silent
    report.check(f'the wired sensor is silent: heating off after {lasted:.0f} s', off and WIRED_LASTS_S - 10 <= lasted <= WIRED_LASTS_S + 15 * PATIENCE, boiler.flow_order)
    gone = dict.fromkeys(('stmExtSenTemp', 'stmExtSenConnState', 'stmExtSenState', 'stmExtSenLastSeen'), 'unavailable')
    compare(house, unit, 'the wired sensor is silent', lambda: {**truth_of_boiler(unit), **gone}, 60)
    climates(house, unit, {'heat': ('heat', 20.2, None, 'idle')}, 'the wired sensor is silent')
    boiler.wired_is_silent = False
    unit.room_now = SECOND_ROOM
    report.check('it speaks again: heating', wait_until(lambda: heats(CH_MAX), 90 * PATIENCE), boiler.flow_order)
    compare(house, unit, 'the wired sensor speaks again', everything('wired'), 90)
    unit.publish('tempSource', 'MQTT')
    unit.room_now = ROOM
    counts = wait_until(lambda: boiler.order(HEAT) and boiler.flow_order < CH_MAX - 2, 90 * PATIENCE)  # on its way down, the filter is slow
    report.check('the last room temperature by MQTT still counts', counts, boiler.flow_order)

    off = wait_until(lambda: not boiler.order(HEAT), PUSHED_LASTS_S - (time.monotonic() - last) + 60 * PATIENCE, 0.5)
    lasted = time.monotonic() - last
    report.check(f'no room temperature by MQTT: heating off {lasted / 60:.1f} min after the last one', off and PUSHED_LASTS_S - 10 <= lasted <= PUSHED_LASTS_S + 15 * PATIENCE, boiler.flow_order)
    compare(house, unit, 'no room temperature by MQTT', lambda: {**truth_of_boiler(unit), 'mqttOutSenTemp': nearly(unit.outside), 'mqttOutSenConnState': True, 'roomFallback': False,
                                                                 **dict.fromkeys(('mqttSenTemp', 'mqttSenConnState', 'mqttSenState', 'mqttSenLastSeen'), 'unavailable')}, 60)
    climates(house, unit, {'heat': ('heat', 20.2, None, 'idle')}, 'no room temperature by MQTT')
    unit.pushes_room = True
    report.check('it comes again: heating', wait_until(lambda: heats(usual), FILTER_S), boiler.flow_order)
    compare(house, unit, 'room temperature again', everything(), 90)
