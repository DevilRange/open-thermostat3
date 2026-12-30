"""Whether Home Assistant asks the user something after the change of firmware, when it has recorded statistics before: repairs, statistics, notifications."""
import json
import sqlite3
import time

from house import OWN, STATE, settle
from lab import WORK, wait_until

MAC, CONTROL = '0A1B2C3D4E80', 'control_with_statistics'
PERIOD_S, AFTER_S = 300, 25  # Home Assistant makes statistics every 5 minutes, 10 s after the full ones


def wait_for_statistics():
    """Until the ones of now are made."""
    settle(PERIOD_S - time.time() % PERIOD_S + AFTER_S)


def recorded():
    """The entities with statistics. The interface does not tell: its list also has those that could have some."""
    with sqlite3.connect(f'file:{WORK}/config/home-assistant_v2.db?mode=ro', uri=True) as base:
        return {row[0] for row in base.execute('SELECT m.statistic_id FROM statistics_meta m JOIN statistics_short_term s ON s.metadata_id = m.id')}


def problems(house, usual=()):
    """Everything that Home Assistant would show to the user, without the usual repairs."""
    ha = house.ha
    ha.ws(type='recorder/update_statistics_issues')  # by itself once an hour
    settle(1)
    issues = [(row['domain'], row['issue_id'], row['translation_placeholders']) for row in ha.ws(type='repairs/list_issues')['issues'] if row['issue_id'] not in usual]
    return {'repairs': issues, 'statistics': ha.ws(type='recorder/validate_statistics'), 'notifications': ha.ws(type='persistent_notification/get')}


def control(house, value, state_class=True):
    """A sensor with numbers. Without its class later there has to be a repair, otherwise this test could not see one."""
    told = {'name': 'Control', 'unique_id': CONTROL, 'state_topic': 'control/state', **({'state_class': 'measurement'} if state_class else {})}
    house.ear.send(f'homeassistant/sensor/{CONTROL}/config', json.dumps(told), retain=True)
    settle(1)
    house.ear.send('control/state', str(value), retain=True)


def part_repairs(house):
    """No question to the user after the change, although statistics were recorded before (about 16 minutes)."""
    ha, report = house.ha, house.report
    assert isinstance(ha.ws(type='recorder/list_statistic_ids'), list), 'Home Assistant does not record'
    texts = ha.ws(type='frontend/get_translations', language='en', category='issues', integration=['sensor'])['resources']
    usual = [issue for _, issue, _ in problems(house)['repairs']]
    report.note(f'repairs that have nothing to do with the thermostat, there before it: {usual}')
    control(house, 20)
    for number, (who, original) in enumerate((('original', True), ('ours', False), ('original again', True))):
        unit = house.thermostat(MAC, original)
        house.wait_for_life(unit)
        flags = ha.entities()[f'diyless_{MAC}_otFaultFlags']['entity_id']

        def shown(name, seconds=11, **live):
            unit.live(**live)
            settle(seconds)
            state = ha.state(flags)
            extra = {key: value for key, value in state['attributes'].items() if key in ('state_class',)}
            report.note(f'{who}, {name}: FaultFlags {house.last(unit, STATE)["FaultFlags"]!r}, shown {state["state"]!r} {extra}')
            return state['state']

        first = shown('without a fault')
        report.check(f'{who}: without a fault the fault flags are unknown', first == 'unknown', first)
        with_fault = shown('with a fault', fault=True, fault_flags=5, oem_fault=17)
        if not original:
            report.check('ours: the text of the fault is shown', with_fault == 'service required, low water pressure', with_fault)
        shown('boiler lost', boiler_lost=True)
        shown('boiler back with the fault', boiler_lost=False)
        shown('the fault is gone', fault=False, fault_flags=0, oem_fault=0)
        shown('and comes again', fault=True)
        shown('and comes again with flags', fault_flags=5)
        shown('and is gone again', fault=False, fault_flags=0)  # with a fault at the way back, the original's entity is dead until Home Assistant starts again
        wait_for_statistics()
        found, known = problems(house, usual), recorded()
        report.note(f'{who}: {len(known)} entities have statistics, the fault flags {"too" if flags in known else "do not"}')
        report.check(f'{who}: statistics are made', len(known) > 15 and 'sensor.control' in known, known)
        report.check(f'{who}: no repair, no problem with statistics, no notification', found == {'repairs': [], 'statistics': {}, 'notifications': []}, found)
        lines = [line for line in house.new_log(('mqtt', 'diyless', 'template', 'recorder', 'statistic', 'sensor.')) if original is False or 'fault_flags' not in line]
        report.check(f'{who}: no warning in the log', not lines, lines)
        unit.end()
        if number == 0:
            for text in OWN:
                assert text.format(MAC) not in ha.entities()
    control(house, 21, state_class=False)
    settle(2)
    found = wait_until(lambda: problems(house, usual)['repairs'], 10)
    report.check('the control sensor without its class: there is a repair', found and found[0][1] == 'state_class_removed_sensor.control', problems(house, usual))
    report.note(f'its text: {[text for key, text in texts.items() if "state_class_removed" in key]}')
