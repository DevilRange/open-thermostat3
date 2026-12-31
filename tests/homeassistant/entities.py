"""What Home Assistant shows for every entity, also when values are missing or somebody is gone; and how much is sent."""
import json
import time

from house import AVAILABILITY, OWN, STATE, compare_sensors, is_same, settle, vendor_weather
from lab import VERSION_1, wait_until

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
    check_own_sensor(house, unit, 'intSenTemp', 'builtin')
    unit.end()
    unit = house.thermostat(MAC, original=True)
    settle(12)
    report.check('the sensor fallback without its value, after it was on: off', ha.state(sensor)['state'] == 'off', ha.state(sensor)['state'])
    house.check_log('left over after the way back')
    for component, name in (('switch', 'boost'), ('binary_sensor', 'roomFallback')):
        ha.call('mqtt.publish', topic=f'homeassistant/{component}/diyless_{MAC}/{name}/config', payload='', retain=True)
    settle(1)
    report.check('an empty kept message to their announcements removes both', set(ha.entities()) == known - {OWN[0].format(MAC)} | vendor_weather(MAC), set(ha.entities()) ^ known)
    unit.end()


def check_own_sensor(house, unit, name, live):
    """A sensor of the thermostat itself, while the room temperature comes from another one (F04). `live`: its name in live_values.h."""
    entity = house.ha.entities()[f'diyless_{unit.mac}_{name}']['entity_id']
    for value in (23.5, 0, None, 21.25):  # the last one is a value again
        unit.live(**{live: value, f'src_{live}': {'selected': False, 'connected': value is not None, 'temp': value or 0, 'seen': None}})
        settle(6.5)
        shown = house.ha.state(entity)['state']
        house.report.check(f'{name} beside another source with {value}', shown == 'unavailable' if value is None else is_same(shown, value), shown)
    house.report.note(f'as Home Assistant has it: {entity} {house.ha.state(entity)["attributes"]}')


def old_announcement(mac):
    """The entity "Built-in sensor temperature" as our versions 0.9.0 and 1.0.0 announced it."""
    base = f'diyless_thermostat_{mac}'
    return {'availability': {'topic': f'{base}/avail', 'value_template': '{{value_json.climate}}'}, 'enabled_by_default': True, 'device_class': 'temperature',
            'state_class': 'measurement', 'unit_of_measurement': '°C', 'name': 'Built-in sensor temperature', 'state_topic': f'{base}{STATE}',
            'value_template': '{{value_json.SensorInt | default(none)}}', 'suggested_display_precision': 1, 'unique_id': f'diyless_{mac}_builtinSensorTemp', '~': base,
            'expire_after': 60, 'entity_category': 'diagnostic', 'dev': {'ids': [f'diyless_{mac}'], 'name': 'DIYLESS Thermostat 3'}, 'o': {'name': 'Open Thermostat 3'}}


def version_1(house, mac, live):
    """The thermostat with our version 1.0.0. Without its program the original's messages stand in for it, with its one entity too many (F04)."""
    if VERSION_1:
        return house.thermostat(mac, settings={'tempSource': 2}, live=live, program=VERSION_1)
    unit = house.thermostat(mac, original=True, settings={'tempSource': 2}, live=live)
    house.wait_for_life(unit, 75)
    house.ear.send(f'homeassistant/sensor/diyless_{mac}/builtinSensorTemp/config', json.dumps(old_announcement(mac)), retain=True)
    return unit


def registered(house, unique):
    """What Home Assistant has stored about an entity and does not come from the last announcement: the original has no presets (F09), and the fault
    flags are a number for it (B172)."""
    changing = {'modified_at', 'capabilities'} | ({'options'} if unique.endswith('_otFaultFlags') else set())
    return {key: value for key, value in house.ha.entities().get(unique, {}).items() if key not in changing}


def check_link(house, unit):
    """The entity of the link to the boiler: "off" without the boiler, "unavailable" only without the thermostat (spec 03d, 3d-16)."""
    ha = house.ha
    link, flow = (ha.entities()[f'diyless_{unit.mac}_{name}']['entity_id'] for name in ('otConnState', 'otCHTemperature'))

    def seen(seconds, change, last):
        """All states of the link one after the other, until both entities are as in `last`."""
        states = [ha.state(link)['state']]

        def is_there():
            now = ha.state(link)['state'], ha.state(flow)['state']
            if now[0] != states[-1]:
                states.append(now[0])
            return now[0] == last[0] and (now[1] == 'unavailable') == last[1]
        change()
        wait_until(is_there, seconds)
        wait_until(lambda: is_there() and False, 6)  # and it stays so
        return states

    for name, change, last, wanted in (('the boiler is lost', lambda: unit.live(boiler_lost=True), ('off', True), ['on', 'off']),
                                       ('the boiler is back', lambda: unit.live(boiler_lost=False), ('on', False), ['off', 'on']),
                                       ('the thermostat is gone', unit.vanish, ('unavailable', True), ['on', 'unavailable']),
                                       ('the thermostat is back', unit.connect, ('on', False), ['unavailable', 'on'])):
        states = seen(20, change, last)
        house.report.check(f'link to the boiler, {name}: {wanted}', states == wanted, states)


def part_update(house):
    """A house that had our version 1.0.0 gets this one, then the original, then 1.0.0 again. The room temperature comes by Bluetooth."""
    ha, report, mac = house.ha, house.report, '0A1B2C3D4E76'
    beside = {'src_builtin': {'selected': False, 'connected': True, 'temp': 24.75, 'seen': None}, 'builtin': 24.75, 'ble': BLUETOOTH}
    first, second = f'diyless_{mac}_intSenTemp', f'diyless_{mac}_builtinSensorTemp'
    report.note(f'version 1.0.0: {"its own program" if VERSION_1 else "imitated"}')
    unit = version_1(house, mac, beside)
    house.wait_for_life(unit, 75)
    settle(8)
    known = set(ha.entities())
    shown = ha.state(ha.entities()[second]['entity_id'])['state']
    report.check('1.0.0: two entities for one sensor, one with the value', is_same(shown, 24.75) or not VERSION_1, shown)  # the original does not send it
    named = {first: 'sensor.warm_case', second: 'sensor.second_case', f'diyless_{mac}_dlOutSenTemp': 'sensor.cloud'}
    for unique, entity in named.items():
        ha.ws(type='config/entity_registry/update', entity_id=ha.entities()[unique]['entity_id'], new_entity_id=entity, name='Mine', area_id='kitchen')
    settle(6)
    report.check('1.0.0: the one of the original has none', ha.state(named[first])['state'] == 'unknown', ha.state(named[first])['state'])
    before = {unique: registered(house, unique) for unique in known}
    house.new_log()
    unit.end()

    unit = house.thermostat(mac, settings={'tempSource': 2}, live=beside)
    house.wait_for_life(unit)
    settle(7)
    now = set(ha.entities())
    report.check('ours: the second entity is gone', second not in now and house.ear.since(0, 'builtinSensorTemp/config')[-1][2:] == (b'', True))
    gone = {second} | vendor_weather(mac)
    report.check('ours: the four of the vendor\'s weather are gone, and no others', known - now == gone, known - now)
    changed = [unique for unique in now & known if registered(house, unique) != before[unique]]
    report.check('ours: the others are the same ones, with ID, name and area', not changed, changed)
    report.check('ours: and the original\'s shows the value', is_same(ha.state(named[first])['state'], 24.75), ha.state(named[first])['state'])
    ha.restart()
    house.wait_for_life(unit)
    settle(7)
    report.check('ours, Home Assistant restarted: the same', not gone & set(ha.entities()) and is_same(ha.state(named[first])['state'], 24.75), ha.state(named[first])['state'])
    check_link(house, unit)
    house.check_log('update from 1.0.0')
    unit.end()

    unit = house.thermostat(mac, original=True, settings={'tempSource': 2}, live={'src_builtin': {'selected': False, 'connected': False, 'temp': 0, 'seen': None}, 'builtin': None})
    settle(13)
    now = set(ha.entities())
    report.check('back to the original: only the switch Boost is left over', now - known <= {OWN[0].format(mac)} and known - now == {second}, now ^ known)
    changed = [unique for unique in now & known if registered(house, unique) != before[unique]]
    report.check('back to the original: every entity is as it was', not changed, changed)
    report.check('back to the original: the built-in sensor has no value', ha.state(named[first])['state'] == 'unavailable', ha.state(named[first])['state'])
    house.check_log('back to the original')
    unit.end()

    unit = version_1(house, mac, beside)
    house.wait_for_life(unit, 75)
    settle(8)
    report.check('1.0.0 again: all its entities are there', known <= set(ha.entities()), known - set(ha.entities()))
    changed = [unique for unique in known if registered(house, unique) != before[unique]]
    report.check('1.0.0 again: every entity is as it was, the second one too', not changed, {unique: registered(house, unique) for unique in changed[:2]})
    house.check_log('1.0.0 again')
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
    report.check('the boiler as the source: it stays', unique in ha.entities())
    unit.settings(HeatingAlgo=0)
    settle(1.5)
    report.check('PID: it goes', unique not in ha.entities())
    unit.settings(HeatingAlgo=1, OutTempSrc=2)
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
