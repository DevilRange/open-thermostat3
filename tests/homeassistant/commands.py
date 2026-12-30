"""Commands as Home Assistant really sends them, and boost, away and vacation (F09)."""
import json
import time
from datetime import datetime

from house import AVAILABILITY, STATE, settle
from lab import wait_until

MAC = '0A1B2C3D4E60'
WATCH_S = 6.5  # longer than the period of the state message, so a value that jumps back is seen
SCRIPTS = {
    'warm': {'alias': 'Warm', 'fields': {'degrees': {}}, 'sequence': [
        {'action': 'climate.set_temperature', 'target': {'entity_id': 'climate.diyless_thermostat_3_central_heating'}, 'data': {'temperature': '{{ degrees }}'}}]},
    'limit': {'alias': 'Limit', 'fields': {'value': {}}, 'sequence': [
        {'action': 'mqtt.publish', 'data': {'topic': f'diyless_thermostat_{MAC}/cmnd/things/thermostat/properties/chmax', 'payload': '{{ value }}'}}]},
}
AUTOMATIONS = [
    {'id': 'evening', 'alias': 'Evening', 'triggers': [{'trigger': 'event', 'event_type': 'test_evening'}],
     'actions': [{'action': 'climate.set_preset_mode', 'target': {'entity_id': 'climate.diyless_thermostat_3_central_heating'}, 'data': {'preset_mode': 'boost'}}]},
    {'id': 'night', 'alias': 'Night', 'triggers': [{'trigger': 'event', 'event_type': 'test_night'}],
     'actions': [{'action': 'climate.set_temperature', 'target': {'entity_id': 'climate.diyless_thermostat_3_central_heating'}, 'data': {'temperature': 18.5, 'hvac_mode': 'heat'}}]},
]
HEATING, MANUAL, WATER = (f'climate.diyless_thermostat_3_{name}' for name in ('central_heating', 'heating_manual_mode', 'domestic_hot_water'))
SCHEDULE, BOOST = 'switch.diyless_thermostat_3_schedule_switch', 'switch.diyless_thermostat_3_boost'


def look(state, attribute):
    return state['state'] if attribute == 'state' else state['attributes'].get(attribute)


class Trial:
    """Sends one command and watches the broker, the thermostat and Home Assistant."""

    def __init__(self, house, unit):
        self.house, self.unit = house, unit
        self.log = []

    def __call__(self, name, act, entity, attribute, expected, sent, watch=WATCH_S, within=1.0):
        """`sent`: the messages that should go to the broker, (end of the topic, bytes). `within`: seconds until it has to be shown."""
        house = self.house
        before = look(house.ha.state(entity), attribute)
        start = time.monotonic()
        error = act()
        done = wait_until(lambda: look(house.ha.state(entity), attribute) == expected, within + 2, 0.02)
        delay = time.monotonic() - start
        time.sleep(watch)
        values = [before]
        for when, changed, _, new in list(house.ha.changes):
            if when >= start and changed == entity and new and look(new, attribute) != values[-1]:
                values.append(look(new, attribute))
        messages = [(topic.rsplit('/', 1)[1], data) for _, topic, data, _ in house.ear.since(start, '/cmnd/')]
        orders = [text for when, text in self.unit.orders if when >= start]
        wanted = [before] if before == expected else [before, expected]
        good = done and messages == sent and values == wanted and delay < within
        house.report.check(f'{name}: sent {messages}, {entity.split("_3_")[-1]} {attribute} {before} -> {values[-1]} in {delay:.2f} s', good,
                           f'expected {expected} by {sent}; error {error}; seen {values}; {orders}; {house.last(self.unit, STATE)}')

    def refused(self, name, act, watch=1.0):
        """Home Assistant itself refuses, and nothing is sent."""
        start = time.monotonic()
        error = act()
        time.sleep(watch)
        messages = [(topic.rsplit('/', 1)[1], data) for _, topic, data, _ in self.house.ear.since(start, '/cmnd/')]
        self.house.report.check(f'{name}: refused by Home Assistant', error is not None and not messages, f'{error}, {messages}')


def part_commands(house):
    """Every command of the interface, of a script and of an automation."""
    ha, report = house.ha, house.report
    unit = house.thermostat(MAC, settings={'chLimit': 56})
    report.check('the thermostat shows up', house.wait_for_life(unit))
    settle(2)
    trial = Trial(house, unit)

    def warm(value, entity=HEATING, **more):
        return lambda: ha.call('climate.set_temperature', entity, temperature=value, **more)

    def mode(value, entity=HEATING):
        return lambda: ha.call('climate.set_hvac_mode', entity, hvac_mode=value)

    for value, text in ((21.5, b'21.5'), (22, b'22.0'), (21.3, b'21.3'), (20.1, b'20.1'), (5, b'5.0'), (30, b'30.0'), (20.55, b'20.55'), (21, b'21.0')):
        shown = 20.6 if value == 20.55 else value
        trial(f'target {value}', warm(value), HEATING, 'temperature', shown, [('targetTemperature', text)], WATCH_S if value in (21.5, 21) else 1.0)
    for value in (4.5, 30.5, 99):
        trial.refused(f'target {value}', warm(value))
    trial('off', mode('off'), HEATING, 'state', 'off', [('mode', b'off')])
    trial('target while it is off', warm(19.5), HEATING, 'temperature', 19.5, [('targetTemperature', b'19.5')], 1.0)
    trial('the mode stays off', lambda: None, HEATING, 'state', 'off', [], 1.0)
    trial('target together with a mode', warm(20.5, hvac_mode='heat'), HEATING, 'state', 'heat', [('mode', b'heat'), ('targetTemperature', b'20.5')], 1.0)
    trial('that target', lambda: None, HEATING, 'temperature', 20.5, [], 1.0)
    trial('turn_off', lambda: ha.call('climate.turn_off', HEATING), HEATING, 'state', 'off', [('mode', b'off')], 1.0)
    trial('turn_on', lambda: ha.call('climate.turn_on', HEATING), HEATING, 'state', 'heat', [('mode', b'heat')], 1.0)
    trial('toggle', lambda: ha.call('climate.toggle', HEATING), HEATING, 'state', 'off', [('mode', b'off')], 1.0)
    trial('heat', mode('heat'), HEATING, 'state', 'heat', [('mode', b'heat')], 1.0)
    trial.refused('cool without a boiler that cools', mode('cool'))
    unit.live(cooling_supported=True)
    settle(2)
    trial('cool with a boiler that cools', mode('cool'), HEATING, 'state', 'cool', [('mode', b'cool')], 1.0)
    trial('heat again', mode('heat'), HEATING, 'state', 'heat', [('mode', b'heat')], 1.0)

    trial('manual target', warm(45, MANUAL), MANUAL, 'temperature', 45, [('targetTemperature_manual', b'45.0')])
    trial('manual on', mode('heat', MANUAL), MANUAL, 'state', 'heat', [('mode_manual', b'heat')])
    trial('the room heating is then off', lambda: None, HEATING, 'state', 'off', [], 1.0)
    trial('manual off', mode('off', MANUAL), MANUAL, 'state', 'off', [('mode_manual', b'off')], 1.0)
    trial('heat after manual', mode('heat'), HEATING, 'state', 'heat', [('mode', b'heat')], 1.0)
    trial.refused('manual above CH max', warm(57, MANUAL))
    trial('hot water target', warm(55, WATER), WATER, 'temperature', 55, [('DHWSetpoint', b'55.0')])
    trial('hot water off', mode('off', WATER), WATER, 'state', 'off', [('DHWMode', b'off')], 1.0)
    trial('hot water on', mode('heat', WATER), WATER, 'state', 'heat', [('DHWMode', b'heat')], 1.0)

    for action, shown in (('turn_on', 'on'), ('turn_off', 'off'), ('toggle', 'on'), ('toggle', 'off')):
        trial(f'schedule {action}', lambda action=action: ha.call(f'switch.{action}', SCHEDULE), SCHEDULE, 'state', shown,
              [('schedule', b'{"skd_en": ' + (b'true' if shown == 'on' else b'false') + b' }')], 1.0)
    for name, kind in (('turn_screen_on', 'btnDisplayOn'), ('dim_screen', 'btnDisplayDimOn'), ('turn_screen_off', 'btnDisplayOff')):
        start = time.monotonic()
        error = ha.call('button.press', f'button.diyless_thermostat_3_{name}')
        settle(0.6)
        got = [(topic.rsplit('/', 1)[1], data) for _, topic, data, _ in house.ear.since(start, '/cmnd/')]
        orders = [text.split()[1] for when, text in unit.orders if when >= start]
        wish = {'btnDisplayOn': '6', 'btnDisplayDimOn': '7', 'btnDisplayOff': '8'}[kind]
        report.check(f'button {name}: sent {got}', got == [(kind, b'PRESS')] and orders == [wish] and error is None, f'{orders} {error}')

    trial('script with a template, 21.7', lambda: ha.call('script.warm', degrees=21.7), HEATING, 'temperature', 21.7, [('targetTemperature', b'21.7')], 1.0)
    trial('script with a text, "22"', lambda: ha.call('script.warm', degrees='22'), HEATING, 'temperature', 22, [('targetTemperature', b'22.0')], 1.0)
    trial('automation with target and mode', lambda: ha.http('POST', '/api/events/test_night', json={}) and None, HEATING, 'temperature', 18.5,
          [('mode', b'heat'), ('targetTemperature', b'18.5')])
    top = 'climate.diyless_thermostat_3_heating_manual_mode'
    trial('script publishes CH max 60', lambda: ha.call('script.limit', value=60), top, 'max_temp', 60, [('chmax', b'60')], 1.0)
    trial('script publishes CH max 52.5', lambda: ha.call('script.limit', value=52.5), top, 'max_temp', 52.5, [('chmax', b'52.5')], 1.0)

    def publish(name, payload):
        return lambda: ha.call('mqtt.publish', topic=f'diyless_thermostat_{MAC}/cmnd/things/thermostat/properties/{name}', payload=payload)

    # What templates give when their entity has no value, and other texts that are none of ours: nothing may change.
    for payload in ('None', 'unknown', 'unavailable', '', 'nan', '21,5', 'null'):
        settings = house.last(unit, STATE)['targetTemperature']
        trial(f'target {payload!r}', publish('targetTemperature', payload), HEATING, 'temperature', settings, [('targetTemperature', payload.encode())], 1.0)
    trial('CH max None', publish('chmax', 'None'), top, 'max_temp', 52.5, [('chmax', b'None')], 1.0)
    trial('target 99 is limited', publish('targetTemperature', '99'), HEATING, 'temperature', 30, [('targetTemperature', b'99')], 1.0)
    trial('target back', warm(21), HEATING, 'temperature', 21, [('targetTemperature', b'21.0')], 1.0)

    # A room temperature from another sensor of the house, as an automation sends it.
    trial('room source MQTT', publish('tempSource', '1'), 'binary_sensor.diyless_thermostat_3_mqtt_sensor_connection_state', 'state', 'unavailable', [('tempSource', b'1')], 1.0)
    unit.live(src_pushed_room={'selected': True, 'connected': True, 'temp': 19.8, 'seen': 0})
    trial('room temperature 19.8', publish('temperature', '19.8'), HEATING, 'current_temperature', 19.8, [('temperature', b'19.8')], WATCH_S, 6)  # no setting, so with the next regular message
    start = time.monotonic()
    ha.call('climate.set_temperature', HEATING, temperature=20.5)
    ha.call('climate.set_temperature', HEATING, temperature=20.0)
    ha.call('climate.set_temperature', HEATING, temperature=19.5)
    settle(WATCH_S)
    values = [look(new, 'temperature') for when, changed, _, new in list(ha.changes) if when >= start and changed == HEATING]
    report.check('three targets in a row: the last one stays', values and values[-1] == 19.5 and values == sorted(values, reverse=True), values)
    house.check_log('commands')
    unit.end()


def part_holds(house):
    """Boost, away and vacation from the climate, the switch and the command `hold`."""
    ha, report, mac = house.ha, house.report, MAC
    unit = house.thermostat(mac)
    report.check('the thermostat shows up', house.wait_for_life(unit))
    settle(2)
    trial = Trial(house, unit)
    base = f'diyless_thermostat_{mac}/cmnd/things/thermostat/properties/'

    def preset(value):
        return lambda: ha.call('climate.set_preset_mode', HEATING, preset_mode=value)

    def hold(**values):
        return lambda: ha.call('mqtt.publish', topic=base + 'hold', payload=json.dumps(values, separators=(',', ':')))

    def still(name, entity, attribute, expected):
        trial(name, lambda: None, entity, attribute, expected, [], 0.3)

    def end_of_hold():
        return ha.state(HEATING)['attributes'].get('hold_end')

    trial('preset boost', preset('boost'), HEATING, 'preset_mode', 'boost', [('preset', b'boost')])
    still('the switch follows', BOOST, 'state', 'on')
    still('the target is 2 K more', HEATING, 'temperature', 23)
    still('attribute with the temperature', HEATING, 'hold_temperature', 23)
    end = end_of_hold()
    report.note(f'attribute hold_end during a boost: {end!r}')
    settle(1.2)
    trial('preset boost once more changes nothing', preset('boost'), HEATING, 'preset_mode', 'boost', [('preset', b'boost')], 1.0)
    report.check('nor its end', end_of_hold() == end and end is not None, f'{end} {end_of_hold()}')
    trial('preset none', preset('none'), HEATING, 'preset_mode', 'none', [('preset', b'none')])
    still('the switch follows', BOOST, 'state', 'off')
    still('the old target is back', HEATING, 'temperature', 21)
    report.check('no attributes with values without a hold', [ha.state(HEATING)['attributes'].get(name) for name in ('hold_temperature', 'hold_end')] == [None, None],
                 ha.state(HEATING)['attributes'])

    trial('switch on', lambda: ha.call('switch.turn_on', BOOST), BOOST, 'state', 'on', [('boost', b'on')])
    still('the preset follows', HEATING, 'preset_mode', 'boost')
    trial('switch off', lambda: ha.call('switch.turn_off', BOOST), BOOST, 'state', 'off', [('boost', b'off')])
    still('the preset follows', HEATING, 'preset_mode', 'none')
    trial('switch toggled', lambda: ha.call('switch.toggle', BOOST), BOOST, 'state', 'on', [('boost', b'on')], 1.0)
    trial('toggled again', lambda: ha.call('switch.toggle', BOOST), BOOST, 'state', 'off', [('boost', b'off')], 1.0)

    for name, degrees in (('away', 16), ('vacation', 10)):
        trial(f'preset {name}', preset(name), HEATING, 'preset_mode', name, [('preset', name.encode())], 1.0)
        still(f'target of {name}', HEATING, 'temperature', degrees)
        still('the switch Boost stays off', BOOST, 'state', 'off')
        report.check(f'{name} has no end', end_of_hold() is None, end_of_hold())
        trial(f'switch off during {name} does not end it', lambda: ha.call('switch.turn_off', BOOST), HEATING, 'preset_mode', name, [('boost', b'off')], 1.0)
        trial('none', preset('none'), HEATING, 'temperature', 21, [('preset', b'none')], 1.0)
    trial.refused('preset sleep', preset('sleep'))

    trial('automation with preset boost', lambda: ha.http('POST', '/api/events/test_evening', json={}) and None, HEATING, 'preset_mode', 'boost', [('preset', b'boost')], 1.0)
    trial('a new target ends it', lambda: ha.call('climate.set_temperature', HEATING, temperature=20.5), HEATING, 'preset_mode', 'none', [('targetTemperature', b'20.5')], WATCH_S, 1.5)  # the hold looks once a second
    still('and stays', HEATING, 'temperature', 20.5)
    trial('hold with own values', hold(mode='boost', temp=23, minutes=45), HEATING, 'temperature', 23, [('hold', b'{"mode":"boost","temp":23,"minutes":45}')])
    still('preset', HEATING, 'preset_mode', 'boost')
    left = datetime.fromisoformat(end_of_hold()).timestamp() - time.time()
    report.check('attribute hold_end is a time with its zone, 45 minutes from now', abs(left - 45 * 60) < 15, f'{end_of_hold()} {left}')
    unit.ask(f'skip {44 * 60}')
    settle(1)
    still('after 44 minutes', HEATING, 'preset_mode', 'boost')
    start = time.monotonic()
    unit.ask('skip 61')
    gone = wait_until(lambda: ha.state(HEATING)['attributes']['preset_mode'] == 'none', 5)
    report.check(f'it ends by itself, seen after {time.monotonic() - start:.2f} s', gone and ha.state(HEATING)['attributes']['temperature'] == 20.5 and ha.state(BOOST)['state'] == 'off')
    trial('hold off when nothing runs', hold(mode='off'), HEATING, 'preset_mode', 'none', [('hold', b'{"mode":"off"}')], 1.0)
    for payload in ('{"mode":"boost","temp":"warm"}', '{"mode":', 'boost', '', '{"mode":"boost","temp":null,"minutes":"None"}'):
        trial(f'hold {payload!r} changes nothing', lambda payload=payload: ha.call('mqtt.publish', topic=base + 'hold', payload=payload), HEATING, 'preset_mode', 'none', [('hold', payload.encode())], 0.6)

    # A point of the schedule during a boost.
    now = int(time.strftime('%H', time.gmtime())) * 60 + int(time.strftime('%M', time.gmtime()))
    unit.ask(f'skip {((24 * 60) - now + 12 * 60) * 60 - (105 * 60)}')  # to about noon; 105 minutes were skipped already
    days = ('mo', 'tu', 'we', 'th', 'fr', 'sa', 'su')
    plan = {day: [{'t': '00:00', 'v': 19}] + [{'t': f'{hour:02}:30', 'v': 18} for hour in range(1, 24)] for day in days}
    unit.settings(schedule=json.dumps(plan), scheduleEn=True)
    settle(3)
    before = ha.state(HEATING)['attributes']['temperature']
    trial('boost with a schedule', preset('boost'), HEATING, 'preset_mode', 'boost', [('preset', b'boost')], 1.0)
    unit.ask('skip 3660')
    settle(3)
    after = ha.state(HEATING)['attributes']
    report.check('after its end the value of the schedule counts', after['preset_mode'] == 'none' and after['temperature'] == 18, f'before {before}, after {after}')
    unit.settings(scheduleEn=False)
    ha.call('climate.set_temperature', HEATING, temperature=20.5)
    settle(1)

    # Messages that the broker keeps must never start a hold.
    for name, payload in (('preset', 'boost'), ('boost', 'on'), ('hold', '{"mode":"boost","temp":25,"minutes":60}')):
        ha.call('mqtt.publish', topic=base + name, payload=payload, retain=True)
        started = wait_until(lambda: ha.state(HEATING)['attributes']['preset_mode'] == 'boost', 2)
        report.note(f'{name} sent with the flag "retain" while connected: {"starts, as it is new" if started else "ignored"}')
        ha.call('climate.set_preset_mode', HEATING, preset_mode='none')
        settle(1)
        for how in ('vanish', 'leave'):
            getattr(unit, how)()
            unit.ask('lost')
            settle(0.5)
            unit.connect()
            house.wait_for_life(unit)
            settle(1.5)
            state = ha.state(HEATING)['attributes']
            report.check(f'a kept {name} does not start a boost after a new connection ({how})', state['preset_mode'] == 'none' and state['temperature'] == 20.5, state)
        unit.vanish()
        unit.ask('restart')
        unit.connect()
        house.wait_for_life(unit)
        settle(1.5)
        report.check(f'nor after a restart of the thermostat ({name})', ha.state(HEATING)['attributes']['preset_mode'] == 'none')
        house.ear.send(base + name, '', retain=True)
        settle(0.5)

    # Restarts during a boost.
    preset('boost')()
    settle(1)
    end = end_of_hold()
    ha.restart()
    house.wait_for_life(unit)
    settle(1)
    shown = wait_until(lambda: ha.state(HEATING)['attributes'].get('preset_mode') == 'boost', 8)
    report.check('Home Assistant restarted during a boost: it shows the boost with its end', shown and end_of_hold() == end and ha.state(BOOST)['state'] == 'on',
                 f'{ha.state(HEATING)} {end}')
    unit.vanish()
    unit.ask('restart')
    unit.connect()
    house.wait_for_life(unit)
    settle(1)
    report.check('thermostat restarted during a boost: it goes on', ha.state(HEATING)['attributes']['preset_mode'] == 'boost' and end_of_hold() == end, f'{end} {end_of_hold()}')
    trial('none after the restarts', preset('none'), HEATING, 'temperature', 20.5, [('preset', b'none')], 1.0)
    unit.settings(chMode='cool')
    settle(1)
    trial('mode cool: a boost is refused', preset('boost'), HEATING, 'preset_mode', 'none', [('preset', b'boost')])
    house.check_log('holds')
    unit.settings(boostDelta=2)
    report.check('the availability is kept by the broker', any(m[3] for m in house.ear.since(0, AVAILABILITY)))
    unit.end()
