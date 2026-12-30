"""What Home Assistant shows for every entity, also when values are missing or somebody is gone; and how much is sent."""
import json
import time

from house import AVAILABILITY, OWN, STATE, compare_sensors, is_same, settle
from lab import wait_until

MAC, OLD = '0A1B2C3D4E70', '0A1B2C3D4E71'
SOURCE = {'selected': True, 'connected': True, 'temp': 19.8, 'seen': 7}
GONE = {'selected': True, 'connected': False, 'temp': None, 'seen': None}
BLUETOOTH = {'connected': True, 'mv': 2987, 'percent': 84, 'humidity': 47, 'temp': 20.13, 'loss': 3, 'rssi': -71, 'seen': 4}
NOTHING = {'connected': False, 'mv': None, 'percent': None, 'humidity': None, 'temp': None, 'loss': None, 'rssi': None, 'seen': None}
SOURCES = ('src_pushed_room', 'src_builtin', 'src_wired', 'src_pushed_outside', 'src_diyless', 'src_open_weather_map', 'src_weather_api')
CASES = [
    ('every sensor there', {'ble': BLUETOOTH, **{name: SOURCE for name in SOURCES}}),
    ('extreme numbers', {'flow': -0.05, 'return': 99.99609, 'pressure': 0.00390625, 'dhw': 127.996, 'integral': 0.00001, 'exhaust': 300, 'modulation': 100, 'outside': -17.25}),
    ('fault with flags', {'fault': True, 'fault_flags': 0x3D, 'oem_fault': 214, 'diagnostic': True}),
    ('no fault', {'fault': False, 'fault_flags': 0, 'oem_fault': 0, 'diagnostic': False}),
    ('Bluetooth sensor lost', {'ble': NOTHING, 'src_wired': GONE}),
    ('all sensors lost', {'room': None, 'room_failed': True, 'outside': None, 'boiler_outside': None, 'pressure': None, **{name: GONE for name in SOURCES}}),
    ('boiler lost', {'boiler_lost': True}),
    ('everything back', {'boiler_lost': False, 'room': 20.4, 'room_failed': False, 'outside': 3.5, 'boiler_outside': 3.5, 'pressure': 1.44,
                         'ble': BLUETOOTH, **{name: SOURCE for name in SOURCES}}),
]


def compare_descriptions(house, unit):
    """Units, classes, digits, icons and limits against the announcements."""
    register, states, wrong = house.ha.entities(), house.ha.states(), []
    digits = {row['ei']: row.get('dp') for row in house.ha.ws(type='config/entity_registry/list_for_display')['entities']}
    for unique, told in house.announced(unit).items():
        row = register.get(unique)
        if row is None:
            wrong.append(f'{unique}: missing')
            continue
        shown = states[row['entity_id']]['attributes']
        pairs = [('unit_of_measurement', 'unit_of_measurement'), ('device_class', 'device_class'), ('icon', 'icon'), ('min_temp', 'min_temp'), ('max_temp', 'max_temp'), ('temp_step', 'target_temp_step')]
        if told['component'] == 'sensor':
            pairs.append(('state_class', 'state_class'))
        wrong += [f'{unique}: {ours} told {told.get(ours)!r}, shown {shown.get(theirs)!r}' for ours, theirs in pairs if told.get(ours) != shown.get(theirs)]
        if 'modes' in told and told['modes'] != shown['hvac_modes']:
            wrong.append(f'{unique}: modes {shown["hvac_modes"]}')
        if told['component'] == 'sensor' and told.get('suggested_display_precision') != digits.get(row['entity_id']):
            wrong.append(f'{unique}: digits told {told.get("suggested_display_precision")}, used {digits.get(row["entity_id"])}')
        if row['entity_category'] != told.get('entity_category') or row['original_name'] != told['name'] or row['disabled_by']:
            wrong.append(f'{unique}: category, name or enabled')
    return wrong


def compare_climates(house, unit):
    """The three climates against the last messages."""
    state, online = house.last(unit, STATE), house.last(unit, AVAILABILITY)['climate'] == 'online'
    register, states, wrong = house.ha.entities(), house.ha.states(), []
    for prefix, mode, target, current, action in (('heat', 'mode', 'targetTemperature', 'temperature', 'action'),
                                                  ('manual', 'mode_manual', 'targetTemperature_manual', 'temperature_manual', 'action_manual'),
                                                  ('dhw', 'DHWMode', 'DHWSetpoint', 'DHWTemperature', 'DHWAction')):
        shown = states[register[f'diyless_{prefix}_{unit.mac}']['entity_id']]
        got = {'mode': shown['state'], **{key: shown['attributes'].get(key) for key in ('temperature', 'current_temperature', 'hvac_action')}}
        now = state[current]
        want = {'mode': state[mode] if online else 'unavailable', 'temperature': state[target], 'current_temperature': None if now in (None, '') else round(float(now), 1),
                'hvac_action': state[action] or None}
        wrong += [f'{prefix} {key}: message {want[key]!r}, shown {got[key]!r}' for key in want if want[key] != got[key]]
    return wrong


def check_shown(house, unit, name):
    count, wrong = compare_sensors(house, unit)
    wrong += compare_climates(house, unit)
    if unit.is_original:
        house.report.note(f'{name}: {len(wrong)} of {count} sensors and 3 climates show something else: {wrong}')
    else:
        house.report.check(f'{name}: {count} sensors and 3 climates show what the messages say', not wrong, wrong)


def part_entities(house):
    """State, unit, class, digits and availability of every entity, in good and in bad times; first the original's messages, then ours."""
    ha, report = house.ha, house.report
    for mac, original in ((OLD, True), (MAC, False)):
        who = 'original' if original else 'ours'
        unit = house.thermostat(mac, original, settings={} if original else {'sensorFallback': True})
        house.wait_for_life(unit)
        settle(6)
        wrong = compare_descriptions(house, unit)
        report.check(f'{who}: units, classes, digits, icons, limits are used as told', not wrong, wrong)
        (house.show_log if original else house.check_log)(f'{who}, first messages')
        for name, live in CASES:
            unit.live(**live)
            settle(11)
            check_shown(house, unit, f'{who}, {name}')
            (house.show_log if original else house.check_log)(f'{who}, {name}')
        part_absence(house, unit, who)
        unit.end()
        settle(1)


def alive(house, unit):
    states = house.ha.states()
    rows = [(row['entity_id'], states.get(row['entity_id'], {'state': 'missing'})['state']) for unique, row in house.ha.entities().items() if unit.mac in unique]
    return sum(state not in ('unavailable', 'missing') for _, state in rows)


def part_absence(house, unit, who):
    """Thermostat, broker and Home Assistant go and come back."""
    ha, report = house.ha, house.report
    usual = alive(house, unit)

    def comes_back(name, seconds=40):
        start = time.monotonic()
        back = wait_until(lambda: alive(house, unit) >= usual, seconds, 0.2)
        took = time.monotonic() - start
        settle(6)
        count, wrong = compare_sensors(house, unit)
        report.note(f'{who}, {name}: complete after {took:.1f} s')
        if who == 'original':
            report.note(f'{who}, {name}: {alive(house, unit)} of {usual} live, {wrong}')
        else:
            report.check(f'{who}, {name}: all {usual} live again', back and not wrong, f'{alive(house, unit)}, {wrong}')

    heating = ha.entities()[f'diyless_heat_{unit.mac}']['entity_id']
    unit.vanish()
    dead = wait_until(lambda: ha.state(heating)['state'] == 'unavailable', 8)
    if who == 'original':
        report.note(f'original, thermostat gone for 8 s: heating shown as {ha.state(heating)["state"]}, {alive(house, unit)} of {usual} entities look alive')
    else:
        report.check(f'{who}, thermostat gone: all are unavailable', dead and alive(house, unit) == 0, alive(house, unit))
        ha.restart()
        settle(3)
        report.check(f'{who}, thermostat gone, Home Assistant restarted: all are unavailable', alive(house, unit) == 0, alive(house, unit))
    unit.ask('restart')
    unit.connect()
    comes_back('thermostat back after a restart')
    ha.restart()
    comes_back('Home Assistant restarted')
    house.broker.stop()
    settle(3)
    house.broker.start()
    comes_back('broker restarted')
    house.broker.stop()
    house.broker.start(forget=True)
    comes_back('broker restarted without its memory')
    ha.restart()
    settle(12)
    here = len([unique for unique in ha.entities() if unit.mac in unique])
    text = f'{who}, broker without its memory, then Home Assistant restarted: {alive(house, unit)} of {usual} live, {here} known'
    if who == 'original':
        report.note(text)
        unit.settings(roomSp=20.5)  # which makes it announce everything again
        settle(12)
    else:
        report.check(text, alive(house, unit) >= usual)
    house.new_log()


def part_moves(house):
    """Settings that move or remove entities while everything runs, and what is left over after the way back."""
    ha, report = house.ha, house.report
    unit = house.thermostat(MAC)
    house.wait_for_life(unit)
    settle(6)
    usual, known = alive(house, unit), set(ha.entities())
    heating = ha.entities()[f'diyless_heat_{MAC}']['entity_id']
    for with_id in (False, True):
        start = time.monotonic()
        unit.settings(mqttIdTopics=with_id)
        settle(9)
        name = f'topics {"with" if with_id else "without"} the ID'
        report.check(f'{name}: the same entities, all live', alive(house, unit) == usual and set(ha.entities()) == known, f'{alive(house, unit)} of {usual}')
        kept = {topic: data for _, topic, data, retained in house.ear.since(start, AVAILABILITY) if retained}
        old = f'diyless_thermostat{"" if with_id else "_" + MAC}/avail'
        report.check(f'{name}: the availability on the old topic is removed', kept.get(old) == b'', kept)
        target = 19.5 if with_id else 19
        ha.call('climate.set_temperature', heating, temperature=target)
        settle(1)
        report.check(f'{name}: a command arrives', ha.state(heating)['attributes']['temperature'] == target)
    unit.settings(sensorFallback=True)
    settle(1.5)
    fallback = set(ha.entities()) - known
    unit.settings(sensorFallback=False)
    settle(1.5)
    report.check('the entity of the sensor fallback comes and goes with its setting', fallback == {OWN[1].format(MAC)} and set(ha.entities()) == known, fallback)
    house.check_log('moves')
    unit.settings(sensorFallback=True)
    settle(1.5)
    sensor = ha.entities()[OWN[1].format(MAC)]['entity_id']
    for value, expected in ((False, 'off'), (True, 'on'), (False, 'off'), (True, 'on')):
        unit.live(room_fallback=value)
        settle(6.5)
        report.check(f'the sensor fallback with {value}: {expected}', ha.state(sensor)['state'] == expected, ha.state(sensor)['state'])
    builtin = ha.entities()[OWN[2].format(MAC)]['entity_id']
    unit.live(src_builtin={'selected': False, 'connected': True, 'temp': 20.4, 'seen': None})
    for value in (23.5, 0, None, 21.25):  # beside another source; the last one is a value again
        unit.live(builtin=value)
        settle(6.5)
        shown = ha.state(builtin)['state']
        report.check(f'the built-in sensor with {value}', shown == 'unknown' if value is None else is_same(shown, value), shown)
    report.note(f'as Home Assistant has it: {builtin} {ha.state(builtin)["attributes"]}')
    unit.end()
    unit = house.thermostat(MAC, original=True, live={'builtin': None})
    settle(12)
    report.check('the built-in sensor without its value, after the way back: unknown', ha.state(builtin)['state'] == 'unknown', ha.state(builtin)['state'])
    report.check('the sensor fallback without its value, after it was on: off', ha.state(sensor)['state'] == 'off', ha.state(sensor)['state'])
    house.check_log('left over after the way back')
    for component, name in (('switch', 'boost'), ('binary_sensor', 'roomFallback'), ('sensor', 'builtinSensorTemp')):
        ha.call('mqtt.publish', topic=f'homeassistant/{component}/diyless_{MAC}/{name}/config', payload='', retain=True)
    settle(1)
    report.check('an empty kept message to their announcements removes all three', set(ha.entities()) == known - {OWN[0].format(MAC), OWN[2].format(MAC)}, set(ha.entities()) ^ known)
    unit.end()


def part_outside(house):
    """The sensor that tells that the heating curve works without a real outside temperature (decision 65)."""
    ha, report, mac, unique = house.ha, house.report, '0A1B2C3D4E75', 'diyless_0A1B2C3D4E75_outsideFallback'
    unit = house.thermostat(mac)
    house.wait_for_life(unit)
    settle(6)
    known = set(ha.entities())
    report.check('PID: there is no such entity', unique not in known)
    unit.settings(HeatingAlgo=1, OutTempSrc=2)
    settle(1.5)
    report.check('heating curve with a pushed outside temperature: it comes, and nothing else', set(ha.entities()) - known == {unique}, set(ha.entities()) - known)
    sensor = ha.entities()[unique]['entity_id']
    for value, expected in (('none', 'off'), ('live', 'off'), ('last', 'off'), ('assumed', 'on'), ('live', 'off'), ('assumed', 'on')):
        unit.live(curve_outside=value)
        settle(6.5)
        state = ha.state(sensor)
        report.check(f'{value}: {expected}, the attribute tells it', (state['state'], state['attributes'].get('outside_value')) == (expected, value), state)
    report.note(f'as Home Assistant has it: {ha.state(sensor)["entity_id"]} {ha.state(sensor)["attributes"]}')
    unit.settings(OutTempSrc=1)
    settle(1.5)
    report.check('the boiler as the source: it goes', unique not in ha.entities())
    unit.settings(OutTempSrc=2)
    settle(6.5)
    report.check('and comes back with its value', ha.state(sensor)['state'] == 'on', ha.state(sensor))
    house.check_log('outside')
    unit.end()
    unit = house.thermostat(mac, original=True, settings={'HeatingAlgo': 1, 'OutTempSrc': 2})
    settle(14)
    state = ha.state(sensor)
    report.check('left over after the way back, after it was on: off', state['state'] == 'off', state)
    report.note(f'its attribute then: {state["attributes"].get("outside_value")!r}')
    house.check_log('outside, after the way back')
    ha.restart()
    house.wait_for_life(unit)
    settle(7)
    report.note(f'after a restart of Home Assistant: {ha.state(sensor)["state"]!r}')
    ha.call('mqtt.publish', topic=f'homeassistant/binary_sensor/diyless_{mac}/outsideFallback/config', payload='', retain=True)
    settle(1)
    report.check('an empty kept message to its announcement removes it', unique not in ha.entities())
    ha.restart()
    house.wait_for_life(unit)
    report.check('for good', unique not in ha.entities())
    house.check_log('outside, at the end')
    unit.end()


def part_load(house):
    """How many messages of which size."""
    for mac, original in ((OLD, True), (MAC, False)):
        who = 'original' if original else 'ours'
        unit = house.thermostat(mac, original)
        settle(10)
        start = time.monotonic()
        for step in range(6):
            unit.live(flow=41.26 + step, modulation=37 + step, integral=12.34 + step / 10)
            settle(10)
        found = [message for message in unit.sent if message[0] >= start]
        house.report.note(f'{who}, one minute of heating: {len(found)} messages, {sum(len(m[2]) + len(m[1]) for m in found)} bytes, ' +
                          str({topic.rsplit('/', 1)[1]: (len([1 for m in found if m[1] == topic]), max(len(m[2]) for m in found if m[1] == topic)) for topic in {m[1] for m in found}}))
        mark = time.monotonic()
        unit.settings(roomSp=20.5)
        settle(1)
        found = [message for message in unit.sent if message[0] >= mark]
        house.report.note(f'{who}, after a new target: {len(found)} messages, {sum(len(m[2]) + len(m[1]) for m in found)} bytes')
        unit.live(ble=BLUETOOTH, fault=True, fault_flags=0x3D, **{name: {**SOURCE, 'temp': 19.87654, 'seen': 4294967} for name in SOURCES})
        days = {day: [{'t': f'{hour:02}:{minute:02}', 'v': 21.5} for hour in range(24) for minute in (0, 20)][:20] for day in ('mo', 'tu', 'we', 'th', 'fr', 'sa', 'su')}
        unit.settings(OtMqttOut=4, scheduleEn=True, schedule=json.dumps(days, separators=(',', ':')))
        unit.ask('log 50')
        settle(7)
        longest = {}
        for _, topic, data, _ in unit.sent:
            kind = 'announcement' if topic.endswith('/config') else topic.rsplit('/', 1)[1]
            longest[kind] = max(longest.get(kind, (0, '')), (len(data), topic.split('/')[-2] if kind == 'announcement' else ''))
        house.report.note(f'{who}, longest messages (buffer of the core 4096 bytes): {longest}')
        house.report.check(f'{who}: nothing was too long', not unit.notes, unit.notes)
        unit.end()
