"""Part of browser_test.py: what a real web server has to do for the page. Runs against the simulated thermostat too, but for the headers and the state of the outside temperature.

With --address against a real server, for example the firmware in the emulator. These tests change settings and put them back; after a failure
the server may be left changed or locked with PASSWORD. They need only its address, no control over its state."""
import json

from browser import BrowserError
from browser_test_pages import wait_for
from page_cases import TIME_ZONE

PHONE = (390, 844, 2, False)
PATIENCE_S = 30  # an emulated chip is slow
PASSWORD = 'pass word "1"'
ADDRESSES = ('/', '/heating', '/config', '/dhw', '/fwupdate', '/schedule', '/sensor', '/connect', '/system', '/algo', '/login')
# One field of every page with settings, and a value it does not have yet.
NUMBERS = (('/heating', 'Boost: duration', '95'), ('/system', 'Dim after', '35'), ('/algo', 'Minimum off time', '360'),
           ('/sensor', 'Fault: readings to tolerate', '4'), ('/connect', 'HA state period', '7'))
# Empty until the page has built itself.
VALUE = "(document.querySelector('.dial-value')?.textContent ?? '')"
BOOST = "(document.querySelector('[data-hold=boost] .quick-line')?.textContent ?? '')"
MODE = "document.querySelector('.dial-mode[aria-pressed=true]')?.dataset.mode"
OPEN_SECTIONS = "for (const section of document.querySelectorAll('details')) section.open = true"
CATCH_ERRORS = "window.problems = []; for (const kind of ['error', 'unhandledrejection']) addEventListener(kind, event => problems.push(String(event.message ?? event.reason ?? event.target?.src)), true);"
REFUSED = "performance.getEntriesByType('resource').filter(file => file.responseStatus >= 400).map(file => `${file.responseStatus} ${file.name}`)"
HEADERS = """(async () => { const answer = await fetch(%r, { cache: 'no-store' }); await answer.text();
  return [answer.status, answer.headers.get('cache-control') ?? '', answer.headers.get('content-encoding') ?? '', answer.headers.get('content-type') ?? '']; })()"""


def visit(browser, server, address, fresh=True):
    if fresh:
        browser.new_page(*PHONE, server.clock_s, TIME_ZONE)
        browser.call('Page.addScriptToEvaluateOnNewDocument', source=CATCH_ERRORS)
    browser.open(server.address + address)


def wait_for_control(browser, name):
    for _ in range(PATIENCE_S * 2):
        browser.run(OPEN_SECTIONS)
        try:
            return browser.find(name)
        except BrowserError:
            browser.wait(0.5)
    raise AssertionError(f'not on the page within {PATIENCE_S} s: "{name}"')


def number_in(browser, name):
    wait_for_control(browser, name)
    return next(str(item['value']) for item in browser.controls() if item['role'] == 'spinbutton' and item['name'].startswith(name))


def save(browser, button='Save changes'):
    browser.click(button)
    wait_for(browser, "document.querySelectorAll('.message').length > 0 || location.pathname === '/login'", PATIENCE_S)  # a new password leads there at once
    messages = browser.run("[...document.querySelectorAll('.message[data-tone=error]')].map(message => message.textContent)")
    assert not messages, messages


def visit_heating(browser, server):
    """Home while heating: a new unit starts in "Off", where the dial shows no number and Boost is not there. Returns the mode it had."""
    visit(browser, server, '/')
    wait_for(browser, f'Boolean({MODE})', PATIENCE_S)
    before = browser.run(MODE)
    choose_mode(browser, 'heat')
    wait_for(browser, f'/[0-9]/.test({VALUE}) && /[0-9]/.test({BOOST})', PATIENCE_S)
    return before


def choose_mode(browser, mode):
    if browser.run(MODE) == mode:
        return
    browser.run(f"document.querySelector('.dial-mode[data-mode={mode}]').click()")
    wait_for(browser, f'{MODE} === {mode!r}', PATIENCE_S)
    browser.wait(3)  # by then it has been sent and answered


def every_page_loads(browser, server):
    for address in ADDRESSES:
        visit(browser, server, address)
        wait_for(browser, "document.readyState === 'complete' && document.querySelector('main')?.children.length", PATIENCE_S)
        browser.settle()
        found = browser.run(f'[...problems, ...{REFUSED}]')
        assert not found, f'{address}: {found}'


def live_values_arrive(browser, server):
    choose_mode(browser, visit_heating(browser, server))


def target_is_kept(browser, server):
    mode = visit_heating(browser, server)
    before = browser.run(VALUE)
    browser.click('Lower target')
    after = browser.run(VALUE)
    assert after != before, 'the button changes the target'
    browser.wait(3)  # by then it has been sent
    visit(browser, server, '/')
    wait_for(browser, f'{VALUE} === {after!r}', PATIENCE_S)
    browser.click('Raise target')
    wait_for(browser, f'{VALUE} === {before!r}', PATIENCE_S)
    browser.wait(3)
    choose_mode(browser, mode)


def boost_starts_and_ends(browser, server):
    """The target rises and comes back. The time left is told also without the time of day, as in an emulator without internet (`holdLeft`, B37)."""
    mode = visit_heating(browser, server)
    wait_for(browser, f"{BOOST}.startsWith('+')", PATIENCE_S)
    target = browser.run(VALUE)
    browser.run("document.querySelector('[data-hold=boost]').click()")
    try:
        wait_for(browser, f"{BOOST}.endsWith(' left')", PATIENCE_S)
        wait_for(browser, f"parseFloat({VALUE}) > parseFloat({target!r})", PATIENCE_S)
    finally:
        if browser.run("document.querySelector('[data-hold=boost]').getAttribute('aria-pressed')") == 'true':  # else the next tests find it
            browser.run("document.querySelector('[data-hold=boost]').click()")
    wait_for(browser, f"{BOOST}.startsWith('+') && {VALUE} === {target!r}", PATIENCE_S)
    choose_mode(browser, mode)


def numbers_are_stored(browser, server):
    for address, name, new in NUMBERS:
        visit(browser, server, address)
        old = number_in(browser, name)
        assert old != new, f'{address}: "{name}" is {new} already; choose another number for the test'
        for number in (new, old):
            browser.fill(name, number)
            save(browser)
            visit(browser, server, address)
            assert number_in(browser, name) == number, f'{address}: "{name}" is {number_in(browser, name)} after saving {number}'


def schedule_is_stored(browser, server):
    def is_on():
        wait_for_control(browser, 'Weekly schedule')
        return next(item['checked'] for item in browser.controls() if item['role'] == 'switch' and item['name'].startswith('Weekly schedule'))

    visit(browser, server, '/schedule')
    before = is_on()
    for wanted in ('false' if before == 'true' else 'true', before):
        browser.click('Weekly schedule', 'switch')
        save(browser, 'Save schedule')
        visit(browser, server, '/schedule')
        assert is_on() == wanted, f'switch is {is_on()} after saving {wanted}'


def outside_state_is_told(browser, server):
    """What the heating curve works with (03c, 3c-9; decision 65), for the boiler's sensor and for the vendor's service. Without a boiler that is "none" and "assumed"."""
    visit(browser, server, '/')
    ask = "Promise.all(['/system-status', '/config-thermostat-state', '/config-state'].map(address => fetch(address).then(answer => answer.json())))"
    before = {name: browser.run(ask)[2][name] for name in ('heatingAlgorithm', 'outsideSource')}
    sentences = {'none': 'The outside temperature is missing.', 'assumed': 'Heating goes on as at 0 °C.', 'last': 'Heating goes on with the last value,'}
    try:
        for source, possible in ((1, ('live', 'none')), (3, ('live', 'last', 'assumed'))):
            store(browser, {'heatingAlgorithm': 1, 'outsideSource': source})
            browser.wait(5)  # several passes of the control
            status, live, settings = browser.run(ask)
            assert settings['outsideSource'] == source, f'source {source} was saved, {settings["outsideSource"]} is stored'
            told = [(answer.get('curveOutsideState'), answer.get('curveOutsideTemp'), answer.get('outsideTemp')) for answer in (status, live)]
            assert told[0][0] == told[1][0], f'source {source}: /system-status and /config-thermostat-state differ: {told}'
            state, value, measured = told[0]
            assert state in possible, f'source {source}: {told[0]}, expected one of {possible}'
            assert (value is None) == (state == 'none') and (measured is None) == (state != 'live'), f'source {source}: state, value of the curve, outside temperature: {told[0]}'
            visit(browser, server, '/')
            banners = "[...document.querySelectorAll('.banner')].filter(banner => !banner.hidden).map(banner => banner.textContent).join(' ')"
            if state == 'live':
                wait_for(browser, f'/[0-9]/.test({VALUE})', PATIENCE_S)
                assert not any(sentence in browser.run(banners) for sentence in sentences.values()), browser.run(banners)
            else:
                wait_for(browser, f'{banners}.includes({sentences[state]!r})', PATIENCE_S)
    finally:
        store(browser, before)


def store(browser, settings):
    status = browser.run(f"fetch('/save-config', {{ method: 'POST', headers: {{ 'Content-Type': 'application/json' }}, body: JSON.stringify({json.dumps(settings)}) }}).then(answer => answer.status)")
    assert status == 200, f'/save-config {settings}: {status}'


def password_protects(browser, server):
    visit(browser, server, '/system')
    wait_for_control(browser, 'Protect this interface')
    browser.click('Protect this interface', 'switch')
    wait_for_control(browser, 'Device password')
    browser.fill('Device password', PASSWORD)
    save(browser)
    visit(browser, server, '/system')
    wait_for(browser, "location.pathname === '/login'", PATIENCE_S)
    status = browser.run("fetch('/config-state').then(answer => answer.status)")
    assert status == 401, f'/config-state without signing in: {status}'
    for password, expected in (('wrong', "document.body.textContent.includes('Wrong password')"), (PASSWORD, "location.pathname !== '/login'")):
        wait_for_control(browser, 'Device password')
        browser.fill('Device password', password)
        browser.click('Sign in', 'button')
        wait_for(browser, expected, PATIENCE_S)
    visit(browser, server, '/system', fresh=False)
    wait_for_control(browser, 'Protect this interface')
    browser.click('Protect this interface', 'switch')
    save(browser)
    visit(browser, server, '/system')
    wait_for_control(browser, 'Protect this interface')


def files_have_the_right_headers(browser, server):
    """Pages are asked for again each time; everything below /a/VERSION/ may be kept, so another version must not answer."""
    visit(browser, server, '/')
    wait_for(browser, "document.querySelector('main')?.children.length", PATIENCE_S)
    files = browser.run("performance.getEntriesByType('resource').map(file => new URL(file.name).pathname).filter(path => path.startsWith('/a/'))")
    assert files, 'the page names its files below /a/VERSION/'
    for file in dict.fromkeys(files):
        status, cache, packing, kind = browser.run(HEADERS % file)
        assert status == 200 and 'immutable' in cache, f'{file}: {status}, Cache-Control: {cache}'
        assert packing == 'gzip' or not file.endswith(('.js', '.css')), f'{file}: not packed'
        assert kind.startswith(('text/javascript', 'application/javascript')) or not file.endswith('.js'), f'{file}: {kind}'
    status, cache, _, kind = browser.run(HEADERS % '/')
    assert (status, cache) == (200, 'no-cache') and kind.startswith('text/html'), f'/: {status}, {cache}, {kind}'
    other = '/a/another-version/' + files[0].split('/', 3)[3]
    assert browser.run(HEADERS % other)[0] == 404, f'{other} must not answer with the present file'


SERVER_TESTS = [every_page_loads, live_values_arrive, target_is_kept, boost_starts_and_ends, numbers_are_stored, schedule_is_stored, password_protects]
REAL_SERVER_TESTS = [*SERVER_TESTS, outside_state_is_told, files_have_the_right_headers]
