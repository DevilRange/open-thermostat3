"""Part of browser_test.py: what the page Schedule sends, and which week counts if it was changed elsewhere too (B188, design-decisions.md no. 73)."""
import json

from browser_test_pages import MESSAGES, answer, open_page, sent, wait_for
from page_cases import PAGE_CLOCK, TIME_ZONE

SAVE = '/save-schedule'
TITLE = 'Which schedule counts?'
TEXT = ('The setpoints were changed somewhere else after this page was loaded, for example on the thermostat\'s screen. '
        'Only one of the two weeks can stay.')
STORED, OWN = 'Use the stored one', "Save this page's"
ELSEWHERE = {'mo': [{'t': '05:00', 'v': 18}]}
DIALOG = "document.querySelector('dialog')"
SAVED = f"{MESSAGES}.includes('Schedule saved')"
FAILED = f"{MESSAGES}.some(text => text.startsWith('Save failed — '))"
BAR = "!document.querySelector('.save-bar').hidden"
BAR_GONE = "document.querySelector('.save-bar')?.hidden"
SHOWN = """[document.querySelector('.time')?.value, document.querySelector('.point [aria-valuenow]')?.textContent,
  document.querySelector('.switch').ariaChecked]"""
WAYS = {'x': lambda browser: browser.click('Close'), 'Esc': lambda browser: browser.press('Escape'), 'beside': lambda browser: browser.click_at(5, 5)}


def open_schedule(browser, server, **more):
    open_page(browser, server, '/schedule', 'schedule on', **more)


def change_elsewhere(server, **schedule):
    """As the thermostat's screen or Home Assistant does."""
    server.change({'schedule': schedule})


def the_only_request(server):
    found = sent(server, SAVE)
    assert len(found) == 1, f'{len(found)} requests: {found}'
    return found[0]


def stored_week(server):
    return json.loads(server.thermostat['schedule']['schedule'])


def press_save(browser, until):
    browser.run("document.querySelectorAll('.message').forEach(message => message.remove())")
    browser.click('Save schedule')
    wait_for(browser, until)
    browser.settle()


def reach_question(browser, server, switch=False):
    """The week is changed here and elsewhere. Returns what the page shows."""
    open_schedule(browser, server)
    browser.click('Increase')
    if switch:
        browser.click('Weekly schedule', 'switch')
    shown = browser.run(SHOWN)
    change_elsewhere(server, schedule=json.dumps(ELSEWHERE))
    press_save(browser, DIALOG)
    texts = browser.run(f"[...{DIALOG}.querySelectorAll('.dialog-title, .dialog-text, .dialog-buttons button')].map(part => part.textContent)")
    assert (texts, sent(server, SAVE)) == ([TITLE, TEXT, STORED, OWN], []), (texts, sent(server, SAVE))
    return shown


def only_own_changes_are_sent(browser, server):
    """An untouched switch and an untouched week stay out; without the correction everything goes along, and nothing is read before it."""
    actions = {
        'switch': (lambda: browser.click('Weekly schedule', 'switch'), {'skd_en'}),
        'zone': (lambda: browser.choose('Time zone', 'Europe/London'), set()),
        'point': (lambda: browser.click('Increase'), {'skd'}),
    }
    try:
        for server.fixes in (True, False):
            for name, (act, own) in actions.items():
                open_schedule(browser, server)
                act()
                if not server.fixes:
                    change_elsewhere(server, schedule=json.dumps(ELSEWHERE))  # not noticed without the correction
                press_save(browser, BAR_GONE)
                body = the_only_request(server)
                assert set(body) == (own if server.fixes else {'skd_en', 'skd'}) | {'tz_id', 'tz'}, f'fixes {server.fixes}, {name}: {body}'
    finally:
        server.fixes = False


def changes_made_elsewhere_stay(browser, server):
    """Without a question, and the page shows them after the saving."""
    server.fixes = True
    try:
        open_schedule(browser, server)
        change_elsewhere(server, enabled=0)
        browser.click('Increase')
        press_save(browser, SAVED)
        wait_for(browser, f"{SHOWN}[2] === 'false'")
        assert server.thermostat['schedule']['enabled'] == 0, 'switched off elsewhere, only a point changed here'
        open_schedule(browser, server)
        change_elsewhere(server, schedule=json.dumps(ELSEWHERE))
        browser.click('Weekly schedule', 'switch')
        press_save(browser, f'{SAVED} || {DIALOG}')
        wait_for(browser, f"{SHOWN}[0] === '05:00'")
        assert (stored_week(server), server.thermostat['schedule']['enabled']) == (ELSEWHERE, 0), 'week changed elsewhere, only the switch here'
    finally:
        server.fixes = False


def a_week_changed_twice_is_asked_about(browser, server):
    server.fixes = True
    try:
        for switch in (False, True):
            own = {'skd', 'tz_id', 'tz'} | ({'skd_en'} if switch else set())
            shown = reach_question(browser, server, switch)
            browser.click(OWN, 'button')
            wait_for(browser, SAVED)
            browser.settle()
            body = the_only_request(server)
            assert (set(body), stored_week(server) == ELSEWHERE, browser.run(SHOWN)) == (own, False, shown), body

            reach_question(browser, server, switch)
            browser.click(STORED, 'button')
            wait_for(browser, f"{SHOWN}[0] === '05:00'" + (f' && {SAVED}' if switch else ''))
            browser.settle()
            assert [set(body) for body in sent(server, SAVE)] == ([{'skd_en', 'tz_id', 'tz'}] if switch else []), sent(server, SAVE)
            assert (stored_week(server), browser.run(BAR), browser.run(MESSAGES)) == (ELSEWHERE, False, ['Schedule saved'] if switch else [])

            for name, leave in WAYS.items():
                shown = reach_question(browser, server, switch)
                leave(browser)
                browser.settle()
                left = (sent(server, SAVE), browser.run(SHOWN), browser.run(BAR), browser.run(MESSAGES), browser.run(f'Boolean({DIALOG})'))
                assert left == ([], shown, True, [], False), f'{name}: {left}'
    finally:
        server.fixes = False


def equal_weeks_are_not_asked_about(browser, server):
    """Only spelled differently elsewhere, changed there in the same way as here, or saved here with a point whose parts stand in another order."""
    server.fixes = True
    try:
        open_schedule(browser, server)
        browser.click('Increase')
        change_elsewhere(server, schedule=json.dumps(stored_week(server), indent=2))
        press_save(browser, f'{SAVED} || {DIALOG}')
        body = the_only_request(server)
        open_schedule(browser, server)
        browser.click('Increase')
        change_elsewhere(server, schedule=body['skd'])
        press_save(browser, f'{SAVED} || {DIALOG}')
        assert (len(sent(server, SAVE)), browser.run(BAR), browser.run(f'Boolean({DIALOG})')) == (1, False, False)
        open_page(browser, server, '/schedule', 'schedule on', {'schedule': {'schedule': '{"mo":[{"v":20}]}'}}, hold='/schedule-state')
        browser.run("document.querySelector('.time').focus()")
        for key in '0600a':
            browser.press(key)
        browser.click('Save schedule')
        wait_for(browser, 'waiting.length')
        finish_reading(browser, server)
        wait_for(browser, SAVED)
        answer(browser, 500, '')  # so the page keeps the week as it has written it
        assert stored_week(server)['mo'] == [{'t': '06:00', 'v': 20}]
        browser.click('Increase')
        browser.click('Save schedule')
        finish_reading(browser, server)
        browser.wait(0.5)
        assert (len(sent(server, SAVE)), browser.run(f'Boolean({DIALOG})')) == (2, False)
    finally:
        server.fixes = False


def start_saving(browser, server):
    """A point is changed and "Save schedule" pressed; the page now waits for the stored week."""
    open_schedule(browser, server, hold='/schedule-state')
    browser.click('Increase')
    browser.click('Save schedule')
    wait_for(browser, 'waiting.length')


def finish_reading(browser, server, **schedule):
    answer(browser, 200, json.dumps({**server.thermostat['schedule'], **schedule}))


def changes_while_the_week_is_read(browser, server):
    """A time typed meanwhile sorts the day only when the question takes the focus. Discarded meanwhile: nothing is asked or sent."""
    server.fixes = True
    try:
        for choice in (STORED, OWN):
            start_saving(browser, server)
            browser.run("document.querySelector('.time').focus()")
            for key in '1145p':
                browser.press(key)
            finish_reading(browser, server, schedule=json.dumps(ELSEWHERE))
            wait_for(browser, DIALOG)
            browser.click(choice, 'button')
            wait_for(browser, f"{SHOWN}[0] === '05:00'" if choice == STORED else SAVED)
            times = [[point['t'] for point in json.loads(body['skd'])['mo']] for body in sent(server, SAVE)]
            assert times == ([] if choice == STORED else [['09:00', '17:00', '22:30', '23:45']]), f'{choice}: {times}'
            assert browser.run(BAR) is False or choice == OWN, 'nothing is left to save'
        for elsewhere in ({}, {'schedule': json.dumps(ELSEWHERE)}):
            start_saving(browser, server)
            browser.click('Discard')
            finish_reading(browser, server, **elsewhere)
            browser.wait(0.5)
            left = (sent(server, SAVE), browser.run(MESSAGES), browser.run(f'Boolean({DIALOG})'), browser.run(BAR))
            assert left == ([], [], False, False), f'{elsewhere}: {left}'
    finally:
        server.fixes = False


def connection_lost_around_the_question(browser, server):
    """Nothing is sent by itself, no change is lost, and the next saving compares again."""
    server.fixes = True
    try:
        open_schedule(browser, server)
        browser.click('Increase')
        shown = browser.run(SHOWN)
        server.change({'reachable': False})
        press_save(browser, f'{FAILED} || {DIALOG}')
        assert (browser.run(SHOWN), browser.run(BAR), browser.run(f'Boolean({DIALOG})')) == (shown, True, False), 'gone before the comparison'
        server.change({'reachable': True})
        press_save(browser, SAVED)

        shown = reach_question(browser, server)
        server.change({'reachable': False})
        assert browser.run(f'{DIALOG}.open'), 'the question stays'
        browser.click(OWN, 'button')
        wait_for(browser, FAILED)
        assert (browser.run(SHOWN), browser.run(BAR), stored_week(server)) == (shown, True, ELSEWHERE)
        server.change({'reachable': True})
        press_save(browser, DIALOG)
        browser.click(OWN, 'button')
        wait_for(browser, SAVED)
        assert stored_week(server) != ELSEWHERE and len(sent(server, SAVE)) >= 1

        reach_question(browser, server)
        server.change({'reachable': False})
        browser.click(STORED, 'button')
        wait_for(browser, f"{SHOWN}[0] === '05:00'")
        assert (browser.run(BAR), browser.run(MESSAGES)) == (False, []), 'needs no connection: the week was read already'

        server.change({'reachable': True})
        reach_question(browser, server, switch=True)
        server.change({'reachable': False})
        browser.click(STORED, 'button')
        wait_for(browser, FAILED)
        assert (browser.run(SHOWN), browser.run(BAR)) == (['05:00', '18°', 'false'], True), browser.run(SHOWN)
        server.change({'reachable': True})
        press_save(browser, f'{SAVED} || {DIALOG}')
        assert (stored_week(server), server.thermostat['schedule']['enabled']) == (ELSEWHERE, 0)
    finally:
        server.fixes = False


def the_question_fits_and_takes_keys(browser, server):
    """On narrow phones, light and dark: every button lies within the dialog. Tab goes through all three, the space bar answers."""
    server.fixes = True
    try:
        for width, height, dark in ((320, 568, False), (320, 568, True), (360, 740, False), (375, 740, False), (390, 844, False)):
            server.load('schedule on')
            browser.new_page(width, height, 2, dark, PAGE_CLOCK, TIME_ZONE)
            browser.open(server.address + '/schedule')
            browser.click('Increase')
            change_elsewhere(server, schedule=json.dumps(ELSEWHERE))
            press_save(browser, DIALOG)
            outside = browser.run(f"""(() => {{ const isIn = (inner, outer) => inner.left >= outer.left && inner.right <= outer.right && inner.top >= outer.top && inner.bottom <= outer.bottom;
              const box = {DIALOG}.getBoundingClientRect();
              return [isIn(box, {{ left: 0, top: 0, right: innerWidth, bottom: innerHeight }}), ...[...{DIALOG}.querySelectorAll('button, p, h2')]
                .map(part => isIn(part.getBoundingClientRect(), box) && part.scrollWidth <= part.clientWidth)]; }})()""")
            assert outside == [True] * 6, f'{width} px: {outside}'
            focus = []
            for _ in range(3):
                focus.append(browser.run('document.activeElement.ariaLabel ?? document.activeElement.textContent'))
                browser.press('Tab')
            assert sorted(focus) == sorted(['Close', STORED, OWN]), focus
            browser.run(f"[...{DIALOG}.querySelectorAll('button')].find(button => button.textContent === {json.dumps(STORED)}).focus()")
            browser.press(' ')
            wait_for(browser, f"!{DIALOG} && {SHOWN}[0] === '05:00'")
    finally:
        server.fixes = False


SCHEDULE_TESTS = [
    only_own_changes_are_sent, changes_made_elsewhere_stay, a_week_changed_twice_is_asked_about, equal_weeks_are_not_asked_about, changes_while_the_week_is_read,
    connection_lost_around_the_question, the_question_fits_and_takes_keys,
]
