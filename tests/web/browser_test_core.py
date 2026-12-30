"""Part of browser_test.py: what the page does by rules that core/ has too. The numbers of core/ are read from its source, not written here a second time."""
import re
from pathlib import Path

from browser_test_pages import MESSAGES, open_page, sent, wait_for

CORE = Path(__file__).resolve().parents[2] / 'core' / 'src'
NUMBER = r'-?[\d.]+F?|kLowest|kHighest|(?:as_float\()?Burner::\w+\)?'
SETTINGS_PAGES = ('/heating', '/sensor', '/connect', '/system', '/algo')
LEVELS = "import(document.querySelector('script[type=module]').src.replace('pages/heating.js', 'texts-burner.js')).then(texts => texts.BURNER.levels.map(level => level[0]))"
LIMITS = "Object.fromEntries([...document.querySelectorAll('input[type=number][id^=field-]')].map(field => [field.id.slice(6), [field.min, field.max].map(limit => (limit === '' ? null : Number(limit)))]))"


def number_of(text, constants):
    if 'Burner::' in text:
        return constants[text.split('::')[1].rstrip(')')]
    return {'kLowest': float('-inf'), 'kHighest': float('inf')}.get(text) if text.startswith('k') else float(text.rstrip('F'))


def limits_of_core():
    """name in /save-config -> (lowest, highest), and the names whose setting core/ refuses outside of them."""
    checks, config = [(CORE / name).read_text() for name in ('settings_checks.cpp', 'settings_config.cpp')]
    settings = (CORE.parent / 'include/ot3/control_settings.h').read_text()
    constants = {name: float(number) for name, number in re.findall(r'constexpr [\w:]+ (k\w+) = ([\d.]+)F?;', settings)}
    ranges = {setting: (0 if or_zero else number_of(low, constants), number_of(high, constants))
              for setting, low, high, or_zero in re.findall(rf'RangeOf\{{Id::(\w+),\s*\{{({NUMBER}),\s*({NUMBER})(, true)?\}}\}}', checks)}
    steps, steps_per_k = (float(re.search(rf'{name} = ([\d.]+)', text)[1]) for name, text in (('kMostOffsetSteps', checks), ('kOffsetStepsPerK', config)))
    fields = re.findall(r'Field\{"(\w+)", Id::(\w+)(?:, Rule::(\w+))?\}', config)
    limits = {name: ranges[setting] for name, setting, _ in fields if setting in ranges}
    limits.update({name: (-steps / steps_per_k, steps / steps_per_k) for name, _, rule in fields if rule == 'SensorOffset'})
    return limits, {name for name, _, rule in fields if rule in ('Range', 'RoomLimit', 'SensorOffset')}


def fields_lie_within_the_control(browser, server):
    """What a field takes, the thermostat takes too. The fields may be narrower (docs/design-decisions.md, 59)."""
    server.fixes = True
    limits, refused = limits_of_core()
    seen = {}
    for address in SETTINGS_PAGES:
        open_page(browser, server, address, 'normal')
        seen.update(browser.run(LIMITS))
        if address == '/heating':
            levels = browser.run(LEVELS)
            seen['burnerProt'] = [min(levels), max(levels)]  # a choice, not a number field
    assert refused <= set(limits), f'limits not found in core/: {refused - set(limits)}'
    assert refused <= set(seen), f'not found on the pages: {refused - set(seen)}'
    wider = {name: (seen[name], limits[name]) for name in seen if name in limits and (None in seen[name] or seen[name][0] < limits[name][0] or seen[name][1] > limits[name][1])}
    assert not wider, f'field and control: {wider}'


def next_point_is_the_one_of_the_control(browser, server):
    """B176: the thermostat says for which point it waits (03c, 4.3). The original searches the text itself, where "7:05" comes after "22:00"."""
    week = '{"we":[{"t":"7:05","v":21},{"t":"22:00","v":17}]}'
    line = "document.querySelector('.dial-next').textContent"
    told = {'time': '2026-01-14 06:30:00', 'nextPointTime': '2026-01-14 07:05:00', 'nextPointSetpoint': 21}
    for server.fixes, status, expected in (
            (True, told, 'Auto · 21° at 07:05'), (True, {**told, 'nextPointTime': '2026-01-15 00:00:00'}, 'Auto · 21° at 00:00 tomorrow'),
            (True, {**told, 'nextPointTime': None, 'nextPointSetpoint': None}, ''), (True, {'time': told['time']}, 'Auto · 17° at 22:00')):
        open_page(browser, server, '/', 'schedule on', {'schedule': {'enabled': 1, 'schedule': week}, 'status': status})
        wait_for(browser, f'{line} === {expected!r}')
    server.fixes = False
    open_page(browser, server, '/', 'schedule on', {'schedule': {'enabled': 1, 'schedule': week}, 'status': told})
    wait_for(browser, f'{line} !== ""')
    assert '07:05' not in browser.run(line), browser.run(line)


def floor_in_use_is_told(browser, server):
    """F10: a boiler that allows 45 °C leaves 40 of a floor of 50."""
    hint = "document.getElementById('field-pidFloor').closest('.row').querySelector('.row-hint').textContent"
    lower = '0 = none. In use: 40 °C. CH setpoint max or the boiler allows no more.'
    server.fixes = True

    def heating(in_use, **settings):
        known = {} if in_use is None else {'thermostat': {'pidFloorInUse': in_use}}
        open_page(browser, server, '/heating', 'normal', {'settings': {'heatingAlgorithm': 0, 'pidFloor': 50, 'chMax': 0, **settings}, **known})
        browser.wait(0.5)
        return browser.run(hint)

    assert heating(50) == '0 = none' and heating(None) == '0 = none', 'nothing to tell, or a firmware that does not say it'
    assert heating(40, heatingAlgorithm=1) == '0 = none', 'only the PID works with it'
    assert heating(40) == lower, browser.run(hint)
    browser.fill('PID floor', '37')
    assert browser.run(hint) == lower, 'not saved yet'
    browser.click('Save changes')
    wait_for(browser, f'{MESSAGES}.length')
    assert sent(server, '/save-config') == [{'pidFloor': 37}], sent(server, '/save-config')
    assert browser.run(hint) == '0 = none', 'an answer from before the change does not count'
    server.change({'thermostat': {'pidFloorInUse': 37}})
    browser.wait(9)
    assert browser.run(hint) == '0 = none', browser.run(hint)


CORE_TESTS = [fields_lie_within_the_control, next_point_is_the_one_of_the_control, floor_in_use_is_told]
