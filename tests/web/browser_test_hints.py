"""Additions that say what a setting or a value really does (docs/design-decisions.md, 85 to 87)."""
from browser_test_pages import FAST, open_page, sent, wait_for

OPEN = "document.querySelectorAll('details').forEach(section => { section.open = true; })"
LABELS = "[...document.querySelectorAll('.row-label')].filter(label => label.checkVisibility()).map(label => label.firstChild.textContent)"
FOLDS = "[...document.querySelectorAll('details')].filter(section => section.checkVisibility()).length"
OFFSETS = ['Built-in sensor offset', 'Wired sensor offset']
FAULTS = ['Fault: change threshold', 'Fault: readings to tolerate']


def sensor_page_shows_what_acts(browser, server):
    """The offset has the name of its sensor. The fault settings are there while the wired sensor is in use, also if it only measures outside."""
    for fixes, mode, outside, offset, has_faults in (
            (True, 'BuiltIn', 6, OFFSETS[0], False), (True, 'Bluetooth', 6, OFFSETS[0], False), (True, 'External', 6, OFFSETS[1], True),
            (True, 'Bluetooth', 0, OFFSETS[0], True), (False, 'BuiltIn', 6, OFFSETS[0], True), (False, 'External', 6, OFFSETS[0], True)):
        server.fixes = fixes
        open_page(browser, server, '/sensor', 'normal', {'sensor': {'sensorMode': mode}, 'settings': {'outsideSource': outside}})
        browser.run(OPEN)
        labels, case = browser.run(LABELS), f'{fixes}, {mode}, {outside}'
        assert [label for label in labels if label in OFFSETS] == [offset], f'{case}: {labels}'
        assert [label for label in labels if label in FAULTS] == (FAULTS if has_faults else []), f'{case}: {labels}'
        assert browser.run(FOLDS) == int(has_faults), f'{case}: an opened section without content'


def hidden_sensor_settings_keep_their_values(browser, server):
    """Another choice on the page shows and hides the fields at once. Only what was changed is sent, and the offset stays one setting."""
    server.fixes = True
    open_page(browser, server, '/sensor', 'normal', {'settings': {'sensorFaultCountIgnore': 7}})
    browser.run("document.querySelectorAll('[role=radio]')[1].click()")
    browser.run(OPEN)
    assert set(OFFSETS[1:] + FAULTS) <= set(browser.run(LABELS)), browser.run(LABELS)
    browser.fill(OFFSETS[1], '0.5')
    browser.run("document.querySelectorAll('[role=radio]')[0].click()")
    assert OFFSETS[0] in browser.run(LABELS) and not set(FAULTS) & set(browser.run(LABELS)), browser.run(LABELS)
    browser.click('Save changes')
    assert sent(server, '/save-config') == [{'intSensorOffset': 0.5}], sent(server, '/save-config')
    assert server.thermostat['settings']['sensorFaultCountIgnore'] == 7


def schedule_tells_of_the_room_limits(browser, server):
    """A point outside "Room dial min" and "max" says what it counts as, also right after a change. Without the limits there is no hint."""
    hints = "[...document.querySelectorAll('.limit')].filter(hint => hint.checkVisibility()).map(hint => hint.textContent)"
    limits = {'settings': {'roomSpMin': 17, 'roomSpMax': 21}}
    too_warm = 'Counts as 21°, because “Room dial max” on the Heating page is 21 °C'
    too_cold = 'Counts as 17°, because “Room dial min” on the Heating page is 17 °C'
    for server.fixes in (True, False):
        open_page(browser, server, '/schedule', 'schedule on', limits)
        assert browser.run(hints) == ([too_warm, too_cold] if server.fixes else []), browser.run(hints)
    server.fixes = True
    open_page(browser, server, '/schedule', 'schedule on')
    assert browser.run(hints) == []
    open_page(browser, server, '/schedule', 'schedule on', limits)
    browser.run("document.querySelectorAll('.point')[2].querySelectorAll('.point-tools button')[0].click()")
    assert browser.run(hints) == [too_cold], f'21.5 lowered to 21: {browser.run(hints)}'
    assert browser.run('document.documentElement.scrollWidth <= innerWidth'), 'wider than the screen'


def exhaust_in_another_format_is_told(browser, server):
    """F02: with the switch off and such numbers System shows the value and where the switch is; it goes when the thermostat no longer says so."""
    row = "[...document.querySelectorAll('.status-row')].filter(row => row.checkVisibility()).map(row => row.textContent).filter(text => text.startsWith('Exhaust')).join()"
    for server.fixes in (True, False):
        open_page(browser, server, '/system', 'normal', {'status': {'exhaustTemperature': 14080, 'exhaustNeedsSwitch': True}})
        browser.run(FAST)
        browser.settle()
        shown = browser.run(row)
        if not server.fixes:
            assert shown == '', 'the original does not show it'
            continue
        assert shown.startswith('Exhaust temperature14080, sent in another format') and 'Connectivity' in shown, shown
        assert browser.run('document.documentElement.scrollWidth <= innerWidth'), 'wider than the screen'
        server.change({'status': {'exhaustTemperature': 55, 'exhaustNeedsSwitch': None}})
        wait_for(browser, f"{row} === ''")


HINT_TESTS = [sensor_page_shows_what_acts, hidden_sensor_settings_keep_their_values, schedule_tells_of_the_room_limits, exhaust_in_another_format_is_told]
