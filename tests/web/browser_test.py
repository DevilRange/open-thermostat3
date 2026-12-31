#!/usr/bin/env python3
"""Uses our page in a real browser with mouse, finger and keys, against the simulated thermostat (spec 03e, 4, 5.3, 6.1, 6.10).
Only for what the tests without a browser cannot show. Times are not waited for: the page's clock is set forward and its timers are listed. Call: tests/web/browser_test.py [--address http://127.0.0.1:PORT] [--times N] [TEST ...]; needs Chrome as tools/web/browser.py does.
--address: a real web server on this computer instead of the simulated thermostat; then only the tests of browser_test_server.py run."""
import argparse
import json
import sys
import tempfile
import time
from pathlib import Path
from types import SimpleNamespace
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parents[2]
PAGE = ROOT / 'firmware/web'
sys.path.insert(0, str(ROOT / 'tools/web'))
from browser import Browser, BrowserError, isolate  # noqa: E402
from browser_test_burner import BURNER_TESTS  # noqa: E402
from browser_test_core import CORE_TESTS  # noqa: E402
from browser_test_extras import EXTRAS_TESTS  # noqa: E402
from browser_test_faults import FAULT_TESTS  # noqa: E402
from browser_test_hints import HINT_TESTS  # noqa: E402
from browser_test_pages import PAGE_TESTS, open_page, wait_for  # noqa: E402
from browser_test_schedule import SCHEDULE_TESTS  # noqa: E402
from browser_test_server import REAL_SERVER_TESTS, SERVER_TESTS  # noqa: E402
from browser_test_update import UPDATE_TESTS  # noqa: E402
from mock_thermostat import MockServer  # noqa: E402
from packed_page import page_as_sent  # noqa: E402
from page_cases import PAGE_CLOCK, TIME_ZONE  # noqa: E402

THIS_COMPUTER = '127.0.0.1'
NOTHING_ELSE = (f'--host-resolver-rules=MAP * ~NOTFOUND , EXCLUDE {THIS_COMPUTER}',)
PHONE = (390, 600, 2, False)
# Keeps what the page sends (the thermostat never gets it, so its answers are "late") and counts the vibrations.
LISTEN = """window.sent = []; window.vibrated = 0; WebSocket.prototype.send = text => sent.push(text); navigator.vibrate = () => { vibrated += 1; };"""
# Lists every timer of a second or more, and lets a test set the clock forward.
TIMERS = """window.timers = []; window.later = 0;
{ const timer = setTimeout, now = performance.now.bind(performance);
  window.setTimeout = (run, ms, ...more) => { if (ms >= 1000) timers.push(ms); return timer(run, ms, ...more); };
  performance.now = () => now() + later; }"""
SPOT = "getComputedStyle(document.querySelector('.dial-knob .spot')).opacity"
RING = "(() => { const box = document.querySelector('.dial-face').getBoundingClientRect(); return [box.left, box.top, box.width]; })()"
VALUE = "document.querySelector('.dial-value').textContent"
SLOW_HOLDS = """window.holds = []; const real = fetch; window.fetch = (address, options) => address !== '/hold' ? real(address, options)
  : new Promise(done => holds.push({ body: options.body, done: () => done(new Response('OK')) }));"""


class Page:
    """Home or Hot water in the browser, as a person uses it."""

    def __init__(self, browser, server, address='/', scenario='normal', touch=False, changes=None):
        self.browser, self.server = browser, server
        server.load(scenario)
        if changes:
            server.change(changes)
        browser.new_page(*PHONE, PAGE_CLOCK, TIME_ZONE)
        browser.call('Emulation.setTouchEmulationEnabled', enabled=touch, maxTouchPoints=1)
        browser.call('Page.addScriptToEvaluateOnNewDocument', source=TIMERS)
        browser.open(server.address + address)
        browser.run(LISTEN)

    def at(self, angle_deg, beside=0):
        """Place on the ring, an angle clockwise from the top; beside: pixels further from the middle."""
        left, top, width = self.browser.run(RING)
        return self.browser.run(f"""(() => {{ const turn = {angle_deg} * Math.PI / 180, far = {width} * 100 / 240 + {beside};
            return [{left + width / 2} + far * Math.sin(turn), {top + width / 2} - far * Math.cos(turn)]; }})()""")

    def knob(self):
        return self.browser.run("(() => { const box = document.querySelector('.dial-knob .cap').getBoundingClientRect(); return [box.left + box.width / 2, box.top + box.height / 2]; })()")

    def mouse(self, kind, place):
        self.browser.call('Input.dispatchMouseEvent', type=kind, x=place[0], y=place[1], button='left', clickCount=1)

    def touch(self, kind, *places):
        self.browser.call('Input.dispatchTouchEvent', type=kind, touchPoints=[{'x': x, 'y': y} for x, y in places])

    def result(self):
        """What was sent and how often it vibrated since the last call."""
        self.browser.settle()
        answer = self.browser.run('[sent.splice(0), vibrated]')
        self.browser.run('vibrated = 0')
        return answer

    @property
    def value(self):
        return self.browser.run(VALUE)


def angle(value, low=5, high=30):
    return 225 + 270 * (value - low) / (high - low)


def finger_turns_the_knob_without_scrolling(browser, server):
    page = Page(browser, server, touch=True, changes={'room': {'target': 10}})
    page.touch('touchStart', page.knob())
    for step in range(1, 11):
        page.touch('touchMove', page.at(angle(10 + step / 2)))
    page.touch('touchEnd')
    assert page.result()[0] == ['c_target=15'], 'one message on release'
    assert browser.run('scrollY') == 0, 'the page must not scroll'


def finger_beside_the_knob_scrolls(browser, server):
    page = Page(browser, server, touch=True)
    x, y = page.at(0, beside=-80)
    page.touch('touchStart', (x, y))
    for step in range(1, 9):
        page.touch('touchMove', (x, y - 20 * step))
    page.touch('touchEnd')
    assert page.result()[0] == [], 'nothing is sent'
    assert browser.run('scrollY') > 50, 'the page scrolls'


def press_on_the_knob_changes_nothing(browser, server):
    page = Page(browser, server)
    before, (x, y) = page.value, page.knob()
    for kind in ('mousePressed', 'mouseReleased'):
        page.mouse(kind, (x + 9, y))
    assert page.value == before, f'{page.value} instead of {before}'
    assert page.result() == [['c_target=21'], 0], 'the old value once, no vibration'


def press_on_the_ring_sets_the_value(browser, server):
    page = Page(browser, server)
    place = page.at(angle(26))
    page.mouse('mousePressed', place)
    assert page.value == '26.0°'
    page.mouse('mouseReleased', place)
    assert page.result() == [['c_target=26'], 1]


def nothing_is_sent_at_a_limit(browser, server):
    page = Page(browser, server, changes={'room': {'target': 30}})
    browser.click('Raise target')
    browser.call('DOM.focus', backendNodeId=browser.find('Heating temperature'))
    for key in ('ArrowUp', 'End'):
        browser.press(key)
    assert page.result() == [[], 0]
    browser.click('Lower target')
    assert page.result() == [['c_target=29.5'], 1]


def manual_starts_with_a_water_temperature(browser, server):
    page = Page(browser, server)
    browser.click('Manual (boiler temp)')
    assert page.value == '60.0°', page.value
    browser.click('Raise target')
    assert page.result()[0] == ['c_mode=manual', 'c_target=60.5']


def measured_value_is_unknown_after_a_change_to_manual(browser, server):
    Page(browser, server)
    now = "document.querySelector('.dial-now').textContent"
    before = browser.run(now)
    browser.click('Manual (boiler temp)')
    assert (before, browser.run(now)) == ('Now 20.4°', 'Flow setpoint'), browser.run(now)
    server.push()  # still in heat for the thermostat
    browser.settle()
    browser.click('Off')
    assert browser.run(now) == 'Now 20.4°', 'the room temperature stays when heating is switched off'


def another_mode_during_a_drag(browser, server):
    """B126: nothing is sent. The original sends its built-in 60 in manual mode, and the value of the finger when switched off."""
    for server.fixes in (True, False):
        for mode, sent, shown in (('manual', 'c_target=60', '50.0°'), ('off', 'c_target=24', 'Off')):
            page = Page(browser, server)
            page.mouse('mousePressed', page.at(angle(24)))
            server.change({'room': {'mode': mode}})
            browser.settle()
            if server.fixes:
                assert page.value.startswith(shown), page.value
            page.mouse('mouseReleased', page.at(angle(24)))
            result = page.result()[0]
            assert result == ([] if server.fixes else [sent]), f'fixes {server.fixes}, {mode}: {result}'


def manual_right_after_another_change(browser, server):
    """B126: a dash and no input until the thermostat has told the target of the mode, then that one at once. The original goes on from 60."""
    for server.fixes in (True, False):
        page = Page(browser, server)
        browser.click('Raise target')
        browser.click('Manual (boiler temp)')
        hidden = "document.querySelector('.dial-step').hidden"
        assert (page.value, browser.run(hidden)) == (('—°', True) if server.fixes else ('60.0°', False)), page.value
        server.change({'room': {'mode': 'manual'}})
        browser.settle()
        assert page.value == ('50.0°' if server.fixes else '60.0°'), page.value
        browser.click('Raise target')
        assert page.result()[0] == ['c_target=21.5', 'c_mode=manual', 'c_target=50.5' if server.fixes else 'c_target=60.5']


def a_drag_keeps_its_value(browser, server):
    """B127: held still for more than 2.5 s, interrupted by the system, right mouse button."""
    for server.fixes in (True, False):
        page = Page(browser, server)
        page.mouse('mousePressed', page.at(angle(24)))
        browser.run('later = 2600')
        server.push()
        browser.settle()
        assert page.value == ('24.0°' if server.fixes else '21.0°'), page.value
        page.mouse('mouseReleased', page.at(angle(24)))
        result = page.result()[0]
        assert result == ['c_target=24' if server.fixes else 'c_target=21'], result

        page = Page(browser, server, touch=True)
        page.touch('touchStart', page.knob())
        page.touch('touchMove', page.at(angle(24)))
        page.touch('touchCancel')
        assert page.result()[0] == ([] if server.fixes else ['c_target=24'])
        assert page.value == ('21.0°' if server.fixes else '24.0°'), page.value

        page = Page(browser, server)
        for kind in ('mousePressed', 'mouseReleased'):
            browser.call('Input.dispatchMouseEvent', type=kind, x=page.at(angle(24))[0], y=page.at(angle(24))[1], button='right', clickCount=1)
        assert page.result()[0] == ([] if server.fixes else ['c_target=24'])


def offline_ends_a_drag(browser, server):
    """B91, on both pages with a dial."""
    server.fixes = True
    for address in ('/', '/dhw'):
        page = Page(browser, server, address)
        page.mouse('mousePressed', page.at(angle(24)))
        server.drop_sockets()
        browser.settle()
        page.mouse('mouseReleased', page.at(angle(24)))
        assert page.result()[0] == [] and page.value.startswith('—'), f'{address}: {page.value}'


def a_silent_thermostat_is_offline(browser, server):
    """B129, with 0.3 s in place of 12 s."""
    for server.fixes in (True, False):
        Page(browser, server)
        browser.run("""{ const set = setTimeout; window.setTimeout = (run, ms) => set(run, ms === 12000 ? 300 : ms); }
            window.states = []; new MutationObserver(() => states.push(document.querySelector('.connection').textContent)).observe(document.querySelector('.connection'), { childList: true })""")
        server.push()
        browser.wait(0.8)
        states = browser.run('states')
        assert states[:2] == (['Offline', 'Online'] if server.fixes else []), f'fixes {server.fixes}: {states}'


def clicks_pass_through_messages(browser, server):
    """B135: a message must not take the clicks on "Discard" and "Save changes" under it."""
    for server.fixes in (True, False):
        Page(browser, server, '/system', changes={'refuses': {'/save-config': 500}})
        browser.fill('Brightness', '200')
        browser.run('scrollTo(0, document.body.scrollHeight)')
        browser.click('Save changes')
        wait_for(browser, "document.querySelector('.message')")
        under = "(() => { const box = document.querySelector('.message').getBoundingClientRect(); return Boolean(document.elementFromPoint(box.x + 9, box.y + 9).closest('.message')); })()"
        assert browser.run(under) != server.fixes, f'fixes {server.fixes}'


def tabs_with_the_keyboard(browser, server):
    """B138: the original has one stop, on which Enter does nothing and an arrow opens another page."""
    for server.fixes in (True, False):
        Page(browser, server, '/heating')
        assert browser.run("[...document.querySelectorAll('.tab')].filter(tab => tab.tabIndex === 0).length") == (3 if server.fixes else 1)
        browser.run("document.querySelector('.tab[aria-selected=true]').focus()")
        browser.press('Enter')
        assert browser.run("Boolean(document.querySelector('dialog'))") == server.fixes
        if server.fixes:
            browser.press('Escape')
            browser.run("document.querySelector('.tab').focus()")
            browser.press(' ')
            wait_for(browser, "location.pathname === '/'")
        else:
            browser.press('ArrowRight')
            wait_for(browser, "location.pathname === '/'")


def own_target_wins_for_two_and_a_half_seconds(browser, server):
    page = Page(browser, server)
    browser.click('Raise target')
    seen = []
    for later in (0, 1500, 2600):  # the thermostat still says 21
        browser.run(f'later = {later}')
        server.push()
        browser.settle()
        seen.append(page.value)
    assert seen == ['21.5°', '21.5°', '21.0°'], seen


def messages_add_no_listeners(browser, server):
    page = Page(browser, server)
    for _ in range(5):
        server.push()
    browser.settle()
    browser.run(SLOW_HOLDS)
    for name in ('Raise target', 'Boost +2° · 1 h', 'Off'):
        browser.click(name)
    assert page.result() == [['c_target=21.5', 'c_mode=off'], 1]
    assert browser.run('holds.length') == 1


def reads_and_reconnects_after_the_right_time(browser, server):
    Page(browser, server)
    assert browser.run('timers.splice(0)') == [5000], 'the next read of the state'
    server.drop_sockets()
    browser.settle()
    assert browser.run('timers.splice(0)') == [5000], 'the next connection'


def focus_spot(browser, server):
    """Seen after the keyboard or as the first thing done, not after a press on another button."""
    ring = angle(24)
    for first, shown in ((None, True), ('Raise target', False), ('Off', False)):
        page = Page(browser, server)
        if first:
            browser.click(first)
        if first == 'Off':
            browser.click('Auto (room temp)')
        for kind in ('mousePressed', 'mouseReleased'):
            page.mouse(kind, page.at(ring))
        browser.wait(0.5)
        assert (float(browser.run(SPOT)) > 0.5) == shown, f'after {first}'


def spoken_line_follows_messages(browser, server):
    Page(browser, server)
    spoken = "document.querySelector('.spoken').textContent"
    assert browser.run(spoken).startswith('Target 21.0 degrees'), browser.run(spoken)
    server.change({'room': {'target': 18}})
    browser.settle()
    assert browser.run(spoken).startswith('Target 18.0 degrees'), browser.run(spoken)


def water_dial_shows_no_fault(browser, server):
    page = Page(browser, server, '/dhw', 'boiler fault')
    assert browser.run("document.querySelector('.dial-status.error')") is None
    assert browser.run("document.querySelector('.dial').dataset.tone") != 'danger', page.value


def water_dial_takes_the_range_of_the_boiler(browser, server):
    """B146: the stored 60 stays until a person changes it; with the switch off, or a firmware that does not send a range, 30 to 80."""
    ends = "[...document.querySelectorAll('.dial-end')].map(end => end.textContent).join()"
    face = "(() => { const face = document.querySelector('.dial-face'); return ['min', 'max', 'now'].map(name => Number(face.getAttribute(`aria-value${name}`))); })()"
    limits = lambda: (browser.run(ends), browser.run(face), page.value)
    everything, boilers = ('30°,80°', [30, 80, 60], '60.0°'), ('40°,55°', [40, 55, 55], '55.0°')
    for server.fixes in (True, False):
        page = Page(browser, server, '/dhw')
        assert limits() == everything, limits()
        server.change({'water': {'range': (40, 55)}})  # the boiler has told it while the page is open
        browser.settle()
        assert limits() == (boilers if server.fixes else everything), limits()
        assert page.result() == [[], 0], 'nothing is sent by itself'
    server.fixes = True
    page = Page(browser, server, '/dhw', changes={'water': {'range': (40, 55)}})
    assert limits() == boilers, limits()
    browser.click('Raise target')
    assert page.result() == [[], 0], 'at the end of the range'
    browser.click('Lower target')
    browser.call('DOM.focus', backendNodeId=browser.find('Hot water temperature'))
    browser.press('Home')
    assert page.result()[0] == ['w_target=54', 'w_target=40']
    page.mouse('mousePressed', page.at(angle(50, 40, 55)))
    page.mouse('mouseReleased', page.at(angle(50, 40, 55)))
    assert page.result()[0] == ['w_target=50']
    browser.click('Home')
    browser.settle()
    row = "document.querySelector('.link-card .row-hint').textContent"
    server.change({'water': {'target': 60}})
    browser.settle()
    assert browser.run(row) == 'On · 55°', browser.run(row)


def the_range_changes_during_a_drag(browser, server):
    """B146, B127: the value under the finger goes back inside the new range, and that one is sent."""
    server.fixes = True
    page = Page(browser, server, '/dhw')
    place = page.at(angle(70, 30, 80))
    page.mouse('mousePressed', place)
    assert page.value == '70.0°', page.value
    server.change({'water': {'range': (40, 55)}})
    browser.settle()
    assert page.value == '55.0°', page.value
    page.mouse('mouseReleased', place)
    assert page.result()[0] == ['w_target=55']


def a_hold_without_the_time_says_what_is_left(browser, server):
    """B37: it ends by itself, so never "until cancelled"; that stays for a hold without an end."""
    places = "['[data-hold=boost] .quick-line', '.dial-next'].map(place => document.querySelector(place).textContent)"
    page_text = 'document.body.innerText'
    for server.fixes in (True, False):
        Page(browser, server, scenario='boost without the time')
        said = browser.run(places)
        assert said == (['42 min left', 'Boost · 23° · 42 min left'] if server.fixes else ['On', 'Boost · 23° until cancelled']), said
        assert ('Boost 23° · 42 min left' in browser.run(page_text)) == server.fixes
    server.fixes = True
    Page(browser, server, scenario='boost without the time')
    server.change({'hold': {'has_clock': True}})  # the time has come from the internet
    browser.settle()
    said = browser.run(places)
    assert said[0] == '42 min left' and said[1].startswith('Boost · 23° until ') and said[1][-1].isdigit(), said
    server.change({'hold': {'has_clock': False, 'mode': 'away', 'lasts_s': 0}})
    browser.settle()
    assert browser.run(places)[1].endswith(' until cancelled'), 'no end: nothing is left of the hold before'


def only_the_pressed_hold_is_blocked(browser, server):
    Page(browser, server)
    browser.run(SLOW_HOLDS)
    blocked = "[...document.querySelectorAll('.quick-button')].map(button => button.disabled)"
    browser.run("document.querySelector('[data-hold=boost]').click()")
    assert browser.run(blocked) == [True, False, False]
    browser.run("document.querySelector('[data-hold=away]').click()")
    assert browser.run('holds.map(hold => JSON.parse(hold.body).mode)') == ['boost', 'away']
    server.push()
    browser.settle()
    assert browser.run(blocked) == [False, False, False], 'a message unblocks them'


def tiles_without_unit_until_the_first_answer(browser, server):
    server.load('normal')
    server.change({'refuses': {'/system-status': 500}})
    browser.new_page(*PHONE, PAGE_CLOCK, TIME_ZONE)
    browser.open(server.address + '/')
    tiles = "[...document.querySelectorAll('.tile-value')].map(tile => tile.innerText.trim())"
    assert browser.run(tiles) == ['–'] * 4, browser.run(tiles)


def saved(server):
    return [item['body'] for item in server.requests if item['kind'] == 'POST']


def times_of_the_house(browser, server):
    """B95: somebody in Tokyo sees the next change as it happens at home."""
    for server.fixes, line in ((True, 'Auto · 16° at 22:30'), (False, 'Auto · 21.5° at 17:00 tomorrow')):
        server.load('schedule on')
        server.change({'status': {'time': '2026-01-14 18:20:10'}})
        browser.new_page(*PHONE, PAGE_CLOCK, 'Asia/Tokyo')
        browser.open(server.address + '/')
        shown = browser.run("document.querySelector('.dial-next').textContent")
        assert shown == line, f'fixes {server.fixes}: {shown}'


def tiles_are_pale_without_a_boiler(browser, server):
    """B105, decision 58: only what comes from the boiler, and only without a connection."""
    pale = "[...document.querySelectorAll('.tile.pale .tile-name')].map(name => name.textContent)"
    from_boiler = ['Flow', 'Flame', 'Pressure']
    everything = [*from_boiler, 'Outside']
    cases = [('OK', 6, []), ('Fault', 6, []), ('Fault', 2, []), *(('No connection', source, everything) for source in (1, 3, 6)), *(('No connection', source, from_boiler) for source in (0, 2, 4, 5))]
    for server.fixes in (True, False):
        for status, source, expected in cases:
            Page(browser, server, changes={'status': {'otStatus': status}, 'settings': {'outsideSource': source}})
            assert browser.run(pale) == (expected if server.fixes else []), f'fixes {server.fixes}, {status}, source {source}: {browser.run(pale)}'
        Page(browser, server, changes={'status': {'otStatus': 'No connection'}, 'refuses': {'/config-state': 500}})
        assert browser.run(pale) == (everything if server.fixes else []), 'the source is not known'
    server.fixes = True  # the status comes first
    Page(browser, server, changes={'status': {'otStatus': 'No connection'}, 'settings': {'outsideSource': 2}, 'delays': {'/config-state': 0.6, '/system-status': 0}})
    wait_for(browser, f'{pale}.length === 3')


def a_missed_answer_moves_nothing(browser, server):
    """`otStatus` says "No connection" 1149 ms after the last answer of the boiler (02, 4.12), so it can change with every reading: only the word and the colours do."""
    places = """[...document.querySelectorAll('main, main *')].filter(part => !part.closest('.status-value')).map(part => {
        const { x, y, width, height } = part.getBoundingClientRect(); const isLabel = part.className === 'status-label'; // its box takes what the word leaves over
        return [part.className.baseVal ?? part.className, x, y, isLabel || width, height].join(' ').replace(' pale', ''); })"""
    server.fixes = True
    for address in ('/', '/system'):
        for screen in (PHONE, (320, 844, 2, False), (1280, 900, 1, False)):
            looks = []
            for status in ('OK', 'No connection'):
                server.load('normal')
                server.change({'status': {'otStatus': status}})
                browser.new_page(*screen, PAGE_CLOCK, TIME_ZONE)
                browser.open(server.address + address)
                wait_for(browser, f"document.querySelector('main').innerText.includes({status!r})")
                browser.settle()
                looks.append(browser.run(places))
            assert len(looks[0]) > 50 and looks[0] == looks[1], (address, screen[0], [pair for pair in zip(*looks) if pair[0] != pair[1]][:4])


def an_incomplete_message_changes_nothing(browser, server):
    for address in ('/', '/dhw'):
        page = Page(browser, server, address)
        before = browser.run("document.querySelector('main').innerText")
        for text in ('[]', '{}', '{"c_mode":"heat"}'):
            for socket in list(server.sockets):
                socket.send(text)
            browser.settle()
            assert browser.run("document.querySelector('main').innerText") == before, f'{address} {text}: {page.value}'


def wrong_number_is_not_sent(browser, server):
    """B92, and as the original with the fix switched off."""
    for server.fixes, expected in ((True, []), (False, [{'chMax': 0, 'chMin': 95}])):
        Page(browser, server, '/heating')
        browser.fill('CH setpoint min 0 = disabled', '95')
        browser.click('Save changes')
        assert saved(server) == expected, f'fixes {server.fixes}: {saved(server)}'
        shown = [item['text'] for item in browser.texts() if item['text'].startswith('Enter a number')]
        assert shown == (['Enter a number from 0 to 80'] if server.fixes else []), shown


def a_wrong_number_in_a_closed_section_is_shown(browser, server):
    server.fixes = True
    Page(browser, server, '/heating')
    browser.run('for (const section of document.querySelectorAll("details")) section.open = true')
    browser.fill('Room dial min', '')
    browser.run('for (const section of document.querySelectorAll("details")) section.open = false')
    browser.click('Save changes')
    field = "document.querySelector('#field-roomSpMin')"
    assert saved(server) == [] and browser.run(f"{field}.closest('details').open && document.activeElement === {field}")


def curve_handles(browser, server):
    """Keys and mouse on a line that has met CH max (B104), and as the original with the fix switched off."""
    fields = "['curveOffset', 'curveSlope'].map(name => Number(document.querySelector(`#field-${name}`).value))"
    for server.fixes, up in ((True, [54.4, -1.16]), (False, [47.5, -0.7])):
        page = Page(browser, server, '/heating', 'curve')
        browser.call('DOM.focus', backendNodeId=browser.find('Flow at 15 degrees outside'))
        browser.press('ArrowUp')
        assert browser.run(fields) == up, f'fixes {server.fixes}: {browser.run(fields)}'
        browser.click('Discard')
        cold = browser.place(browser.find(f'Flow at minus {9.2 if server.fixes else 25} degrees outside'))
        up_and_left = (cold[0] - 20, cold[1] - 60)  # far above the limit
        page.mouse('mousePressed', cold)
        assert browser.run(fields) == [54, -1.2], 'the press alone changes nothing'
        page.mouse('mouseMoved', up_and_left)
        page.mouse('mouseReleased', up_and_left)
        moved = browser.run(fields)
        assert moved == ([56.7, -1.38] if server.fixes else [52.5, -1.1]), f'fixes {server.fixes}: {moved}'


OTHER_THERMOMETER = 'A4:C1:38:AB:CD:EF'


def finger_moves_a_handle(browser, server):
    """The page must not scroll under it, and the handle gets the focus (6.10). Corrected, it stops at CH min, 30."""
    for server.fixes in (True, False):
        page = Page(browser, server, '/heating', 'curve', touch=True)
        browser.run("document.querySelector('.curve').scrollIntoView({ block: 'center' })")
        handle = browser.place(browser.find('Flow at 15 degrees outside'))
        before = browser.run('scrollY')
        page.touch('touchStart', handle)
        for step in range(1, 9):
            page.touch('touchMove', (handle[0], handle[1] + 5 * step))
        page.touch('touchEnd')
        offset = browser.run("Number(document.querySelector('#field-curveOffset').value)")
        assert (offset == 51.7 if server.fixes else 36 < offset < 40) and browser.run('scrollY') == before, f'fixes {server.fixes}: offset {offset}, scrolled from {before} to {browser.run("scrollY")}'
        assert browser.run("document.activeElement.getAttribute('role')") == 'slider'


def design_text_stays_until_the_next_change(browser, server):
    Page(browser, server, '/heating', 'curve')
    text = "document.querySelector('.design-note').checkVisibility() && document.querySelector('.design-note strong').textContent"
    browser.fill('Curve slope', '-2')
    browser.click('Hybrid', 'radio')
    assert browser.run(text) == '74 °C', browser.run(text)
    browser.click('Save changes')
    assert browser.run(text) == '74 °C'
    browser.fill('CH setpoint min 0 = disabled', '35')
    assert not browser.run(text)
    browser.click('Discard')
    assert not browser.run(text)


def discard_forgets_the_picked_thermometer(browser, server):
    """B96: the original goes on showing it and stores it with the next change of the source."""
    paired = "document.querySelector('.card').textContent.includes('Paired thermometerNone')"
    for server.fixes, stored in ((True, ''), (False, OTHER_THERMOMETER)):
        Page(browser, server, '/sensor', 'bluetooth none found')
        assert browser.run(paired)
        server.change({'scan': {'devices': [{'Address': OTHER_THERMOMETER, 'Temperature': 20, 'Humid': 50, 'BatteryLevel': 90, 'Rssi': -50}]}})
        browser.click('Scan for thermometers')
        wait_for(browser, "document.querySelector('.found')")
        browser.click(OTHER_THERMOMETER)
        assert not browser.run(paired)
        browser.click('Discard')
        assert browser.run(paired) == server.fixes, f'fixes {server.fixes}'
        browser.click('External sensor')
        browser.click('Save changes')
        assert saved(server)[1:] == [{'mode': 'External', 'selectedDevice': stored}], f'fixes {server.fixes}: {saved(server)}'


def long_topics_break(browser, server):
    """B103: the original widens the page."""
    wide = "document.documentElement.scrollWidth > innerWidth || [...document.querySelectorAll('.push-text div')].some(line => line.scrollWidth > line.clientWidth)"
    for server.fixes in (True, False):
        Page(browser, server, '/sensor', 'mqtt sensor', changes={'settings': {'mqttSensorTopic': 'a/very' * 20}})
        assert browser.run(wide) != server.fixes, f'fixes {server.fixes}'


def scan_joins_one_that_runs(browser, server):
    """A refused start is no fault while the thermostat is scanning already (6.5)."""
    Page(browser, server, '/sensor', 'bluetooth sensor', changes={'refuses': {'/start-scan': 500}, 'scan': {'started': True, 'polls_left': 2}})
    browser.click('Scan for thermometers')
    wait_for(browser, "document.querySelector('.found')")
    assert not browser.run("document.querySelector('.message')")


def device(address):
    return {'Address': address, 'Temperature': 20, 'Humid': 50, 'BatteryLevel': 90, 'Rssi': -50}


LINES = "[...document.querySelectorAll('.found')].map(line => line.querySelector('.found-address').textContent + (line.lastElementChild.hidden ? '' : ' *'))"
SCAN_STATE = "[document.querySelector('.scan-status').hidden ? '' : document.querySelector('.scan-status').textContent, document.querySelector('.card .button').textContent]"


def thermometers_appear_as_they_are_found(browser, server):
    """Each line comes with the first answer that names it, stays, and can be tapped and saved while the scan goes on (6.5)."""
    Page(browser, server, '/sensor', 'bluetooth sensor', changes={'scan': {'length': 1000, 'devices': []}})
    paired = browser.run("document.querySelector('.card').textContent")
    browser.click('Scan for thermometers')
    assert browser.run(SCAN_STATE) == ['Listening…', 'Scanning…']
    server.change({'scan': {'devices': [device('a4:c1:38:00:00:02')]}})
    wait_for(browser, LINES + '.length === 1')
    browser.click('a4:c1:38:00:00:02')
    browser.click('Save changes')
    assert saved(server)[1:] == [{'mode': 'Bluetooth', 'selectedDevice': 'a4:c1:38:00:00:02'}] and 'a4:c1:38:00:00:02' not in paired, saved(server)
    browser.run("window.line = document.querySelector('.found'); line.focus()")
    server.change({'scan': {'devices': [device('a4:c1:38:00:00:01')]}})  # the first one is not named again
    wait_for(browser, LINES + '.length === 2')
    assert browser.run(LINES) == ['a4:c1:38:00:00:02 *', 'a4:c1:38:00:00:01'] and browser.run("document.activeElement === line")
    assert browser.run(SCAN_STATE) == ['2 found', 'Scanning…']
    browser.run("{ const real = performance.now.bind(performance); performance.now = () => real() + 40000; }")  # the 36 s are over ...
    server.change({'reachable': False})  # ... without an answer
    wait_for(browser, "document.querySelector('.card .button').textContent === 'Scan again'")
    assert browser.run(LINES + '.length') == 2


def a_scan_starts_with_the_click(browser, server):
    """The old list goes before the thermostat has answered; if it refuses, the list stays empty."""
    Page(browser, server, '/sensor', 'bluetooth sensor')
    browser.click('Scan for thermometers')
    wait_for(browser, "document.querySelector('.card .button').textContent === 'Scan again'")
    assert not any(line.endswith('*') for line in browser.run(LINES)), 'the paired one was not tapped'
    server.change({'refuses': {'/start-scan': 500}, 'delays': {'/start-scan': 1}})
    browser.run("[...document.querySelectorAll('button')].find(button => button.textContent === 'Scan again').click()")
    assert browser.run(LINES) == [] and browser.run(SCAN_STATE) == ['Listening…', 'Scanning…']
    wait_for(browser, "document.querySelector('.message')")
    assert browser.run(LINES) == [] and browser.run(SCAN_STATE) == ['', 'Scan for thermometers']


def warning_follows_a_save_at_once(browser, server):
    """Decision 38: the new source is asked for directly, not with the next round after 8 s."""
    def reads():
        return sum(item['target'] == '/config-thermostat-state' for item in server.requests)

    server.fixes = True
    Page(browser, server, '/heating', 'curve')
    browser.run('for (const section of document.querySelectorAll("details")) section.open = true')
    before = reads()
    browser.run("{ const list = document.getElementById('field-outsideSource') ?? document.querySelector('select'); list.selectedIndex = (list.selectedIndex + 1) % list.options.length; list.dispatchEvent(new Event('input', { bubbles: true })); list.dispatchEvent(new Event('change', { bubbles: true })); }")
    browser.click('Save changes')
    browser.settle()
    assert len(saved(server)) == 1 and reads() == before + 1, f'{saved(server)}, {reads() - before} reads'


def a_lock_needs_a_password(browser, server):
    """The lock needs a password: without one the page asks for it and sends nothing."""
    for server.fixes, expected in ((True, []), (False, [{'webAuthEn': True}])):
        Page(browser, server, '/system')
        browser.click('Protect this interface', 'switch')
        browser.click('Save changes')
        assert saved(server) == expected, f'fixes {server.fixes}: {saved(server)}'
    server.fixes = True
    Page(browser, server, '/system', changes={'settings': {'webAuthEn': True}})  # stored so by the original: must not stop other fields
    browser.fill('Brightness', '200')
    browser.click('Save changes')
    assert saved(server) == [{'dispActBrightness': 200}], saved(server)


def a_password_can_be_too_long(browser, server):
    """B111: counted in bytes, and those of " and \\ twice."""
    limits = (('a' * 241, True), ('a' * 242, False), ('ä' * 120, True), ('ä' * 121, False), ('"' * 120 + 'a', True), ('\\' * 121, False))
    for server.fixes in (True, False):
        for password, fits in limits:
            Page(browser, server, '/system', 'login on, signed in')
            browser.fill('Device password', password)
            browser.click('Save changes')
            expected = [{'webAuthPass': password}] if fits or not server.fixes else []
            assert saved(server) == expected, f'fixes {server.fixes}, {password[:2]} x {len(password)}: {str(saved(server))[:80]}'
            told = [item['text'] for item in browser.texts() if item['text'].startswith('The password is too long')]
            assert told == ([] if expected else ['The password is too long (241 bytes at most)']), told


def a_save_refused_in_part(browser, server):
    """B157, decision 53: the reason is shown, and only the refused field stays a change. Without a switch: the original never answers 400."""
    kp, ch_min, ch_max = 'Proportional gain (Kp)', 'CH setpoint min 0 = disabled', 'CH setpoint max 0 = no limit'
    values = "['pidKp', 'chMin', 'chMax'].map(name => document.querySelector(`#field-${name}`).value)"
    bar = "!document.querySelector('.save-bar').hidden"
    for server.fixes in (True, False):
        Page(browser, server, '/heating', changes={'settings': {'heatingAlgorithm': 0}, 'not_taken': ['chMin']})
        for field, value in ((kp, '20'), (ch_min, '30'), (ch_max, '55')):
            browser.fill(field, value)
        browser.click('Save changes')
        shown = browser.run("document.querySelector('.message').textContent")
        assert shown == 'Save failed — Not taken: chMin. Everything else in the request is saved', f'fixes {server.fixes}: {shown}'
        assert browser.run(values) == ['20', '30', '55'] and browser.run(bar), browser.run(values)
        browser.run("document.querySelector('.message').remove()")  # with the switches off it covers the buttons (B135)
        browser.click('Discard')
        assert browser.run(values) == ['20', '0', '55'] and not browser.run(bar), f'fixes {server.fixes}: {browser.run(values)}'
        browser.fill(ch_min, '35')
        server.change({'not_taken': []})
        browser.click('Save changes')
        assert saved(server)[1:] == [{'chMax': 55, 'chMin': 35}] and not browser.run(bar), saved(server)


def system_loads_again_after_a_reset(browser, server):
    """B97: the original goes on showing the old settings."""
    for server.fixes, shown in ((True, '255'), (False, '7')):
        Page(browser, server, '/system', changes={'settings': {'dispActBrightness': 7}})
        browser.click('Reset…')
        browser.click('Reset settings')
        browser.wait(2.5)
        assert browser.run("document.querySelector('#field-dispActBrightness').value") == shown, f'fixes {server.fixes}'


def live_refresh_can_be_switched_off(browser, server):
    """Switching off reads once more at once, switching on starts again at once (6.7)."""
    def reads():
        return sum(item['target'] == '/system-status' for item in server.requests)

    Page(browser, server, '/system')
    before = reads()
    browser.click('Live refresh', 'switch')
    browser.wait(2.5)
    assert reads() == before + 1, 'one last read'
    for _ in range(3):  # on, off, on
        browser.click('Live refresh', 'switch')
    browser.wait(0.3)
    assert reads() == before + 4
    browser.wait(2.2)
    assert reads() == before + 5, 'one loop'


def the_page_comes_back_after_a_restart(browser, server):
    """Any answer counts, also a fault (6.7)."""
    Page(browser, server, '/system')
    browser.click('Restart…')
    browser.run("{ const set = setTimeout; window.setTimeout = (run, ms) => set(run, ms / 20); } window.old = true")
    server.change({'refuses': {'/system-status': 500}})
    browser.click('Restart', 'button', -1)
    wait_for(browser, "!window.old")


CHOOSE_BACKUP = """(() => { const files = new DataTransfer(); files.items.add(new File([%r], 'backup.json')); const field = document.querySelector('input[type=file]');
  field.files = files.files; field.dispatchEvent(new Event('change')); })()"""


def restore_sends_the_file_as_it_is(browser, server):
    last_message = "[...document.querySelectorAll('.message')].at(-1)?.textContent"
    server.fixes = True
    Page(browser, server, '/system', changes={'settings': {'dispActBrightness': 7}})
    browser.run(CHOOSE_BACKUP % 'hello')
    wait_for(browser, "document.querySelector('dialog')")
    browser.click('Cancel')
    browser.run(CHOOSE_BACKUP % 'hello')
    wait_for(browser, "document.querySelector('dialog')")
    browser.click('Restore', 'button', -1)
    wait_for(browser, last_message)
    reason = browser.run("(() => { try { return JSON.parse('hello'); } catch (error) { return error.message; } })()")  # each browser words it differently
    assert browser.run(last_message) == f'Restore failed — {reason}', browser.run(last_message)
    browser.run(CHOOSE_BACKUP % ('x' * 65537))
    assert browser.run(last_message) == 'The file is larger than 64 KB' and saved(server) == []
    browser.run("window.bodies = []; { const real = fetch; window.fetch = (address, options) => { if (options?.body) bodies.push(options.body); return real(address, options); }; }")
    browser.run(CHOOSE_BACKUP % '{ "chMin":  40 }')
    wait_for(browser, "document.querySelector('dialog')")
    browser.click('Restore', 'button', -1)
    wait_for(browser, "window.bodies.length")
    assert browser.run('bodies') == ['{ "chMin":  40 }'], 'byte for byte'
    wait_for(browser, last_message + " === 'Configuration restored'")
    wait_for(browser, "!window.bodies")  # loaded again (B97)


def restore_tells_what_was_left_out(browser, server):
    """Decision 53: the thermostat names skipped values and an unprotected page behind its OK; this stays until it is closed."""
    remarks = 'Skipped, because the value cannot be used: pidKp, tz. This page is not protected until a password is set'
    server.fixes = True
    for close in ('OK', 'Close'):
        Page(browser, server, '/system', changes={'restored': f'OK. {remarks}'})
        browser.run(CHOOSE_BACKUP % '{}')
        wait_for(browser, "document.querySelector('dialog')")
        browser.run('window.old = true')
        browser.click('Restore', 'button', -1)
        wait_for(browser, "document.querySelector('.dialog-title')?.textContent === 'Configuration restored'")
        assert browser.run("document.querySelector('.dialog-text').textContent") == remarks
        browser.wait(2)
        assert browser.run('window.old'), 'not loaded again before the person has read it'
        browser.click(close, 'button')
        wait_for(browser, '!window.old')


def the_same_backup_can_be_chosen_again(browser, server):
    """B156, with a real file: the browser reports no change if the field still holds the same one."""
    with tempfile.NamedTemporaryFile(suffix='.json') as file:
        choose = lambda: browser.call('DOM.setFileInputFiles', files=[file.name], objectId=browser.call('Runtime.evaluate', expression="document.querySelector('input[type=file]')")['result']['objectId'])
        for contents, happened, close in (('{}', "document.querySelector('dialog')", 'Cancel'), ('x' * 65537, "document.querySelector('.message')", None)):
            Path(file.name).write_text(contents)
            for server.fixes in (True, False):
                Page(browser, server, '/system')
                choose()
                wait_for(browser, happened)
                if close:
                    browser.click(close)
                else:
                    browser.run("document.querySelector('.message').remove()")
                held = browser.run("document.querySelector('input[type=file]').files.length")
                assert held == (0 if server.fixes else 1), f'fixes {server.fixes}: the field holds {held} files'
                if server.fixes:
                    choose()
                    wait_for(browser, happened)
        Path(file.name).write_text('no JSON')
        for server.fixes in (True, False):
            Page(browser, server, '/system')
            choose()
            wait_for(browser, "document.querySelector('dialog')")
            browser.click('Restore', 'button', -1)
            wait_for(browser, "document.querySelector('.message')")
            assert browser.run("document.querySelector('input[type=file]').files.length") == 0, 'empty after every restore that was tried, also in the original'


def boost_as_a_person_wants_it(browser, server):
    """F07: two settings; the button shows them and leaves the numbers to the thermostat."""
    line = "document.querySelector('[data-hold=boost] .quick-line').textContent"
    server.fixes = True
    Page(browser, server, '/heating')
    browser.run('for (const section of document.querySelectorAll("details")) section.open = true')
    browser.fill('Boost: warmer by', '1.5')
    browser.fill('Boost: duration', '90')
    browser.click('Save changes')
    assert saved(server) == [{'boostDelta': 1.5, 'boostMinutes': 90}], saved(server)
    browser.open(server.address + '/')
    assert browser.run(line) == '+1.5° · 1 h 30 min', browser.run(line)
    server.change({'settings': {'boostDelta': 3}})  # on another device
    browser.run("document.dispatchEvent(new Event('visibilitychange'))")  # the page comes back into view
    wait_for(browser, line + " === '+3° · 1 h 30 min'")
    server.change({'settings': {'boostDelta': 1.5}})
    browser.run("document.querySelector('[data-hold=boost]').click()")
    wait_for(browser, line + " === '90 min left' || " + line + " === '2 h left'")
    assert saved(server)[1:] == [{'mode': 'boost'}] and browser.run(VALUE) == '22.5°'
    server.fixes = False
    Page(browser, server, '/heating')
    assert not browser.run("document.querySelector('#field-boostDelta')")


def pid_floor_has_its_own_field(browser, server):
    """F10: below Kp and Ki, only with the PID; refused with a reason, also when CH max is lowered; the tuning buttons leave it alone."""
    names = "[...document.querySelectorAll('main .row-label')].filter(label => label.offsetParent).map(label => label.firstChild.textContent)"
    problems = "[...document.querySelectorAll('.row-problem:not([hidden])')].map(problem => problem.textContent)"
    floor, highest = 'PID floor 0 = none', 'CH setpoint max 0 = no limit'
    server.fixes = True
    Page(browser, server, '/heating', changes={'settings': {'heatingAlgorithm': 0, 'chMax': 45}})
    shown = browser.run(names)
    assert shown[shown.index('Integral gain (Ki)') + 1] == 'PID floor', shown
    for value, problem in (('5', 'Enter 0 for none, or at least 10'), ('61', 'Enter a number from 0 to 60'), ('41', 'At most 40 °C: it has to be 5 °C or more below CH setpoint max (45 °C)')):
        browser.fill(floor, value)
        browser.click('Save changes')
        assert browser.run(problems) == [problem] and saved(server) == [], f'{value}: {browser.run(problems)}, {saved(server)}'
    browser.fill(floor, '37')
    browser.click('Gentle')
    browser.click('Save changes')
    assert saved(server) == [{'pidKp': 10, 'pidKi': 0.003, 'pidFloor': 37}], saved(server)
    browser.fill(highest, '41')  # leaves the stored floor no room
    browser.click('Save changes')
    assert browser.run(problems) == ['At most 36 °C: it has to be 5 °C or more below CH setpoint max (41 °C)'] and len(saved(server)) == 1
    browser.fill(floor, '36')
    browser.click('Save changes')
    assert saved(server)[1:] == [{'pidFloor': 36, 'chMax': 41, 'chMin': 0}], saved(server)
    Page(browser, server, '/heating', changes={'settings': {'heatingAlgorithm': 1, 'chMax': 45, 'pidFloor': 37}})
    assert 'PID floor' not in browser.run(names), browser.run(names)
    browser.fill(highest, '41')  # without the PID the floor does nothing
    browser.click('Save changes')
    assert len(saved(server)) == 1, 'saved'
    server.fixes = False
    Page(browser, server, '/heating', changes={'settings': {'heatingAlgorithm': 0}})
    assert 'PID floor' not in browser.run(names), browser.run(names)


def the_start_values_of_the_pid(browser, server):
    """Decision 89: PID comes first; "Standard" fills the floor too; a floor that nobody has set makes way for a lower CH max, and the page says so."""
    chosen = "[...document.querySelectorAll('[role=radio]')].map(choice => choice.textContent.slice(0, 6))"
    hint = "[...document.querySelectorAll('main .row')].find(row => row.querySelector('.row-label')?.firstChild.textContent === 'PID floor').querySelector('.row-hint').textContent"
    floor, highest = 'PID floor 0 = none', 'CH setpoint max 0 = no limit'
    values = "['pidFloor', 'chMax'].map(name => document.getElementById(`field-${name}`).value)"
    server.fixes = True
    Page(browser, server, '/heating', changes={'settings': {'heatingAlgorithm': 0}})
    assert browser.run(chosen)[:4] == ['PIDRec', 'Hybrid', 'Heatin', 'Consta'], browser.run(chosen)
    width = "[...document.querySelectorAll('main .row-label')].find(label => label.firstChild.textContent === 'Quick tuning').getBoundingClientRect().width"
    assert browser.run(width) > 250, 'the three buttons squeeze the text on a phone'
    browser.click('Standard')
    browser.click('Save changes')
    assert saved(server) == [{'pidKp': 20, 'pidKi': 0.005, 'pidFloor': 25}], saved(server)
    browser.fill(highest, '28')
    lowered = 'Lowered to 23 °C, because it has to be 5 °C or more below CH setpoint max'
    assert browser.run(values) == ['23', '28'] and lowered in browser.run(hint), (browser.run(values), browser.run(hint))
    browser.fill(highest, '40')
    assert browser.run(values) == ['25', '40'] and 'Lowered' not in browser.run(hint), (browser.run(values), browser.run(hint))
    browser.fill(highest, '28')
    browser.click('Save changes')
    assert saved(server)[1:] == [{'pidFloor': 23, 'chMax': 28, 'chMin': 0}], saved(server)
    server.fixes = False
    Page(browser, server, '/heating', changes={'settings': {'heatingAlgorithm': 0}})
    assert browser.run(chosen)[0] == 'Hybrid' and 'Standard' not in browser.run('document.body.textContent')


def radio_buttons_follow_the_arrow_keys(browser, server):
    Page(browser, server, '/heating')
    chosen = "document.querySelector('[role=radio][aria-checked=true]').textContent.split(' ')[0]"
    stops = "document.querySelectorAll('[role=radio][tabindex=\"0\"]').length"
    browser.run("document.querySelector('[role=radio][tabindex=\"0\"]').focus()")
    seen = []
    for key in ('ArrowDown', 'ArrowRight', 'ArrowDown', 'ArrowUp', 'Enter', 'Home'):
        browser.press(key)
        seen.append(browser.run(chosen)[:7])
    assert seen == ['Heating', 'Constan', 'HybridB', 'Constan', 'Constan', 'Constan'], seen
    assert browser.run(stops) == 1


def heating_reads_every_eight_seconds(browser, server):
    Page(browser, server, '/heating')
    assert browser.run('timers') == [8000], browser.run('timers')


def packed_styles_have_the_same_rules(browser, server):
    """Only comments are missing in the style sheets as they are sent. The scripts: packed.test.js."""
    open_page(browser, server, '/')
    read = 'const sheet = new CSSStyleSheet(); sheet.replaceSync(%s); return [...sheet.cssRules].map(rule => rule.cssText);'
    sheets = sorted((PAGE / 'css').glob('*.css'))
    assert len(sheets) > 5
    for sheet in sheets:
        written, sent_text = sheet.read_text(), (server.folder / 'css' / sheet.name).read_text()
        rules, as_sent = (browser.run(f'(() => {{ {read % json.dumps(text)} }})()') for text in (written, sent_text))
        assert rules and rules == as_sent, sheet.name
        assert len(sent_text) < len(written) or '\n/*' not in written, f'{sheet.name}: still has its comments'


TESTS = [
    packed_styles_have_the_same_rules,
    finger_turns_the_knob_without_scrolling, finger_beside_the_knob_scrolls, press_on_the_knob_changes_nothing, press_on_the_ring_sets_the_value,
    nothing_is_sent_at_a_limit, manual_starts_with_a_water_temperature,
    measured_value_is_unknown_after_a_change_to_manual, another_mode_during_a_drag, manual_right_after_another_change, a_drag_keeps_its_value,
    offline_ends_a_drag, a_silent_thermostat_is_offline, clicks_pass_through_messages, tabs_with_the_keyboard,
    own_target_wins_for_two_and_a_half_seconds, messages_add_no_listeners, reads_and_reconnects_after_the_right_time, focus_spot, spoken_line_follows_messages, water_dial_shows_no_fault, water_dial_takes_the_range_of_the_boiler, the_range_changes_during_a_drag, a_hold_without_the_time_says_what_is_left,
    only_the_pressed_hold_is_blocked, tiles_without_unit_until_the_first_answer, times_of_the_house, tiles_are_pale_without_a_boiler, a_missed_answer_moves_nothing,
    an_incomplete_message_changes_nothing, wrong_number_is_not_sent,
    a_wrong_number_in_a_closed_section_is_shown, curve_handles, finger_moves_a_handle, design_text_stays_until_the_next_change, discard_forgets_the_picked_thermometer, long_topics_break,
    scan_joins_one_that_runs, thermometers_appear_as_they_are_found, a_scan_starts_with_the_click, warning_follows_a_save_at_once, a_lock_needs_a_password, a_password_can_be_too_long, a_save_refused_in_part,
    system_loads_again_after_a_reset, live_refresh_can_be_switched_off, the_page_comes_back_after_a_restart,
    restore_sends_the_file_as_it_is, restore_tells_what_was_left_out, the_same_backup_can_be_chosen_again, boost_as_a_person_wants_it, pid_floor_has_its_own_field, the_start_values_of_the_pid, radio_buttons_follow_the_arrow_keys, heating_reads_every_eight_seconds, *PAGE_TESTS, *CORE_TESTS, *EXTRAS_TESTS, *BURNER_TESTS, *FAULT_TESTS, *HINT_TESTS, *SCHEDULE_TESTS, *UPDATE_TESTS,
]


def with_fixes(test):
    """A test for real servers, against the simulated thermostat."""
    def run(browser, server):
        server.fixes = True
        server.load('normal')
        test(browser, SimpleNamespace(address=server.address, clock_s=PAGE_CLOCK))
    run.__name__ = test.__name__
    return run


def run_tests(tests, browser, server):
    failed = 0
    for test in tests:
        started, server.fixes = time.monotonic(), False
        try:
            test(browser, server)
            print(f'ok      {test.__name__} ({time.monotonic() - started:.1f} s)', flush=True)
        except (AssertionError, BrowserError) as error:
            failed += 1
            print(f'FAILED  {test.__name__}: {error}', flush=True)
    print(f'{len(tests) - failed} of {len(tests)} passed')
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description='Uses the web page in a real browser.')
    parser.add_argument('--address', help=f'a real web server on this computer: http://{THIS_COMPUTER}:PORT')
    parser.add_argument('--times', type=int, default=1, help='repeat each test, to find one that fails only sometimes')
    parser.add_argument('tests', nargs='*', metavar='TEST', help='only these')
    wanted = parser.parse_args()
    tests = REAL_SERVER_TESTS if wanted.address else [*TESTS, *map(with_fixes, SERVER_TESTS)]
    if unknown := set(wanted.tests) - {test.__name__ for test in tests}:
        parser.error('no such test: ' + ', '.join(sorted(unknown)))
    tests = [test for test in tests if not wanted.tests or test.__name__ in wanted.tests for _ in range(wanted.times)]
    if wanted.address:
        if urlsplit(wanted.address).hostname != THIS_COMPUTER:  # never a thermostat in the house: the tests change settings
            parser.error(f'--address takes only http://{THIS_COMPUTER}:PORT')
        with Browser(NOTHING_ELSE) as browser:
            return run_tests(tests, browser, SimpleNamespace(address=wanted.address.rstrip('/'), clock_s=time.time()))
    isolate()  # no network but the simulated thermostat
    with page_as_sent(PAGE) as folder:
        server = MockServer(folder, clock=lambda: PAGE_CLOCK)
        server.start()
        try:
            with Browser() as browser:
                return run_tests(tests, browser, server)
        finally:
            server.stop()


if __name__ == '__main__':
    sys.exit(main())
