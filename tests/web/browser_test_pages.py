"""Part of browser_test.py: Schedule, Sign in, Firmware update and Wi-Fi setup, above all what happens while an answer is awaited (spec 03e, 6.3, 6.9)."""
import json

from browser import BrowserError
from page_cases import PAGE_CLOCK, TIME_ZONE

PHONE = (390, 844, 2, False)
# Requests to one address wait in window.waiting until answer() is called.
HOLD_ANSWERS = """window.waiting = []; { const real = window.fetch; window.fetch = (address, options) => address !== '%s' ? real(address, options)
  : new Promise(done => waiting.push({ body: options?.body, done })); }
window.answer = (status, text) => waiting.shift().done(new Response(text, { status }));"""
CHOOSE_FILE = """(() => { const files = new DataTransfer(); files.items.add(new File([new Uint8Array(100)], 'stm32.bin'));
  document.getElementById('image').files = files.files; })()"""
NOTICES = "[...document.querySelectorAll('.banner')].filter(banner => banner.checkVisibility()).map(banner => banner.querySelector('.banner-text').textContent)"  # those that a person sees
MESSAGES = "[...document.querySelectorAll('.message')].map(message => message.textContent)"
FAST = "{ const real = setTimeout; window.setTimeout = (run, ms, ...values) => real(run, ms / 10, ...values); }"  # ten times as fast
SETUP_MESSAGE = "document.getElementById('message').hidden ? '' : document.getElementById('message').textContent"


def open_page(browser, server, address, scenario='normal', changes=None, hold=None):
    server.load(scenario)
    if changes:
        server.change(changes)
    browser.new_page(*PHONE, PAGE_CLOCK, TIME_ZONE)
    browser.open(server.address + address)
    if hold:
        browser.run(HOLD_ANSWERS % hold)


def answer(browser, status, text):
    browser.run(f'answer({status}, {text!r})')
    browser.settle()


def wait_for(browser, script, seconds=8):
    for _ in range(seconds * 10):
        try:
            if browser.run(f'Boolean({script})'):
                return
        except BrowserError as error:
            if 'navigated' not in str(error):  # the page has just loaded itself again, which some tests wait for
                raise
        browser.wait(0.1)
    raise AssertionError(f'not within {seconds} s: {script}')


def press_enter(browser):
    """With its character, without which a browser does not send a form."""
    for kind, text in (('keyDown', {'text': '\r'}), ('keyUp', {})):
        browser.call('Input.dispatchKeyEvent', type=kind, key='Enter', code='Enter', windowsVirtualKeyCode=13, **text)
    browser.settle()


def is_blocked(browser, text):
    blocked = browser.run(f"[...document.querySelectorAll('button')].find(button => button.textContent === {text!r})?.disabled ?? null")
    assert blocked is not None, f'no button "{text}"'
    return blocked


def sent(server, address):
    return [request['body'] for request in server.requests if request['kind'] == 'POST' and request['target'] == address]


def one_upload_at_a_time(browser, server):
    open_page(browser, server, '/fwupdate', hold='/fw-upload-stm')
    browser.run(CHOOSE_FILE)
    for status, text, message in ((500, 'Invalid request body size', 'Upload failed — Invalid request body size'), (500, '', 'Upload failed — HTTP 500'),
                                  (200, 'File uploaded successfully', 'Co-processor flashed')):
        browser.click('Upload…')
        browser.click('Flash', 'button', -1)
        assert is_blocked(browser, 'Upload…'), 'blocked while the upload runs'
        browser.run("[...document.querySelectorAll('button')].find(button => button.textContent === 'Upload…').click()")
        browser.settle()
        assert browser.run("[waiting.length, document.querySelectorAll('dialog').length]") == [1, 0], 'no second upload and no second question'
        answer(browser, status, text)
        assert not is_blocked(browser, 'Upload…')
        assert browser.run(MESSAGES)[-1] == message, browser.run(MESSAGES)


def progress_stays_within_its_limits(browser, server):
    text = "document.querySelector('.progress + .row-value').textContent"
    for ota, wanted in (('run:150:abc', '100%'), ('run:-3:abc', 'Starting…'), ('fail:0:abc\n', 'Failed'), ('done\n', 'Restarting…')):
        open_page(browser, server, '/fwupdate', changes={'ota': ota})
        assert browser.run(text) == wanted, f'{ota!r}: {browser.run(text)}'


def password_as_it_stands_in_the_field(browser, server):
    open_page(browser, server, '/login', 'login on')
    press_enter(browser)
    assert sent(server, '/login') == [], 'an empty field is not sent'
    browser.run("document.getElementById('password').value = 'filled in'")  # as a password manager may do it: without an event
    browser.click('Sign in')
    browser.wait(0.5)
    assert sent(server, '/login') == [{'password': 'filled in'}], sent(server, '/login')


def old_error_goes_with_a_new_attempt(browser, server):
    open_page(browser, server, '/login', 'login on', hold='/login')
    banner = "document.querySelector('.banner')?.checkVisibility() ?? false"
    browser.fill('Device password', 'wrong')
    for _ in range(2):
        browser.click('Sign in')
        assert not browser.run(banner), 'no old error during an attempt'
        assert is_blocked(browser, 'Sign in')
        answer(browser, 401, '{}')
        assert browser.run(banner) and not is_blocked(browser, 'Sign in')


def enter_connects(browser, server):
    open_page(browser, server, '/', 'first start')
    for name, wanted in (('', []), ('HomeNet', [{'ssid': 'HomeNet', 'password': ''}])):
        browser.fill('Network name (SSID)', name)
        press_enter(browser)
        assert sent(server, '/api/configure') == wanted, sent(server, '/api/configure')


def scan_leaves_the_connection_alone(browser, server):
    open_page(browser, server, '/', 'first start', changes={'setup': {'progress': [{'state': 'connecting'}]}})
    names = "document.getElementById('networks').checkVisibility()"
    browser.click('Scan for networks')
    browser.fill('Network name (SSID)', 'HomeNet')
    browser.click('Connect')
    browser.run(HOLD_ANSWERS % '/api/scan')
    assert browser.run(names)
    browser.click('Scan for networks')
    assert is_blocked(browser, 'Scanning...') and not browser.run(names), 'the old list goes'
    assert browser.run(SETUP_MESSAGE) == 'Connecting to HomeNet...', browser.run(SETUP_MESSAGE)
    answer(browser, 200, '[]')
    assert browser.run(SETUP_MESSAGE) == 'Connecting to HomeNet...' and browser.run(names)
    browser.click('Scan for networks')
    answer(browser, 503, '[]')
    assert browser.run(SETUP_MESSAGE).startswith('Scan failed: the thermostat could not scan'), browser.run(SETUP_MESSAGE)


def links_only_for_known_addresses(browser, server):
    for state, wanted in (('{"state":"connected","ip":"192.0.2.23"}', ['http://192.0.2.23/']), ('{"state":"connected","ip":"","host":"ot3.local"}', ['http://ot3.local/']),
                          ('{"state":"connected"}', [])):
        open_page(browser, server, '/', 'first start', hold='/api/status')
        browser.fill('Network name (SSID)', 'HomeNet')
        browser.click('Connect')
        browser.wait(1.7)
        answer(browser, 200, state)
        assert browser.run("[...document.querySelectorAll('a')].map(link => link.href)") == wanted, state
        assert browser.run("document.querySelector('.quiet') !== null") == bool(wanted), 'a search only with an address'


def refusal_without_a_reason(browser, server):
    open_page(browser, server, '/', 'first start', hold='/api/configure')
    browser.fill('Network name (SSID)', 'HomeNet')
    browser.click('Connect')
    answer(browser, 200, '{"success":false}')
    assert browser.run(SETUP_MESSAGE) == 'Error: unknown', browser.run(SETUP_MESSAGE)


def time_typed_with_keys(browser, server):
    """B101: the row stays until the focus leaves it; a taken time gives way to the old one. With our fixes, which are off elsewhere."""
    server.fixes = True
    try:
        type_times(browser, server)
    finally:
        server.fixes = False


def type_times(browser, server):
    rows = "[...document.querySelectorAll('.time')].map(field => field.value)"
    for typed, wanted in (('1145p', ['09:00', '17:00', '22:30', '23:45']), ('0900a', ['06:30', '09:00', '17:00', '22:30'])):
        open_page(browser, server, '/schedule', 'schedule on')
        browser.call('DOM.focus', backendNodeId=browser.find('Time'))
        for key in typed:
            browser.press(key)
        browser.settle()
        assert browser.run("document.activeElement === document.querySelector('.time')"), 'the first row keeps the focus'
        browser.click_at(5, 5)
        browser.settle()
        assert browser.run(rows) == wanted, browser.run(rows)
        browser.click('Increase')  # what is sent must be what is seen
        browser.click('Save schedule')
        times = [point['t'] for point in json.loads(sent(server, '/save-schedule')[0]['skd'])['mo']]
        assert times == wanted, times


def schedule_stays_open_after_saving(browser, server):
    """B128: the message can be read and the day stays. A change made while it was saved is kept (B136)."""
    try:
        for server.fixes in (True, False):
            open_page(browser, server, '/schedule', 'schedule on', hold='/save-schedule')
            browser.click('Wed', 'button')
            browser.click('Increase')
            browser.click('Save schedule')
            wait_for(browser, 'waiting.length')
            browser.click('Weekly schedule', 'switch')
            answer(browser, 200, 'OK')
            shown = browser.run("[document.querySelector('.day[aria-pressed=true] span').textContent, document.querySelector('.switch').ariaChecked]")
            assert (shown, browser.run(MESSAGES)) == ((['Wed', 'false'], ['Schedule saved']) if server.fixes else (['Mon', 'true'], [])), f'fixes {server.fixes}: {shown}'
    finally:
        server.fixes = False


def schedule_keeps_what_was_sent(browser, server):
    """Decision 35: saved, but not to be read again, or changed while it was read: the page stays as it is."""
    state = """[document.querySelector('.day[aria-pressed=true] span')?.textContent, document.querySelector('.point [aria-valuenow]')?.textContent,
      document.querySelector('.switch')?.ariaChecked, [...document.querySelectorAll('.banner')].filter(banner => banner.checkVisibility()).length]"""
    server.fixes = True
    try:
        for status, change, enabled in ((500, False, 'true'), (200, True, 'false')):
            open_page(browser, server, '/schedule', 'schedule on', hold='/schedule-state')
            browser.click('Wed', 'button')
            browser.click('Increase')
            wanted = browser.run(state)
            browser.click('Save schedule')
            answer(browser, 200, json.dumps(server.thermostat['schedule']))  # the comparison before the saving (B188)
            wait_for(browser, 'waiting.length')
            if change:
                browser.click('Weekly schedule', 'switch')
            answer(browser, status, '{"enabled": true, "tz_id": 1, "schedule": {}}')
            assert browser.run(state) == [*wanted[:2], enabled, 0] and None not in wanted, f'{status}: {wanted}, {browser.run(state)}'
            assert browser.run(MESSAGES) == ['Schedule saved']
    finally:
        server.fixes = False


def login_tells_faults(browser, server):
    """B130: only 401 says something about the password."""
    try:
        for server.fixes in (True, False):
            open_page(browser, server, '/login', 'login on', hold='/login')
            browser.fill('Device password', 'secret')
            for status, wanted in ((401, 'Wrong password — try again'), (429, 'Too many wrong passwords. Try again in 60 s'), (500, 'Sign-in failed — HTTP 500' if server.fixes else 'Wrong password — try again')):
                browser.click('Sign in')
                answer(browser, status, '')
                assert browser.run("document.querySelector('.banner-text').textContent") == wanted, f'fixes {server.fixes}, {status}'
    finally:
        server.fixes = False


def switch_for_the_open_window(browser, server):
    """F06: on if the thermostat does not name it; not there without our additions."""
    switch = "document.querySelector('[role=switch][aria-label=\"Open window detection\"]')?.ariaChecked ?? null"
    try:
        for server.fixes, stored, shown in ((True, {}, 'true'), (True, {'openWindowEn': True}, 'true'), (True, {'openWindowEn': False}, 'false'), (False, {'openWindowEn': True}, None)):
            open_page(browser, server, '/algo', 'hybrid', {'algo': stored})
            assert browser.run(switch) == shown, f'fixes {server.fixes}, {stored}: {browser.run(switch)}'
            if shown:
                browser.click('Open window detection', 'switch')
                browser.click('Save changes')
                assert sent(server, '/save-config') == [{'openWindowEn': shown == 'false'}], sent(server, '/save-config')
    finally:
        server.fixes = False


def heat_pump_hint(browser, server):
    """Judged at each answer, by the type chosen on the page; "Review" goes to Quick setup; closed it stays closed for this session."""
    texts = f'{NOTICES}.map(text => text.slice(0, 34))'
    hint = ['Your boiler can cool or allows at ']
    open_page(browser, server, '/algo', 'hybrid', {'algo': {'hpLikely': True}})
    assert browser.run(texts) == hint, browser.run(texts)
    browser.click('Review')
    assert browser.run("[document.getElementById('field-wzAppl').value, document.querySelector('.flash') !== null]") == ['Heat pump', True]
    browser.choose('Appliance type', 'Heat pump')
    assert browser.run(texts) == hint, 'until the next answer'
    browser.wait(5.5)
    assert browser.run(texts) == [], browser.run(texts)
    browser.click('Discard')
    browser.wait(5.5)
    assert browser.run(texts) == hint
    browser.click('Dismiss')
    browser.open(server.address + '/algo')
    assert browser.run(texts) == [], 'closed for this session'


def profile_that_changes_nothing(browser, server):
    open_page(browser, server, '/algo', 'hybrid')
    for message, tone in (('changed and marked below', 'success'), ('Settings already match', 'info')):
        browser.click('Apply')
        assert browser.run(MESSAGES)[-1].count(message) == 1, browser.run(MESSAGES)
        assert browser.run("[...document.querySelectorAll('.message')].at(-1).dataset.tone ?? 'info'") == tone


def refused_action(browser, server):
    open_page(browser, server, '/algo', 'hybrid', {'refuses': {'/algo-action': 500}})
    browser.click('Reset…')
    browser.click('Reset', 'button', -1)
    browser.wait(0.3)
    assert browser.run(MESSAGES) == ['Action failed'], browser.run(MESSAGES)


def curve_follows_typing(browser, server):
    open_page(browser, server, '/algo', 'hybrid')
    curve = "document.querySelector('.curve-line').getAttribute('points')"
    before = browser.run(curve)
    browser.fill('Flow at −10 °C outside', '40')
    assert browser.run(curve) != before
    browser.fill('Flow at −10 °C outside', '55')
    at_55 = browser.run(curve)
    browser.fill('Flow at −10 °C outside', '')
    assert browser.run(curve) == at_55, 'while the field is empty'


def step_to_the_next_multiple(browser, server):
    week = '{"mo":[{"t":"06:30","v":20.25}]}'
    for button, wanted in (('Increase', '21°'), ('Decrease', '20°')):
        open_page(browser, server, '/schedule', changes={'schedule': {'schedule': week}})
        value = "document.querySelector('[role=spinbutton]').textContent"
        assert browser.run(value) == '20.25°'
        browser.click(button)
        assert browser.run(value) == wanted, browser.run(value)


def closed_storage_is_told(browser, server):
    """B144: a notice on Home says what to do. Settings can be changed meanwhile, and both resets say that they erase more than usual."""
    notices = "[...document.querySelectorAll('main .banner[data-tone=danger]')].map(notice => notice.textContent)"
    for server.fixes, state, count in ((True, 'OK', 0), (False, 'FAILED', 0), (True, 'FAILED', 1)):
        open_page(browser, server, '/', changes={'status': {'nvsStatus': state}, 'room': {'mode': 'off'}})
        found = browser.run(notices)
        assert len(found) == count, f'fixes {server.fixes}, {state}: {found}'
    assert found[0].startswith('The stored settings cannot be read.') and 'use “Reset all settings” there' in found[0], found
    browser.click('Auto (room temp)')
    wait_for(browser, "document.querySelector('.dial').textContent.includes('21')")
    assert server.thermostat['room']['mode'] == 'heat' and len(browser.run(notices)) == 1
    server.change({'live': {'error': 'E1'}})
    wait_for(browser, notices + '.length === 2')
    gap = browser.run("(([one, two]) => two.getBoundingClientRect().top - one.getBoundingClientRect().bottom)(document.querySelectorAll('main .banner'))")
    assert gap == 12, f'{gap} px between the two notices'
    browser.open(server.address + '/heating')
    browser.fill('CH setpoint max', '60')
    browser.click('Save changes')
    assert sent(server, '/save-config') == [{'chMax': 60, 'chMin': server.thermostat['settings']['chMin']}], sent(server, '/save-config')
    for address, press, state, words in (
            ('/system', 'Reset…', 'FAILED', 'the Wi-Fi data too'), ('/system', 'Reset…', 'OK', 'The Wi-Fi network stays'),
            ('/connect', 'Forget…', 'FAILED', 'all of them are erased too'), ('/connect', 'Forget…', 'OK', 'Heating only pauses')):
        open_page(browser, server, address, changes={'status': {'nvsStatus': state}})
        browser.run("for (const section of document.querySelectorAll('details')) section.open = true")
        browser.click(press)
        wait_for(browser, "document.querySelector('dialog')")
        assert words in browser.run("document.querySelector('.dialog-text').textContent"), f'{press} {state}'
        browser.click('Cancel')
        assert not sent(server, '/reset-config') and not sent(server, '/reset-wifi')


def closed_storage_is_told_during_setup(browser, server):
    """B144: without Wi-Fi data the thermostat is in set-up mode, and Home cannot be seen."""
    notice = "(notice => notice && !notice.hidden && notice.textContent)(document.getElementById('storage'))"
    for state in ('OK', 'FAILED'):
        open_page(browser, server, '/', 'first start', {'status': {'nvsStatus': state}})
        assert bool(browser.run(notice)) == (state == 'FAILED'), f'{state}: {browser.run(notice)}'
    assert browser.run(notice).startswith('The stored settings cannot be read.')
    browser.fill('Network name (SSID)', 'HomeNet')
    browser.click('Connect')
    wait_for(browser, "document.querySelector('.joined')")


def network_that_was_not_saved(browser, server):
    """Joined, but the storage took no try: the set-up network stays open, and the same data can be sent again."""
    text = 'Connected, but not saved. Save again; otherwise it is gone after a restart.'
    login = {'ssid': 'HomeNet', 'password': 'secret-1'}
    open_page(browser, server, '/', 'first start, not saved')
    browser.fill('Network name (SSID)', login['ssid'])
    browser.fill('Password', login['password'])
    browser.click('Connect')
    wait_for(browser, f"{SETUP_MESSAGE}.startsWith('{text}')")
    assert browser.run("[...document.querySelectorAll('#message a')].map(link => link.href)") == ['http://192.0.2.23/', 'http://diyless-thermostat-d3e4f5.local/']
    browser.fill('Password', 'something else')
    browser.click('Save again')
    wait_for(browser, f"!({SETUP_MESSAGE}).startsWith('{text}')")
    wait_for(browser, f"{SETUP_MESSAGE}.startsWith('{text}')")
    assert sent(server, '/api/configure') == [login, login] and sent(server, '/api/done') == [], 'the data that the thermostat has joined with'
    server.change({'setup': {'progress': [{'state': 'connected', 'ip': '192.0.2.23'}]}})
    browser.click('Save again')
    wait_for(browser, "document.querySelector('.joined')")
    assert len(sent(server, '/api/done')) == 1


# The parts of each row of a setpoint that reach over the edge of their card.
OVER_THE_EDGE = """[...document.querySelectorAll('.point')].flatMap(row => [...row.querySelectorAll('input, .stepper button, .delete svg')]
  .filter(part => part.getBoundingClientRect().right > row.parentElement.getBoundingClientRect().right).map(part => part.closest('[aria-label]').getAttribute('aria-label')))"""


def setpoints_fit_on_a_narrow_phone(browser, server):
    """B169: with AM/PM the time is so wide that Delete was outside the card. The test browser shows AM/PM."""
    for server.fixes in (True, False):
        rows = {}
        for width in (320, 360, 366, 375, 390):
            open_page(browser, server, '/schedule', 'schedule on')
            browser.resize(width, 844, 2)
            assert browser.run("document.querySelector('.field.time').offsetWidth") > 110, 'no AM/PM: this test sees nothing'
            over = browser.run(OVER_THE_EDGE)
            assert bool(over) == (width < 366 and not server.fixes), f'{width}, fixes {server.fixes}: {over}'
            rows[width] = browser.run("document.querySelector('.point').offsetHeight")
            to_the_edge = browser.run("document.querySelector('.point').getBoundingClientRect().right - document.querySelector('.delete').getBoundingClientRect().right")
            assert width != 390 or to_the_edge == 12, f'the bin gives way when it is tight, as in the original: {to_the_edge}'
        assert rows[366] == rows[390] < 70, f'one line where it fits: {rows}'


# Of every number field: its limits, the values one step inside them, and the longest usual ones of fields without limits. Returns "name value" of each that is cut off.
CUT_OFF = """(() => {
  const usual = { locationLat: [-89.9999], locationLng: [-179.9999], curveSlope: [-1.2], pidKp: [12.75], pidIntegral: [-14.9, 79.9], hysteresisTop: [-0.15], hysteresisBot: [-0.15, -1.25] };
  for (const section of document.querySelectorAll('details')) section.open = true;
  for (const part of document.querySelectorAll('main [hidden]')) part.hidden = false;
  return [...document.querySelectorAll('main input[type=number]')].flatMap(field => {
    const name = field.id.replace('field-', ''), step = Number(field.step) || 1;
    const limits = [[field.min, step], [field.max, -step]].filter(([limit]) => limit !== '').flatMap(([limit, inside]) => [Number(limit), Number(limit) + inside]);
    return [...limits, ...(usual[name] ?? [])].map(value => String(Number(value.toFixed(4)))).filter(text => {
      field.value = text;
      return field.scrollWidth > field.clientWidth;
    }).map(text => `${name} ${text}`);
  });
})()"""


def number_fields_show_every_value(browser, server):
    """B160: the original's fields are too narrow for a Ki of 0.008, above all with the browser's arrows."""
    try:
        for server.fixes in (True, False):
            cut = []
            for address in ('/heating', '/sensor', '/system', '/connect', '/algo'):
                open_page(browser, server, address)
                assert browser.run("document.querySelectorAll('main input[type=number]').length") > 1, address
                cut += browser.run(CUT_OFF)
            assert not server.fixes or cut == [], cut
        assert 'pidKi 0.999' in cut and 'intSensorOffset -6.25' in cut, f'as the original: {cut}'
    finally:
        server.fixes = False


def built_in_sensor_stands_in(browser, server):
    """F01: a notice on Home and Room sensor while it does, and a switch for it with every other source."""
    notice = "[...document.querySelectorAll('main .banner[data-tone=warning]')].filter(banner => banner.offsetParent).map(banner => banner.textContent).join()"
    switch = "[...document.querySelectorAll('[role=switch][aria-label=\"Use the built-in sensor if this one fails\"]')].filter(element => element.offsetParent).length"
    lost = 'The room sensor has failed. The built-in sensor has '
    try:
        server.fixes = True
        for address in ('/', '/sensor'):
            open_page(browser, server, address, 'bluetooth sensor')
            browser.run(FAST)
            browser.wait(0.5)
            assert browser.run(notice) == '', f'{address}: {browser.run(notice)}'
            for minutes, words in ((0, 'just taken over.'), (14, 'stood in for 14 min.'), (95, 'stood in for 1 h 35 min.'), (None, None)):
                server.change({'status': {'roomFallbackMin': minutes}})
                wait_for(browser, f'{notice} === {lost + words if words else ""!r}')
        open_page(browser, server, '/', 'bluetooth sensor')
        browser.run(FAST)
        wait_for(browser, "document.querySelector('.dial-now').textContent.includes('BT')")
        server.change({'status': {'roomFallbackMin': 3}})
        wait_for(browser, "!document.querySelector('.dial-now').textContent.includes('BT')")

        open_page(browser, server, '/sensor')
        assert browser.run(switch) == 0, 'the built-in sensor has no other one'
        browser.click('MQTT / REST — pushed from outside', 'radio')
        assert browser.run(switch) == 1
        browser.click('Use the built-in sensor if this one fails', 'switch')
        browser.click('Save changes')
        assert sent(server, '/save-config') == [{'sensorFallback': True}] and server.thermostat['settings']['sensorFallback'] is True, sent(server, '/save-config')

        server.fixes = False
        for address in ('/', '/sensor'):
            open_page(browser, server, address, 'bluetooth sensor lost')
            browser.wait(0.5)
            assert browser.run(notice) == '' and browser.run(switch) == 0, address
        assert '/system-status' not in [request['target'] for request in server.requests], 'the original does not ask for it on Room sensor'
    finally:
        server.fixes = False


def a_thermometer_that_repeats_itself(browser, server):
    """F12: a notice on Home and Room sensor, below the one that the built-in sensor stands in. It goes by itself."""
    failed = 'The room sensor has failed. The built-in sensor has stood in for 14 min.'
    repeats = 'The thermometer repeats the same values. Its sensor may be broken: take the battery out and put it in again.'
    try:
        for server.fixes in (True, False):
            for address in ('/', '/sensor'):
                open_page(browser, server, address, 'bluetooth sensor lost', {'status': {'thermometerRepeats': True}})
                browser.run(FAST)
                browser.wait(0.5)
                assert browser.run(NOTICES) == ([failed, repeats] if server.fixes else []), f'{address}: {browser.run(NOTICES)}'
                server.change({'status': {'thermometerRepeats': False}})
                if server.fixes:
                    wait_for(browser, f'{NOTICES}.length === 1')
    finally:
        server.fixes = False


def built_in_sensor_has_a_row(browser, server):
    """F04: the last row of "Room sensor" on System, while another sensor is the source and the built-in one has a value."""
    rows = "[...document.querySelectorAll('.status-row')].filter(row => row.checkVisibility()).map(row => row.textContent)"
    row = f"{rows}.filter(text => text.startsWith('Built-in sensor')).join()"
    try:
        server.fixes = True
        open_page(browser, server, '/system', 'bluetooth sensor')
        browser.run(FAST)
        shown = browser.run(rows)
        assert shown[shown.index('Packet loss (BLE)3.1% (2 / 64)') + 1] == 'Built-in sensor23.4°C', shown
        for value, text in ((21, 'Built-in sensor21°C'), (None, ''), (22.96, 'Built-in sensor23°C')):
            server.change({'status': {'SensorInt': value}})
            wait_for(browser, f'{row} === {text!r}')
        open_page(browser, server, '/system')
        assert browser.run(row) == '' and 'SourceBuilt-in' in browser.run(rows), browser.run(rows)
        server.fixes = False
        open_page(browser, server, '/system', 'bluetooth sensor')
        assert browser.run(row) == '', 'the original does not show it'
    finally:
        server.fixes = False


def exhaust_format_has_a_switch(browser, server):
    """F02: on Connectivity, with the values for the broker; not there without our additions."""
    name = 'Convert exhaust temperature'
    switch = f"document.querySelector('[role=switch][aria-label=\"{name}\"]')"
    text = 'This boiler reports the exhaust temperature in another format. If you convert it in Home Assistant, remove that first.'
    try:
        for stored in (False, True):
            server.fixes = True
            open_page(browser, server, '/connect', 'normal', {'settings': {'exhaustOther': stored}})
            browser.run("document.querySelectorAll('details').forEach(section => { section.open = true; })")
            shown = browser.run(f"[{switch}.ariaChecked, {switch}.closest('.row').querySelector('.row-hint').textContent]")
            assert shown == [str(stored).lower(), text], shown
            browser.click(name, 'switch')
            browser.click('Save changes')
            assert sent(server, '/save-config') == [{'exhaustOther': not stored}] and server.thermostat['settings']['exhaustOther'] is not stored
        server.fixes = False
        open_page(browser, server, '/connect')
        assert browser.run(f'{switch} === null')
    finally:
        server.fixes = False


def ch_min_was_the_pid_floor(browser, server):
    """F11, A5: asked while a floor was never stored; either answer is one request, and the line never comes back."""
    line = "(line => line?.offsetParent ? [line.firstChild.textContent, ...[...line.querySelectorAll('button')].filter(button => button.offsetParent).map(button => button.textContent)] : null)(document.querySelector('.question'))"
    values = "['pidFloor', 'chMin', 'pidKp'].map(name => document.getElementById(`field-${name}`).value)"
    question = ['CH min is 37 °C. If you used the PID floor patch, set this as PID floor instead.', 'Use as PID floor', 'Keep']
    try:
        server.fixes = True
        for button, stored, shown in (('Use as PID floor', {'pidFloor': 37, 'chMin': 0}, ['37', '0', '12']), ('Keep', {'pidFloor': 0}, ['0', '37', '12'])):
            open_page(browser, server, '/heating', 'floor patch')
            assert browser.run(line) == question, browser.run(line)
            browser.fill('Proportional gain (Kp)', '12')  # stays a change
            browser.click(button)
            assert sent(server, '/save-config') == [stored] and browser.run(line) is None, sent(server, '/save-config')
            assert browser.run(values) == shown, browser.run(values)
            browser.click('Save changes')
            assert sent(server, '/save-config')[1:] == [{'pidKp': 12}], sent(server, '/save-config')
            browser.open(server.address + '/heating')
            assert browser.run(line) is None, 'comes back'
        for changes, reason in (({'chMin': 52}, '52 is not possible there: At most 51 °C: it has to be 5 °C or more below CH setpoint max (56 °C).'),
                                ({'chMin': 62, 'chMax': 0}, '62 is not possible there: At most 60 °C.')):
            open_page(browser, server, '/heating', 'floor patch', {'settings': changes})
            text, *buttons = browser.run(line)
            assert text.endswith(reason) and buttons == ['Keep'], f'{text} {buttons}'
        for changes in ({'chMin': 0}, {'heatingAlgorithm': 1}, {'pidFloor': 0}, {'pidFloor': 30}):
            open_page(browser, server, '/heating', 'floor patch', {'settings': changes})
            assert browser.run(line) is None, changes
        open_page(browser, server, '/heating', 'floor patch', {'refuses': {'/save-config': 500}})
        browser.click('Keep')
        assert browser.run(MESSAGES) == ['Save failed — Error'] and browser.run(line) == question, browser.run(MESSAGES)
        server.fixes = False
        open_page(browser, server, '/heating', 'floor patch')
        assert browser.run(line) is None, 'as the original'
    finally:
        server.fixes = False


PAGE_TESTS = [
    one_upload_at_a_time, progress_stays_within_its_limits, password_as_it_stands_in_the_field, old_error_goes_with_a_new_attempt, enter_connects,
    scan_leaves_the_connection_alone, links_only_for_known_addresses, refusal_without_a_reason, time_typed_with_keys,
    schedule_stays_open_after_saving, schedule_keeps_what_was_sent, login_tells_faults, step_to_the_next_multiple,
    closed_storage_is_told, closed_storage_is_told_during_setup, network_that_was_not_saved, setpoints_fit_on_a_narrow_phone, switch_for_the_open_window, heat_pump_hint, profile_that_changes_nothing, refused_action, curve_follows_typing,
    number_fields_show_every_value, built_in_sensor_stands_in, built_in_sensor_has_a_row, a_thermometer_that_repeats_itself, exhaust_format_has_a_switch, ch_min_was_the_pid_floor,
]
