"""The whole unit against a real Home Assistant: the device image in the emulator with a living boiler, the real client, the real main loop. Every
entity is compared with what boiler, sensors and settings really have, and with the unit's own page, never with our own messages; every command has to
change what the boiler is ordered to do. Started by whole_unit.sh in a box without a network. lab.py and house.py are shared with run.py."""
import sys
import time

import failures
import features
from house import House, wait_until
from living_boiler import COOL, HEAT, HOT_WATER
from real_unit import CH_MAX, FILTER_S, FIXED, FLOOR, KP, NOT_IN_THE_EMULATOR, PATIENCE, SECOND_ROOM, Unit, climates, compare, fits, nearly, obeys, truth_of_boiler, truth_of_the_rest, web_check


def check_values(house, unit):
    """Every entity, first with the room temperature from another sensor of the house, then with the wired one; faults; a boiler that is gone."""
    report, boiler = house.report, unit.boiler
    others = compare(house, unit, 'room temperature by MQTT', lambda: {**truth_of_boiler(unit), **truth_of_the_rest(unit, 'mqtt')}, 90)
    unit.connect_builtin(22.5)
    compare(house, unit, 'the built-in sensor measures 22.5 beside it', lambda: {**truth_of_boiler(unit), **truth_of_the_rest(unit, 'mqtt')}, 60)
    page = web_check.state('/system-status').get('SensorInt')
    report.check('the page shows it too', fits(page, nearly(22.5, 0.06)), page)
    climates(house, unit, {'heat': ('heat', unit.target, unit.room, 'heating'), 'manual': ('off', 50, 41.3, 'heating'), 'dhw': ('heat', 60, 48.5, 'idle')}, 'heating')
    unit.disconnect_builtin()
    compare(house, unit, 'the built-in sensor does not answer any more', lambda: {**truth_of_boiler(unit), **truth_of_the_rest(unit, 'mqtt')}, 120)
    failures.check_page(house, unit, 'heating')
    boiler.taps, boiler.fault, boiler.diagnostic = True, True, True
    boiler.now.update(flow=52.75, hot_water=39.5, back=44.25, hot_water_2=38.75, pressure=0.8125, modulation=64.0, exhaust=95, fault_flags=0b00111101, fault_code=214, outside=-6.25, light=48)
    compare(house, unit, 'tap open, faults, other numbers', lambda: {**truth_of_boiler(unit), **truth_of_the_rest(unit, 'mqtt')}, 90)
    failures.check_page(house, unit, 'tap open, faults')
    boiler.taps, boiler.fault, boiler.diagnostic, boiler.now['fault_flags'], boiler.now['fault_code'] = False, False, False, 0, 0
    boiler.now.update(flow=41.3125)
    unit.publish('tempSource', 'External')
    unit.room_now = boiler.now['wired'] = SECOND_ROOM
    others_wired = compare(house, unit, 'room temperature from the wired sensor', lambda: {**truth_of_boiler(unit), **truth_of_the_rest(unit, 'wired')}, 150)
    boiler.is_silent = True
    compare(house, unit, 'the boiler does not answer', lambda: truth_of_boiler(unit), 120)
    boiler.is_silent = False
    compare(house, unit, 'the boiler answers again', lambda: truth_of_boiler(unit), 120)
    unit.publish('tempSource', 'MQTT')
    unit.room_now = unit.room
    wanted = FLOOR + KP * (unit.target - unit.room)
    settled = wait_until(lambda: boiler.order(HEAT) and abs(boiler.flow_order - wanted) <= 1, FILTER_S)
    report.check('room temperature by MQTT again: the order fits after the filter', settled, f'{boiler.flow_order}, wanted {wanted}')
    report.note('without a value to compare with:')
    for key in sorted(set(others) & set(others_wired)):
        if key in FIXED:
            report.check(f'  {key} is {FIXED[key]!r}', others[key] == FIXED[key], others[key])
            continue
        why = next((text for start, text in NOT_IN_THE_EMULATOR.items() if key.startswith(start)), None)
        report.check(f'  {key} is {others[key]!r}, not tested: {why or "no reason known"}', why and others[key] in ('unknown', 'unavailable', 'off'))


def check_commands(house, unit):
    """Every command has to reach the boiler."""
    ha, boiler = house.ha, unit.boiler
    heating, manual, water = (unit.entity(f'diyless_{prefix}_{{}}') for prefix in ('heat', 'manual', 'dhw'))
    boost = unit.entity('diyless_boost_{}')

    def orders(value, by=1.0):
        return lambda: boiler.order(HEAT) and abs(boiler.flow_order - value) <= by

    def rests():
        return not boiler.order(HEAT)

    def warm(target, preset='none', state='heat'):
        """What the heating and the switch Boost have to show."""
        return {heating: {'state': state, 'temperature': float(target), 'preset_mode': preset}, boost: {'state': 'on' if preset == 'boost' else 'off'}}

    def try_it(name, act, condition, shows=None):
        obeys(house, unit, name, act, condition, shows)

    # The target is 20.5 since the start, so the first one has to be another.
    try_it('target 20.4', lambda: ha.call('climate.set_temperature', heating, temperature=20.4), orders(FLOOR + KP * 0.4), warm(20.4))
    try_it('target 18, the room is warmer', lambda: ha.call('climate.set_temperature', heating, temperature=18), rests, warm(18))
    try_it('target 20.2', lambda: ha.call('climate.set_temperature', heating, temperature=20.2), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('mode off', lambda: ha.call('climate.set_hvac_mode', heating, hvac_mode='off'), rests, warm(20.2, state='off'))
    try_it('mode heat', lambda: ha.call('climate.set_hvac_mode', heating, hvac_mode='heat'), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('preset boost, 2 K more', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='boost'), orders(CH_MAX), warm(22.2, 'boost'))
    try_it('preset none', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='none'), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('switch Boost on', lambda: ha.call('switch.turn_on', boost), orders(CH_MAX), warm(22.2, 'boost'))
    try_it('switch Boost off', lambda: ha.call('switch.turn_off', boost), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('preset away, 16 degrees', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='away'), rests, warm(16, 'away'))
    try_it('back from away', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='none'), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('preset vacation', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='vacation'), rests, warm(10, 'vacation'))
    try_it('back from vacation', lambda: ha.call('climate.set_preset_mode', heating, preset_mode='none'), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('command hold: boost to 20.6 for 45 minutes', lambda: unit.publish('hold', '{"mode":"boost","temp":20.6,"minutes":45}'), orders(FLOOR + KP * 0.6), warm(20.6, 'boost'))
    try_it('command hold: off', lambda: unit.publish('hold', '{"mode":"off"}'), orders(FLOOR + KP * 0.2), warm(20.2))
    try_it('floor 45', lambda: unit.publish('config', '{"pidFloor":45}'), orders(45 + KP * 0.2))
    try_it('CH max 46', lambda: unit.publish('chmax', 46), orders(46, 0.1))
    try_it('CH max 56', lambda: unit.publish('chmax', CH_MAX), orders(45 + KP * 0.2))
    try_it('floor 37, integral 37', lambda: unit.publish('config', '{"pidFloor":37,"pidIntegral":37}'), orders(FLOOR + KP * 0.2))
    try_it('manual mode, 44 degrees', lambda: ha.call('climate.set_temperature', manual, temperature=44, hvac_mode='heat'), orders(44, 0.1),
           {manual: {'state': 'heat', 'temperature': 44.0}, heating: {'state': 'off'}})
    try_it('manual mode off', lambda: ha.call('climate.set_hvac_mode', manual, hvac_mode='off'), rests, {manual: {'state': 'off'}, heating: {'state': 'off'}})
    try_it('heating by the room again', lambda: ha.call('climate.set_hvac_mode', heating, hvac_mode='heat'), orders(FLOOR + KP * 0.2), {**warm(20.2), manual: {'state': 'off'}})
    try_it('hot water 52', lambda: ha.call('climate.set_temperature', water, temperature=52), lambda: boiler.hot_water_order == 52, {water: {'state': 'heat', 'temperature': 52.0}})
    try_it('hot water off', lambda: ha.call('climate.set_hvac_mode', water, hvac_mode='off'), lambda: not boiler.order(HOT_WATER), {water: {'state': 'off'}})
    try_it('hot water on', lambda: ha.call('climate.set_hvac_mode', water, hvac_mode='heat'), lambda: boiler.order(HOT_WATER), {water: {'state': 'heat', 'temperature': 52.0}})
    unit.room = unit.room_now = 21.0
    try_it('another sensor of the house says 21', lambda: unit.publish('temperature', unit.room), rests, {heating: {'current_temperature': 21.0}})
    house.report.check('cooling was never asked for', not any(word >> 16 & 0xFF == 0 and word >> 8 & COOL for _, word in boiler.words))


PARTS = ('', 'schedule', 'exhaust', 'burner', 'pushes')


def main(part='', minutes=0):
    if part not in PARTS or (part == 'pushes') != (minutes > 0):
        print('usage: whole_unit.sh [schedule | exhaust | burner | pushes MINUTES]')
        return 2
    house = House()
    house.open()
    unit = None
    try:
        unit = Unit(house)
        unit.connect()
        house.report.check('the thermostat shows up', house.wait_for_life(unit, 60 * PATIENCE))
        house.check_log('until the thermostat shows up')
        failures.check_announcements(house, unit)
        unit.target = 20.5
        if part == 'burner':
            unit.boiler.now['flow'] = features.TOO_HOT  # no flame before those that it counts
        unit.publish('tempSource', 'MQTT')
        house.ha.call('climate.set_temperature', unit.entity('diyless_heat_{}'), temperature=unit.target, hvac_mode='heat')
        unit.push_every_s = 3
        if part == 'pushes':
            failures.check_pushes(house, unit, minutes)
        if part in ('schedule', 'burner'):
            house.report.check('the unit asks the time server', unit.start_clock())
            wait_until(lambda: unit.boiler.order(HEAT), 60 * PATIENCE)
            house.ha.call('climate.set_temperature', unit.entity('diyless_heat_{}'), temperature=20.2)
            {'schedule': failures.check_schedule, 'burner': features.check_burner_protection}[part](house, unit)
        if part == 'exhaust':
            features.check_exhaust(house, unit)
        if part:
            return 1 if house.report.failed else 0
        check_values(house, unit)
        start, before = time.monotonic(), unit.pushed
        check_commands(house, unit)
        failures.check_late(house, unit, 'commands', start, before)
        house.check_log('values and commands')
        print('=== the short core is done, now what goes wrong in a house', flush=True)
        failures.check_failures(house, unit)
        house.check_log('failures')
    finally:
        report = house.report
        print(f'\n{report.passed} checks passed, {len(report.failed)} failed')
        for name in report.failed:
            print(f'  failed: {name}')
        sys.stdout.flush()
        house.ha.stop()
        house.broker.stop()
        if unit:
            unit.cut_power()
    return 1 if report.failed else 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:2], *map(float, sys.argv[2:])))
