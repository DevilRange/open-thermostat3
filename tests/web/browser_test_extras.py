"""Part of browser_test.py: the settings that only ours has, in a place of their own (docs/features/F11-moving-in-and-back.md, B2)."""
from browser_test_pages import FAST, MESSAGES, NOTICES, open_page, sent, wait_for
from page_cases import PAGE_CLOCK, TIME_ZONE

CLOSED = 'The extra settings of Open Thermostat cannot be read or saved. Everything else works.'
OURS = {'pidFloor': 37, 'sensorFallback': True, 'boostDelta': 1.5}


def extras_cannot_be_read(browser, server):
    """Said where one of these settings is shown, and only there."""
    asked = "Boolean(document.querySelector('.question')?.checkVisibility())"
    for server.fixes in (True, False):
        for address, has_extras in (('/', True), ('/heating', True), ('/sensor', True), ('/algo', True), ('/system', False), ('/connect', True)):
            for closed in (True, False):
                open_page(browser, server, address, 'floor patch', {'extras': {'closed': closed}})
                said = CLOSED in browser.run(NOTICES)  # Hybrid has a notice of its own
                assert said == (server.fixes and closed and has_extras), f'{address}, fixes {server.fixes}, closed {closed}: {browser.run(NOTICES)}'
                assert browser.run(asked) == (server.fixes and address == '/heating' and not closed), 'nobody knows whether a floor was stored'


def extras_cannot_be_saved(browser, server):
    server.fixes = True
    # Known when the request comes: refused by name, the other setting is saved.
    open_page(browser, server, '/heating')
    server.change({'extras': {'closed': True}})
    browser.fill('PID floor', '37')
    browser.fill('Proportional gain (Kp)', '12')
    browser.click('Save changes')
    assert browser.run(MESSAGES) == ['Save failed — Not taken: pidFloor. Everything else in the request is saved'], browser.run(MESSAGES)
    wait_for(browser, f'{NOTICES}.length')
    assert browser.run(NOTICES) == [CLOSED] and server.thermostat['settings']['pidKp'] == 12
    browser.click('Save changes')
    assert sent(server, '/save-config')[1:] == [{'pidFloor': 37}], 'the refused one stays a change'
    # Found out only when the thermostat writes, some seconds after its "OK".
    for name, value, is_extra in (('PID floor', '37', True), ('Proportional gain (Kp)', '12', False)):
        open_page(browser, server, '/heating')
        browser.run(FAST)
        browser.fill(name, value)
        browser.click('Save changes')
        server.change({'extras': {'closed': True}})
        browser.wait(1.5)
        assert browser.run(NOTICES) == ([CLOSED] if is_extra else []), f'{name}: {browser.run(NOTICES)}'


def extras_in_use_again(browser, server):
    line = 'In use again from your last time with Open Thermostat: PID floor 37 °C, fallback to the built-in sensor, Boost +1.5 °C for 60 min.'
    changes = {'settings': OURS, 'extras': {'back': True}}
    boost = "[...document.querySelectorAll('button')].find(button => button.textContent.startsWith('Boost')).textContent"

    def reopen():
        browser.new_page(390, 844, 2, False, PAGE_CLOCK, TIME_ZONE)
        browser.open(server.address)

    def stored():
        return {name: server.thermostat['settings'][name] for name in OURS}

    server.fixes = True
    for button, body, left in (('Keep', {}, OURS), ('Reset these', {'reset': True}, {'pidFloor': 0, 'sensorFallback': False, 'boostDelta': 2.0})):
        open_page(browser, server, '/', 'normal', changes)
        assert browser.run(NOTICES) == [line], browser.run(NOTICES)
        reopen()
        assert browser.run(NOTICES) == [line], 'stays until it is answered'
        browser.click(button)
        assert sent(server, '/extras-seen') == [body] and stored() == left, f'{sent(server, "/extras-seen")} {stored()}'
        assert browser.run(NOTICES) == [] and ('1.5' in browser.run(boost)) == (left == OURS), browser.run(boost)
        reopen()
        assert browser.run(NOTICES) == [], 'comes back'
    open_page(browser, server, '/', 'normal', changes)
    server.change({'refuses': {'/extras-seen': 400}})
    browser.click('Reset these')
    assert browser.run(MESSAGES) == ['Save failed — Error'] and browser.run(NOTICES) == [line] and stored() == OURS, browser.run(MESSAGES)
    open_page(browser, server, '/', 'normal', {'extras': {'back': True}})
    assert browser.run(NOTICES) == [], 'nothing differs from its default'
    server.fixes = False
    open_page(browser, server, '/', 'normal', changes)
    assert browser.run(NOTICES) == [], 'as the original'


def settings_that_were_not_saved(browser, server):
    """A full storage: Home names all of them, a page only its own, also when the write fails some seconds after its "OK"."""
    end = '. After a restart the old value is back.'
    wifi = 'Not saved: Wi-Fi network. After a restart the thermostat may not join it. Choose it again on the WiFi page of its screen.'
    shorter = 'If the storage is full, a shorter schedule helps.'
    schedule = f'Not saved: schedule{end} {shorter}'
    lost = ['schedule', 'chMax', 'tempSource', 'flowAtDesign', 'memberId', 'mqttPort', 'wifi']
    everything = f'Not saved: schedule, CH setpoint max, temperature source, Flow at −10 °C outside, Member ID override, Port{end} {shorter} {wifi}'
    pages = {'/': everything, '/schedule': schedule, '/heating': f'Not saved: CH setpoint max{end}', '/sensor': f'Not saved: temperature source{end}',
             '/algo': f'Not saved: Flow at −10 °C outside{end}', '/system': f'Not saved: Member ID override{end}', '/connect': f'Not saved: Port{end} {wifi}'}
    for server.fixes in (True, False):
        for address, text in pages.items():
            open_page(browser, server, address, 'hybrid', {'not_saved': lost})
            browser.wait(0.3)
            assert browser.run(NOTICES) == ([text] if server.fixes else []), f'{address}, fixes {server.fixes}: {browser.run(NOTICES)}'
            server.change({'not_saved': []})
            browser.open(server.address + address)
            browser.wait(0.3)
            assert browser.run(NOTICES) == [], address
    server.fixes = True
    for address, scenario, change, save, name, text in (
            ('/heating', 'normal', lambda: browser.fill('CH setpoint max', '70'), 'Save changes', 'chMax', pages['/heating']),
            ('/schedule', 'schedule on', lambda: browser.run("document.querySelector('.point button').click()"), 'Save schedule', 'schedule', schedule)):
        open_page(browser, server, address, scenario)
        browser.run(FAST)
        change()
        browser.settle()
        browser.click(save)
        server.change({'not_saved': [name]})
        wait_for(browser, f'{NOTICES}.length')
        assert browser.run(NOTICES) == [text], browser.run(NOTICES)


EXTRAS_TESTS = [extras_cannot_be_read, extras_cannot_be_saved, extras_in_use_again, settings_that_were_not_saved]
