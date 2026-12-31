"""Our MQTT messages against a real Home Assistant: change of firmware, entities, commands, boost, load. Started by run.sh. Usage: run.py [PART ...]"""
import json
import os
import sys
import time

import commands
from entities import part_entities, part_load, part_moves, part_outside, part_update
from house import OWN, STATE, House, compare_sensors, settle, vendor_weather
from lab import Thermostat, wait_until
from repairs import part_repairs

VECTORS = os.environ['OT3_VECTORS']
RECORDED = 'A1B2C3D4E5F6'  # the thermostat of the recorded messages

# What is different in the houses in which the firmware is changed. `down`: Home Assistant is off while it happens.
CHANGES = [
    {'name': 'usual settings', 'mac': RECORDED},
    {'name': 'topics without ID, schedule on', 'mac': '0A1B2C3D4E52', 'settings': {'mqttIdTopics': False, 'scheduleEn': True}, 'down': True},
    {'name': 'other limits, period 30 s', 'mac': '0A1B2C3D4E53', 'settings': {'RoomSpMin': 7, 'RoomSpMax': 26, 'RoomSpStep': 0.1, 'chMin': 40, 'chLimit': 70, 'HaStatePeriod': 30}},
    {'name': 'Hybrid, a boiler that cools, other sources', 'mac': '0A1B2C3D4E54', 'settings': {'HeatingAlgo': 2, 'OutTempSrc': 2, 'tempSource': 1, 'sensorFallback': True},
     'live': {'cooling_supported': True, 'src_builtin': {'selected': False, 'connected': True, 'temp': 20.4, 'seen': None},
              'src_pushed_room': {'selected': True, 'connected': True, 'temp': 20.4, 'seen': 12},
              'src_pushed_outside': {'selected': True, 'connected': True, 'temp': 3.5, 'seen': 33}}},
]


def automation(number):
    """Uses two entities under the names that the user gave them."""
    return {'id': f'burner{number}', 'alias': f'Burner {number}', 'triggers': [{'trigger': 'state', 'entity_id': f'binary_sensor.burner_{number}', 'to': 'on'}],
            'actions': [{'action': 'climate.set_temperature', 'target': {'entity_id': f'climate.living_{number}'}, 'data': {'temperature': 22.5}}]}


def part_recorded(house):
    """Our program without its corrections sends what the original was recorded with. So it can stand in for it in the other parts."""
    report = house.report
    with open(f'{VECTORS}/03-mqtt.json', encoding='utf-8') as file:
        vectors = json.load(file)
    unit = Thermostat(RECORDED, original=True)
    unit.live(max_ch=75, outside=0.0)
    unit.connect()
    settle(2)
    unit.end()
    recorded = [(topic, payload, bool(retained)) for topic, payload, _, retained in vectors['discovery'][1:]]
    sent = [(topic, json.loads(data) if data else '', retained) for _, topic, data, retained in unit.sent if topic.endswith('/config')]
    report.check('the 74 recorded announcements, in their order', sent == recorded, f'{len(sent)} sent')
    first = vectors['first_state_messages'][0][1]
    state = house.last(unit, STATE)
    report.check('the recorded first state message', state is not None and {**state, 'uptime': 5} == first,
                 {k: (first.get(k), (state or {}).get(k)) for k in first if first.get(k) != (state or {}).get(k)})
    for topic, *_ in recorded:
        house.ear.send(topic, '', retain=True)
    settle(2)
    report.check('empty announcements remove all entities', not house.ha.entities())
    house.check_log('recorded messages')


def make_own(house, unit, number):
    """What a user does with the entities."""
    ha, ids = house.ha, {unique: row['entity_id'] for unique, row in house.ha.entities().items() if unit.mac in unique}
    mac = unit.mac

    def change(unique, **values):
        answer = ha.ws(type='config/entity_registry/update', entity_id=ids[unique], **values)
        if 'error' in answer:
            raise RuntimeError(f'{unique}: {answer}')
        ids[unique] = values.get('new_entity_id', ids[unique])

    change(f'diyless_heat_{mac}', new_entity_id=f'climate.living_{number}', name=f'Heating {number}', area_id='living_room', icon='mdi:sofa', aliases=['warmth'])
    change(f'diyless_{mac}_otFlameState', new_entity_id=f'binary_sensor.burner_{number}', name=f'Burner {number}', area_id='kitchen')
    change(f'diyless_{mac}_otCHTemperature', new_entity_id=f'sensor.water_{number}', name=f'Water {number}')
    change(f'diyless_{mac}_otCHTemperature', options_domain='sensor', options={'display_precision': 0, 'unit_of_measurement': '°F'})
    change(f'diyless_schedulesw_{mac}', name=f'Clock {number}', hidden_by='user')
    change(f'diyless_{mac}_ambLight', disabled_by='user')
    change(f'diyless_dhw_{mac}', new_entity_id=f'climate.shower_{number}', area_id='bedroom')
    change(f'diyless_{mac}_dlOutSenState', new_entity_id=f'binary_sensor.cloud_{number}', name=f'Cloud {number}', area_id='kitchen')  # ours removes it
    device = next(row for row in ha.ws(type='config/device_registry/list') if ['mqtt', f'diyless_{mac}'] in row['identifiers'])
    ha.ws(type='config/device_registry/update', device_id=device['id'], name_by_user=f'Hall {number}', area_id='living_room')


def picture(house, unit):
    """Everything that a user would notice: register of the entities, device, attributes that the statistics depend on."""
    states = house.ha.states()
    rows = {}
    for unique, row in house.ha.entities().items():
        if unit.mac not in unique:
            continue
        shown = states.get(row['entity_id'])
        kept = {key: value for key, value in row.items() if key not in ('modified_at', 'capabilities')}
        kept['shown'] = {key: value for key, value in (shown or {'attributes': {}})['attributes'].items()
                         if key in ('unit_of_measurement', 'device_class', 'state_class', 'friendly_name', 'icon', 'min_temp', 'max_temp', 'target_temp_step', 'hvac_modes')}
        kept['alive'] = shown is not None and shown['state'] != 'unavailable'
        kept['exists'] = shown is not None
        rows[unique] = kept
    devices = [row for row in house.ha.ws(type='config/device_registry/list') if ['mqtt', f'diyless_{unit.mac}'] in row['identifiers']]
    return rows, devices


def compare_pictures(house, name, before, after, mac, own_expected, gone=frozenset(), may_change=()):
    """`gone`: the entities that have to be missing afterwards."""
    report, own = house.report, {text.format(mac) for text in OWN}
    (old, old_devices), (new, new_devices) = before, after
    report.check(f'{name}: every entity is still there' + (f', but for {len(gone)}' if gone else ''), set(old) - set(new) == gone, sorted(set(old) - set(new)))
    report.check(f'{name}: only our own ones are new', set(new) - set(old) <= own and len(set(new) & own) == own_expected, sorted(set(new) - set(old)))
    changed = {}
    for unique in set(old) & set(new):
        if unique.endswith('_otFaultFlags'):  # a text, which the original announces as a number (B172)
            for row in (old[unique], new[unique]):
                row['shown'] = {key: value for key, value in row['shown'].items() if key != 'state_class'}
                row['options'] = {key: value for key, value in row['options'].items() if value != {'suggested_display_precision': 0}}
        difference = {key: (old[unique].get(key), new[unique].get(key)) for key in old[unique] if old[unique].get(key) != new[unique].get(key) and key not in ('alive', *may_change)}
        if difference:
            changed[unique] = difference
    report.check(f'{name}: names, IDs, areas, options, units and limits are the same', not changed, changed)
    dead = [unique for unique in old if unique not in gone and old[unique]['alive'] and not new.get(unique, {}).get('alive')]
    report.check(f'{name}: nothing that lived is dead', not dead, dead)
    ids, second = [row['entity_id'] for row in new.values()], [row['entity_id'] for unique, row in new.items() if unique not in old and row['entity_id'].endswith('_2')]
    report.check(f'{name}: nothing twice', len(ids) == len(set(ids)) and not second, second)
    report.check(f'{name}: one device, the same one, with its name and area', len(new_devices) == 1 and
                 all(old_devices[0][key] == new_devices[0][key] for key in ('id', 'name', 'name_by_user', 'area_id', 'manufacturer', 'model', 'serial_number', 'identifiers')),
                 new_devices)


def delete_left_over(house, name, unit):
    """Home Assistant was off when our firmware removed the vendor's weather service: it does not hear of it, and the user can delete what is left."""
    left = {unique: row['entity_id'] for unique, row in house.ha.entities().items() if unique in vendor_weather(unit.mac)}
    shown = {entity: (house.ha.state(entity) or {'state': 'missing'})['state'] for entity in left.values()}
    house.report.check(f'{name}: the four of the vendor\'s weather are left over, without a value', len(left) == 4 and set(shown.values()) == {'unavailable'}, shown)
    answers = [house.ha.ws(type='config/entity_registry/remove', entity_id=entity) for entity in shown]
    house.report.check(f'{name}: the user can delete them', not vendor_weather(unit.mac) & set(house.ha.entities()), answers)


def check_automation(house, name, unit, number):
    """The user's automation: the burner starts, the heating is set to 22.5."""
    unit.settings(roomSp=20)
    unit.live(flame=False)
    settle(1)
    wait_until(lambda: house.ha.state(f'binary_sensor.burner_{number}')['state'] == 'off', 40)
    start = time.monotonic()
    unit.live(flame=True)
    wait_until(lambda: house.ha.state(f'climate.living_{number}')['attributes'].get('temperature') == 22.5, 46)
    sent = [message[2] for message in house.ear.since(start, '/targetTemperature')]
    shown = house.ha.state(f'climate.living_{number}')['attributes'].get('temperature')
    house.report.check(f'{name}: the automation works', sent == [b'22.5'] and shown == 22.5, f'{sent}, shown {shown}')


def part_change(house):
    """Original -> ours -> original, with entities that the user has made their own."""
    for number, change in enumerate(CHANGES, 1):
        name, report, ha = change['name'], house.report, house.ha
        settings, live = change.get('settings', {}), change.get('live', {})
        plain = {key: value for key, value in settings.items() if key != 'sensorFallback'}
        print(f'--- {name}', flush=True)
        old = house.thermostat(change['mac'], original=True, settings=plain, live=live)
        report.check(f'{name}: the original shows up', house.wait_for_life(old, 75))
        make_own(house, old, number)
        settle(12 if settings.get('HaStatePeriod', 5) == 5 else 62)  # a disabled one makes Home Assistant load the integration again after 30 s
        settle(32)
        house.wait_for_life(old, 75)
        before = picture(house, old)
        check_automation(house, f'{name}, original', old, number)
        house.show_log(f'{name}, original')

        if change.get('down'):
            ha.stop()
        old.end()
        new = house.thermostat(change['mac'], settings=settings, live=live)
        start = time.monotonic()
        if change.get('down'):
            settle(3)
            ha.start()
        house.wait_for_life(new)
        report.note(f'the heating entity lives {time.monotonic() - start:.1f} s after our firmware connected')
        settle(6)
        if change.get('down'):
            delete_left_over(house, name, new)
        own = 2 if settings.get('sensorFallback') else 1
        compare_pictures(house, f'{name}, ours', before, picture(house, new), new.mac, own, vendor_weather(new.mac))
        count, wrong = compare_sensors(house, new)
        report.check(f'{name}, ours: {count} sensors show what the message says', not wrong, wrong)
        check_automation(house, f'{name}, ours', new, number)
        ha.restart()
        house.wait_for_life(new)
        settle(settings.get('HaStatePeriod', 5) + 2)
        compare_pictures(house, f'{name}, ours after a restart of Home Assistant', before, picture(house, new), new.mac, own, vendor_weather(new.mac))
        house.check_log(f'{name}, ours')

        new.end()
        back = house.thermostat(change['mac'], original=True, settings=plain, live=live)
        settle(1)
        house.wait_for_life(back, 75)
        settle(12)
        compare_pictures(house, f'{name}, back to the original', before, picture(house, back), back.mac, own)
        check_automation(house, f'{name}, back to the original', back, number)
        for text in OWN:
            row = ha.entities().get(text.format(back.mac))
            if row:
                report.note(f'left over: {row["entity_id"]}, shown as {ha.state(row["entity_id"])["state"]}')
        house.show_log(f'{name}, back to the original')
        back.end()


PARTS = {'recorded': part_recorded, 'change': part_change, 'entities': part_entities, 'commands': commands.part_commands, 'holds': commands.part_holds, 'load': part_load,
         'moves': part_moves, 'update': part_update, 'outside': part_outside, 'repairs': part_repairs}


def main(names):
    house = House(records='repairs' in names)
    house.open([automation(number) for number in range(1, len(CHANGES) + 1)] + commands.AUTOMATIONS, commands.SCRIPTS)
    try:
        for name in names:
            house.new_log(('',))  # what the part before has left there
            print(f'=== {name}: {PARTS[name].__doc__.splitlines()[0]}', flush=True)
            PARTS[name](house)
    finally:
        house.ha.stop()
        house.broker.stop()
    report = house.report
    print(f'\n{report.passed} checks passed, {len(report.failed)} failed')
    for name in report.failed:
        print(f'  failed: {name}')
    return 1 if report.failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:] or list(PARTS)))
