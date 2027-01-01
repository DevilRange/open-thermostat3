"""Part of browser_test.py: faults of the original that ours does not have (docs/original-bugs.md), and what the page does with their switches off."""
from browser_test_pages import FAST, MESSAGES, NOTICES, open_page, sent, wait_for
from page_cases import PAGE_CLOCK, TIME_ZONE

FAULTS = ('OT conn loss', 'Boiler error 5 (low water pressure)', 'Boiler service', 'Sensor error', 'MQTT error: connection refused')  # 03c 4.7
ODD_NAMES = ('<img src=x onerror=window.hacked=1>', 'a "quoted" name', 'back\\slash', '&lt;b&gt;', "it's")


def faults_are_shown_as_they_are(browser, server):
    """B93: only one of these is a fault of the boiler."""
    for server.fixes in (True, False):
        for fault in FAULTS:
            open_page(browser, server, '/', 'normal', {'live': {'error': fault}})
            wait_for(browser, f'{NOTICES}.length')
            assert browser.run(NOTICES) == [fault if server.fixes else f'Boiler fault: {fault}'], browser.run(NOTICES)


def day_names_tick_their_box(browser, server):
    """B102."""
    ticked = "[...document.querySelectorAll('.day-line')].filter(line => line.querySelector('.check').ariaChecked === 'true').map(line => line.textContent)"
    middle = "(box => [box.left + box.width / 2, box.top + box.height / 2])(%s.getBoundingClientRect())"
    name_of_third_day = "(line => { const range = document.createRange(); range.selectNodeContents(line.lastChild); return range; })(document.querySelectorAll('.day-line')[2])"
    for server.fixes in (True, False):
        open_page(browser, server, '/schedule', 'schedule on')
        browser.click('Copy day to…')
        names = browser.run("[...document.querySelectorAll('.check')].map(box => box.getAttribute('aria-label'))")
        days = browser.run("[...document.querySelectorAll('.day-line')].map(line => line.textContent)")
        assert len(days) == 7 and names == (days if server.fixes else [None] * 7), names
        browser.click_at(*browser.run(middle % name_of_third_day))
        browser.settle()
        assert browser.run(ticked) == (days[2:3] if server.fixes else []), browser.run(ticked)
        browser.click_at(*browser.run(middle % "document.querySelectorAll('.check')[3]"))
        browser.settle()
        assert browser.run(ticked) == (days[2:4] if server.fixes else days[3:4]), f'one press, one change: {browser.run(ticked)}'


def snowflake_has_its_lines(browser, server):
    """B106: a snowflake is only lines; filled it is nearly nothing."""
    for server.fixes, looks in ((True, ['none', 'currentColor']), (False, ['currentColor', 'none'])):
        open_page(browser, server, '/', 'cooling available')
        wait_for(browser, "document.querySelector('.dial-status svg')")
        drawn = browser.run("(drawing => [drawing.getAttribute('fill'), drawing.getAttribute('stroke')])(document.querySelector('.dial-status svg'))")
        assert drawn == looks, drawn


def warning_about_the_curve_in_use(browser, server):
    """B137: what the control uses counts, not what is chosen on the page. The boiler's own value may be there although the curve has none."""
    curve = {'settings': {'heatingAlgorithm': 1, 'outsideSource': 1}}

    def warns():
        return any(line.startswith('The outside temperature is missing.') for line in browser.run(NOTICES))

    def open_fast(outside):
        open_page(browser, server, '/heating', 'normal', {**curve, 'thermostat': outside})
        browser.call('Page.addScriptToEvaluateOnNewDocument', source=FAST)  # the page reads every 8 s
        browser.open(server.address + '/heating')
        browser.wait(1)

    for server.fixes in (True, False):
        open_fast({'outsideTemp': None, 'outsideOtTemp': 4.2})
        assert warns() == server.fixes, f'fixes {server.fixes}: no value in use, one from the boiler'
        open_fast({'outsideTemp': 4.2, 'outsideOtTemp': 4.2, 'mqttOutConnected': False})
        assert not warns()
        browser.choose('Outside temperature source', 'MQTT / REST (pushed)')
        browser.wait(1.5)
        assert warns() != server.fixes, f'fixes {server.fixes}: chosen, not saved'


def outside_unknown_is_told(browser, server):
    """3c-9, decision 65: the curve goes on heating without a value, and a stored source of the vendor looks like no other one."""
    vendor = 'curve with the source of the vendor'
    advice = ' The stored source does not exist here, choose another one.'
    unknown = 'Outside temperature unknown. Heating goes on as at 0 °C.'
    listed = "[...document.getElementById('field-outsideSource').options].map(option => option.text)"
    chosen = "(list => list.options[list.selectedIndex]?.text ?? '')(document.getElementById('field-outsideSource'))"
    status = "[...document.querySelectorAll('.row')].find(row => row.textContent.startsWith('Source status')).textContent"

    def heating(changes=None):
        open_page(browser, server, '/heating', vendor, changes)
        browser.wait(0.5)
        return [line for line in browser.run(NOTICES) if 'utside temperature' in line]

    server.fixes = True
    assert heating() == [unknown + advice], browser.run(NOTICES)
    assert browser.run(chosen) == 'DIYLESS cloud weather (not available)' and browser.run(status) == 'Source statusOpenTherm ID27 (auto)No data', browser.run(status)
    browser.fill('Curve offset', '50')
    browser.click('Save changes')
    browser.settle()
    saved = sent(server, '/save-config')
    assert len(saved) == 1 and 'curveOffset' in str(saved) and 'outsideSource' not in str(saved), f'the stored source is not touched: {saved}'
    browser.choose('Outside temperature source', 'MQTT / REST (pushed)')
    assert 'DIYLESS cloud weather (not available)' in browser.run(listed), 'not saved yet'
    browser.click('Save changes')
    wait_for(browser, f"!{listed}.includes('DIYLESS cloud weather (not available)')")
    assert browser.run(chosen) == 'MQTT / REST (pushed)'

    with_value = {'thermostat': {'outsideTemp': 4.2, 'outsideOtTemp': 4.2, 'curveOutsideState': 'live', 'curveOutsideTemp': 4.2}}
    assert heating(with_value) == []
    assert browser.run(status) == 'Source statusOpenTherm ID27 (auto)4.2°C', browser.run(status)
    assert heating({'settings': {'heatingAlgorithm': 3}}) == [], 'Hybrid does not heat by it'
    assert heating({'settings': {'outsideSource': 9}}) == [unknown] and browser.run(chosen) == '', 'unknown to the page'

    tile = "document.querySelectorAll('.tile-value')[3].textContent"
    for algorithm, told in ((1, [unknown]), (0, []), (3, [])):
        open_page(browser, server, '/', vendor, {'settings': {'heatingAlgorithm': algorithm}})
        wait_for(browser, f"{tile} === '–°'")
        browser.settle()
        assert browser.run(NOTICES) == told, f'algorithm {algorithm}: {browser.run(NOTICES)}'
    server.fixes = False
    open_page(browser, server, '/', vendor)
    browser.settle()
    assert browser.run(NOTICES) == []
    assert heating() == [], 'the original takes the wired sensor for it'


def keys_are_sent_openly(browser, server):
    """Decision 64: a weather service is asked without encryption, as by the original; the page says so where the key is typed."""
    for server.fixes in (True, False):
        for source in (4, 5, 2):
            open_page(browser, server, '/heating', 'weather service', {'settings': {'outsideSource': source}})
            assert ('sent to the service unencrypted.' in browser.run('document.body.innerText')) == (server.fixes and source != 2), f'{server.fixes}, {source}'


def tiles_show_what_is_in_use(browser, server):
    """B44, B45. Corrected without a switch, as the vendor did in 3.0.1.alpha."""
    tiles = "Object.fromEntries([...document.querySelectorAll('.tile')].map(tile => [tile.querySelector('.tile-name').textContent, tile.querySelector('.tile-value span').textContent]))"
    open_page(browser, server, '/', 'normal', {'settings': {'outsideSource': 2}, 'status': {'outsideTemperature': 0, 'boilerUpper': 75},
                                               'thermostat': {'outsideTemp': -3.5, 'chTemp': 41.3}})
    wait_for(browser, f"{tiles}.Flow !== '—'")
    shown = browser.run(tiles)
    assert shown['Flow'] == '41.3' and shown['Outside'].replace('\u2212', '-') == '-3.5', shown


def ranges_the_original_has_wrong(browser, server):
    """B92: values that the thermostat ignores or misuses, although the original's page takes them."""
    for address, changes, name, value, field, reason in (
            ('/sensor', {'sensor': {'sensorMode': 'External'}}, 'Fault: readings to tolerate', '11', 'sensorFaultCountIgnore', 'Enter a whole number from 0 to 10'),
            ('/sensor', {'settings': {'heatOnSensorFail': True}}, 'Fallback CH setpoint', '0', 'sensorFailureSp', 'Enter a number from '),
            ('/heating', {}, 'PID integral term (live)', '0', 'pidIntegral', 'The thermostat ignores 0 here')):
        for server.fixes in (True, False):
            open_page(browser, server, address, 'normal', changes)
            browser.run("for (const section of document.querySelectorAll('details')) section.open = true")
            browser.fill(name, value)
            browser.click('Save changes')
            problems = browser.run("[...document.querySelectorAll('.row-problem')].filter(line => line.checkVisibility()).map(line => line.textContent)")
            if server.fixes:
                assert sent(server, '/save-config') == [] and len(problems) == 1 and problems[0].startswith(reason), f'{name}: {problems}'
            else:
                assert sent(server, '/save-config') == [{field: int(value)}] and problems == [], f'{name}: {sent(server, "/save-config")}'


def times_that_cannot_be(browser, server):
    """B101: an emptied time gives way to the old one, and "Add" refuses a time that exists."""
    times = "[...document.querySelectorAll('.time')].map(field => field.value)"
    empty = "(field => { field.focus(); field.value = ''; for (const kind of ['input', 'change']) field.dispatchEvent(new Event(kind, { bubbles: true })); field.blur(); })(document.querySelector('.time'))"
    server.fixes = True
    open_page(browser, server, '/schedule', 'schedule on')
    before = browser.run(times)
    browser.run(empty)
    assert before and browser.run(times) == before, browser.run(times)
    browser.click('Add setpoint')
    browser.run("[...document.querySelectorAll('.menu-line')].find(line => line.textContent.startsWith('Wake')).click()")
    browser.settle()
    assert '06:30' in before and browser.run(times) == before, browser.run(times)
    assert browser.run(MESSAGES) == ['There is already a setpoint at 06:30'], browser.run(MESSAGES)


def last_restart_is_told(browser, server):
    """Only after a crash; the text is that of an assertion, so it can hold anything and be long."""
    row = "[...document.querySelectorAll('.status-row')].find(row => row.textContent.startsWith('Last restart'))"
    longest = ('Crash: assert failed: ' + 'multi_heap_free_' * 20)[:199]
    example = 'Crash: assert failed: multi_heap_free multi_heap_poisoning.c:279 (head != NULL)'
    server.fixes = True
    for width, reason in (*((320, reason) for reason in (example, longest, 'Supply voltage too low', *ODD_NAMES)), (390, longest), (1280, longest)):
        server.load('normal')
        server.change({'status': {'restartReason': reason}})
        browser.new_page(width, 844, 1, False, PAGE_CLOCK, TIME_ZONE)
        browser.open(server.address + '/system')
        wait_for(browser, f'{row}?.checkVisibility()')
        shown, page, inside = browser.run(f"[{row}.textContent, document.documentElement.scrollWidth, [{row}, ...{row}.querySelectorAll('*')].every(part => part.scrollWidth <= part.clientWidth + 1 || getComputedStyle(part).display === 'inline')]")
        assert shown == 'Last restart' + reason and page <= width and inside, f'{width}: {shown}, page {page} wide, {inside}'
        assert browser.run('window.hacked') is None
    open_page(browser, server, '/system', 'normal')
    wait_for(browser, "document.querySelector('.status-value')?.textContent.length > 1")
    assert not browser.run(f'{row}.checkVisibility()'), 'an ordinary start'


def silent_chip_is_told(browser, server):
    """F13: a line in the card OpenTherm, only while the chip is silent or after a restart; "Link" stays as it is."""
    row = "[...document.querySelectorAll('.status-row')].find(row => /^Co-processor(?! reports)/.test(row.textContent))"
    link = "[...document.querySelectorAll('.status-row')].find(row => row.textContent.startsWith('Link')).textContent"
    silent = {'chipSilent': True, 'chipRestarts': 3, 'chipRestartedAgo': 125, 'otStatus': 'No connection'}
    told = 'Co-processorIt does not answer. Restarted 3 times, last 2 min ago. Unplug the thermostat for 10 seconds.'
    for server.fixes, width in ((True, 320), (True, 1280), (False, 390)):
        server.load('normal')
        server.change({'status': silent})
        browser.new_page(width, 844, 1, False, PAGE_CLOCK, TIME_ZONE)
        browser.open(server.address + '/system')
        wait_for(browser, f"{link} === 'LinkNo connection'")
        assert browser.run(f'{row}.checkVisibility()') == server.fixes
        if server.fixes:
            shown, page = browser.run(f'[{row}.textContent, document.documentElement.scrollWidth]')
            assert shown == told and page <= width, f'{width}: {shown}, page {page} wide'
            server.change({'status': {'chipSilent': False, 'otStatus': 'OK'}})
            wait_for(browser, f"{row}.textContent === 'Co-processorRestarted 3 times, last 2 min ago.'")
    server.fixes = True
    open_page(browser, server, '/system', 'normal')
    wait_for(browser, f"{link} === 'LinkOK'")
    assert not browser.run(f'{row}.checkVisibility()'), 'a healthy chip'


def odd_network_names(browser, server):
    """Odd names of networks are text, in the list, in the field and while connecting."""
    networks = [{'ssid': name, 'rssi': -60, 'auth': 3} for name in ODD_NAMES]
    lines = "[...document.querySelectorAll('.network')].map(line => line.firstChild.textContent)"
    open_page(browser, server, '/', 'first start', {'setup': {'networks': networks}})
    browser.click('Scan for networks')
    wait_for(browser, "document.querySelector('.network')")
    assert browser.run(lines) == list(ODD_NAMES), browser.run(lines)
    for index, name in enumerate(ODD_NAMES):
        browser.run(f"document.querySelectorAll('.network')[{index}].click()")
        assert browser.run("document.getElementById('name').value") == name, browser.run("document.getElementById('name').value")
    browser.run("document.querySelectorAll('.network')[0].click()")
    browser.click('Connect')
    wait_for(browser, "document.querySelector('.joined')")
    assert sent(server, '/api/configure')[0]['ssid'] == ODD_NAMES[0] and ODD_NAMES[0] in browser.run('document.body.textContent')
    assert browser.run("[window.hacked ?? null, document.images.length]") == [None, 0], 'a name was read as HTML'


def reduced_start_is_told(browser, server):
    """Decision 68: after repeated crashes Home, System and Room sensor say what is off and for how long. The notice cannot be closed and goes by itself."""
    text = 'The thermostat has crashed several times. Bluetooth, MQTT and weather are off for up to {}; then it tries again.'
    measures = ' The built-in sensor measures the room.'
    failed = 'The room sensor has failed. The built-in sensor has stood in for 14 min.'
    for fixes in (True, False):
        server.fixes = fixes
        for address in ('/', '/system', '/sensor'):
            open_page(browser, server, address, 'bluetooth sensor lost')
            browser.run(FAST)
            before = browser.run(NOTICES)
            for minutes, fallback, told in ((42, 14, [text.format('42 min') + measures]), (360, None, [text.format('6 h')])):
                server.change({'status': {'reducedStart': True, 'reducedMin': minutes, 'roomFallbackMin': fallback}})
                if fixes:
                    wait_for(browser, f"{NOTICES}.some(notice => notice.includes({told[0][60:]!r}))")
                    assert browser.run(NOTICES) == told, f'{address}: {browser.run(NOTICES)}'
                    assert not browser.run("document.querySelector('.banner:not([hidden]) button')"), 'cannot be closed'
                else:
                    browser.wait(1)
                    assert not any('crashed several times' in notice for notice in browser.run(NOTICES)), address
            server.change({'status': {'reducedStart': None, 'reducedMin': None, 'roomFallbackMin': 14}})
            wait_for(browser, f'!{NOTICES}.some(notice => notice.includes("crashed"))')
            if fixes and address != '/system':
                wait_for(browser, f'{NOTICES}.includes({failed!r})')
            assert fixes or browser.run(NOTICES) == before, 'as the original'


FAULT_TESTS = [
    faults_are_shown_as_they_are, day_names_tick_their_box, snowflake_has_its_lines, warning_about_the_curve_in_use, outside_unknown_is_told, keys_are_sent_openly, tiles_show_what_is_in_use,
    ranges_the_original_has_wrong, times_that_cannot_be, odd_network_names, last_restart_is_told, silent_chip_is_told, reduced_start_is_told,
]
