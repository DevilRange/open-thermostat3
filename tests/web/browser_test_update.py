"""Part of browser_test.py: Firmware update from a file (docs/features/F08-update-from-file.md)."""
import base64
import tempfile
from pathlib import Path

import mock_update
from browser_test_pages import HOLD_ANSWERS, MESSAGES, answer, is_blocked, open_page, sent, wait_for

FILES = mock_update.example_files()
ROWS = """document.getElementById('firmware').closest('.card').innerText.split('\\n').filter(Boolean).slice(2)"""
PROBLEMS = "[...document.querySelectorAll('.row-problem')].map(problem => problem.hidden ? '' : problem.textContent)"
NEW_BUILD = '11' * 32  # as in the example files
PREVIOUS = {'version': '1.1.0', 'built': '2026-11-01 12:00', 'build': '33' * 32, 'vendor': False}
CHOOSE_BACKUP = """(() => { const files = new DataTransfer(), field = document.querySelector('input[type=file]');
  files.items.add(new File(['{}'], 'backup.json')); field.files = files.files; field.dispatchEvent(new Event('change')); })()"""
THERMOSTAT, CHIP = 'firmware', 'image'


def choose(browser, field, data, name='open-thermostat3-1.3.0-update.bin'):
    wait_for(browser, f'document.getElementById({field!r})')  # on a busy computer the page is not built yet
    browser.run(f"""{{ const files = new DataTransfer(), field = document.getElementById({field!r});
      files.items.add(new File([Uint8Array.from(atob({base64.b64encode(data).decode()!r}), sign => sign.charCodeAt())], {name!r}));
      field.files = files.files; field.dispatchEvent(new Event('change')); }}""")
    browser.wait(0.1)
    browser.settle()


def open_update(browser, server, changes=None):
    server.fixes = True
    open_page(browser, server, '/fwupdate', changes={'status': {'fwVersion': '1.2.0'}, **(changes or {})})


def file_tells_what_it_is(browser, server):
    """Version, build time, size and comparison, before anything is sent."""
    contents = ['Version', '1.3.0', 'Built', '2026-12-29 18:20', 'Size', '0 MB', 'Backup of the settings', 'Contains your passwords — keep it private', 'Download']
    removed = {'from': '1.2.0', 'to': '1.3.0', 'build': NEW_BUILD, 'result': 'returned', 'reason': 'wifi'}
    for installed, update, last_rows in (
            ('1.2.0', {}, ['Newer than the installed version']),
            ('1.3.0', {'build': NEW_BUILD}, ['Installed']),
            ('1.3.0', {}, ['Same version number, different build']),
            ('1.10.0', {}, ['Older than the installed version', 'Settings stay. Settings this version does not know are ignored.']),
            ('test', {}, ['Cannot be compared with the installed version']),
            ('1.2.0', {'last': removed}, ['This version was tried before and did not pass its self-test.', 'Newer than the installed version']),
            ('1.2.0', {'last': dict(removed, build='22' * 32)}, ['Newer than the installed version'])):
        open_update(browser, server, {'status': {'fwVersion': installed}, 'update': update})
        choose(browser, THERMOSTAT, FILES['good'])
        assert browser.run(ROWS) == contents + last_rows + ['Install…'], f'{installed}: {browser.run(ROWS)}'
    choose(browser, THERMOSTAT, FILES['vendor'])
    assert browser.run(ROWS)[-2] == 'The vendor’s original firmware'
    browser.run("{ const field = document.getElementById('firmware'); field.value = ''; field.dispatchEvent(new Event('change')); }")
    assert browser.run(ROWS) == [], 'no file, no rows'


def each_field_refuses_the_wrong_file(browser, server):
    open_update(browser, server)
    for code in ('stm32', 'packed', 'full', 'notfw', 'chip', 'project', 'nosum'):
        choose(browser, THERMOSTAT, FILES[code])
        text = mock_update.REFUSALS[code][1].format('smart-lamp')
        assert browser.run(PROBLEMS) == [text, ''] and browser.run(ROWS) == [text], f'{code}: {browser.run(PROBLEMS)}'  # same words as the thermostat
    choose(browser, THERMOSTAT, FILES['good'])
    assert browser.run(PROBLEMS) == ['', '']
    browser.click('Update the co-processor')
    for code, text in (('good', 'This file is for the thermostat itself. It belongs in “Install from a file” above.'), ('packed', 'This is not a file for the STM32 co-processor.')):
        choose(browser, CHIP, FILES[code])
        browser.click('Upload…')
        assert browser.run(PROBLEMS) == ['', text] and browser.run(MESSAGES)[-1] == text
        assert not browser.run("Boolean(document.querySelector('dialog'))")
    choose(browser, CHIP, FILES['stm32'])
    browser.click('Upload…')
    browser.click('Flash', 'button', -1)
    assert browser.run(PROBLEMS) == ['', ''] and browser.run(MESSAGES)[-1] == 'Co-processor flashed'
    assert len(sent(server, '/fw-upload-stm')) == 1


def limit_of_the_slot(browser, server):
    open_update(browser, server, {'update': {'slot': 209715}})
    assert browser.run("document.querySelector('label[for=firmware] .row-hint').textContent") == '.bin, up to 0.2 MB — the name ends in -update.bin. For the way back to the vendor’s firmware: original-app.bin'
    choose(browser, THERMOSTAT, mock_update.image(contents=bytes(300000)))
    assert browser.run(PROBLEMS)[0] == 'File exceeds 0.2 MB.'


def file_dropped_beside_the_field(browser, server):
    """The browser would leave the page and open the file."""
    open_update(browser, server)
    drop = """(target => ['dragover', 'drop'].map(kind => {
      const event = new DragEvent(kind, { bubbles: true, cancelable: true, dataTransfer: new DataTransfer() });
      target.dispatchEvent(event);
      return event.defaultPrevented; }))"""
    assert browser.run(f'{drop}(document.body)') == [True, True]
    assert browser.run(f"{drop}(document.getElementById('firmware'))") == [False, False], 'the field takes it by itself'
    looks = "(kind => { const field = document.getElementById('firmware'); field.dispatchEvent(new DragEvent(kind)); return field.classList.contains('dragged'); })"
    assert [browser.run(f'{looks}({kind!r})') for kind in ('dragenter', 'dragleave', 'dragenter', 'drop')] == [True, False, True, False]


def password_note(browser, server):
    note = "document.querySelector('.card-note').checkVisibility()"
    open_update(browser, server)
    assert browser.run(note) and browser.run("document.querySelector('.card-note a').pathname") == '/system'
    open_update(browser, server, {'settings': {'webAuthEn': True, 'webAuthHasPass': True}})
    assert not browser.run(note)


def file_field_has_its_button_in_the_middle(browser, server):
    """44 px high, border 1, button 32: 5 px above and below. The original's button is at the top edge."""
    open_update(browser, server)
    look = "(style => [style.height, style.paddingTop, style.paddingBottom, style.lineHeight])(getComputedStyle(document.getElementById('firmware')))"
    assert browser.run(look) == ['44px', '5px', '5px', '32px'], browser.run(look)
    assert browser.run("getComputedStyle(document.getElementById('firmware'), '::file-selector-button').height") == '32px'


def original_page_without_the_switch(browser, server):
    """What is compared with the original."""
    open_page(browser, server, '/fwupdate')
    assert browser.run("[document.getElementById('firmware'), document.querySelector('details')]") == [None, None]
    assert not any(request['target'] == '/ota-state' for request in server.requests)


INSTALLING = """(section => section.hidden ? null : section.innerText.split('\\n').filter(Boolean).slice(1))(document.querySelector('main > section'))"""
DIALOG = "[...document.querySelectorAll('dialog :is(.dialog-title, .dialog-text)')].map(part => part.textContent)"
NOTICES = "[...document.querySelectorAll('.banners > .banner')].map(banner => [banner.dataset.tone, banner.querySelector('.banner-text').textContent])"
FAST = "{ const real = setTimeout; window.setTimeout = (run, ms, ...values) => real(run, ms === 5000 ? ms : ms / 10, ...values); }"  # ten times as fast, but errors stay for 5 s
KEEP = 'Leave the power on. The thermostat restarts by itself at the end.'
TRIAL = ['info', 'Version 1.3.0 is on trial. It is confirmed when all checks have passed, after 1 to 10 minutes. Leave the power on until then.']


def press_install(browser, data):
    choose(browser, THERMOSTAT, data)
    browser.click('Install…')
    browser.click('Install', 'button', -1)


def update_from_a_file(browser, server):
    """From the question to the trial of the new version."""
    open_update(browser, server)
    browser.run(FAST + HOLD_ANSWERS % '/ota-progress')
    choose(browser, THERMOSTAT, FILES['good'])
    browser.click('Install…')
    assert browser.run(DIALOG) == ['Install 1.3.0?', 'Heating is briefly interrupted during the restart. If the new version does not work, the thermostat returns to 1.2.0 by itself.']
    browser.click('Install', 'button', -1)
    assert browser.run(INSTALLING) == ['Starting…', KEEP]
    browser.run('document.querySelector("details").open = true')
    assert is_blocked(browser, 'Install…') and is_blocked(browser, 'Upload…')
    assert [(item['target'], item['body']) for item in server.requests if item['kind'] == 'POST'] == [('/fw-upload', f"{len(FILES['good'])} bytes")]
    wait_for(browser, 'waiting.length === 2')
    answer(browser, 200, 'idle:')  # to the question from before the upload
    for text, wanted in (('run:20:1.3.0', ['20%', KEEP]), ('run:50:1.3.0', ['50%', KEEP + ' You can close this page now.'])):
        wait_for(browser, 'waiting.length')
        answer(browser, 200, text)
        assert browser.run(INSTALLING) == wanted, browser.run(INSTALLING)
    wait_for(browser, 'waiting.length')
    server.change({'reachable': False, 'status': {'fwVersion': '1.3.0'}, 'update': {'trial': 540}})
    answer(browser, 200, 'done:100:1.3.0')
    assert browser.run(INSTALLING) == ['Restarting…', 'The update is installed. This page opens again when the thermostat answers.']
    browser.run("{ const real = performance.now.bind(performance); performance.now = () => real() + 130000; }")
    wait_for(browser, INSTALLING + "[1].startsWith('Still waiting.')")
    server.change({'reachable': True})
    wait_for(browser, "!window.waiting && document.querySelector('.banners > .banner')")
    assert browser.run(NOTICES) == [TRIAL]
    assert browser.run("document.querySelector('.row-value').textContent") == '1.3.0'


def upload_is_refused(browser, server):
    """With the thermostat's own words; if the connection was cut, with those for the reason in /ota-progress."""
    nothing = 'Upload failed — {} Nothing was changed.'
    too_slow = nothing.format('The connection is too slow or was interrupted. Go closer to the Wi-Fi router, or use a computer connected by cable.')
    for data, update, wanted in (
            (FILES['cut'], {}, nothing.format('The file is incomplete. Download it again.')),
            (FILES['damaged'], {'cuts_connection': True}, nothing.format('The file is damaged. Download it again.')),
            (FILES['good'], {'no_memory': True}, 'Upload failed — Not enough memory for an update.'),
            (FILES['good'], {'too_slow': True}, too_slow), (FILES['good'], {'too_slow': True, 'cuts_connection': True}, too_slow),
            (FILES['good'], {'busy': True}, 'Upload failed — Another update is running.'),
            (FILES['good'], {'trial': 130}, 'Upload failed — The installed version is still on trial. Try again in 3 minutes.')):
        open_update(browser, server, {'update': update})
        press_install(browser, data)
        wait_for(browser, "document.querySelector('.message')")
        assert browser.run(MESSAGES) == [wanted], browser.run(MESSAGES)
        assert browser.run(INSTALLING) is None and not is_blocked(browser, 'Install…'), 'can be tried again'
    open_update(browser, server)
    browser.run(HOLD_ANSWERS % '/fw-upload')
    press_install(browser, FILES['good'])
    browser.run("waiting.shift().done(Promise.reject(new TypeError('Failed to fetch')))")
    wait_for(browser, "document.querySelector('.message')")
    assert browser.run(MESSAGES) == ['Upload failed — Connection lost. Nothing was changed. You can upload the file again.']


def memory_cannot_be_written(browser, server):
    open_update(browser, server, {'update': {'bad_flash': True, 'previous': PREVIOUS}})
    browser.run(FAST)
    press_install(browser, FILES['good'])
    wait_for(browser, "document.querySelector('.message')")
    assert browser.run(MESSAGES) == ['Update failed. The version from before is still running']
    assert browser.run(INSTALLING) == ['Failed', 'The thermostat could not write its memory. It goes on with the current version.']
    wait_for(browser, "!document.body.innerText.includes('Previous version')")  # it was half overwritten


def an_old_answer_does_not_end_the_installation(browser, server):
    """The page has asked for the progress before the thermostat has the file, and gets that answer after the one to the upload."""
    for old, new in (('idle:', 'fail:0:1.3.0:flash'), ('fail:0:1.2.9:flash', 'run:75:1.3.0'), ('idle:', 'done:100:1.3.0')):
        open_update(browser, server)
        browser.run(FAST + HOLD_ANSWERS % '/ota-progress')
        press_install(browser, FILES['good'])
        wait_for(browser, 'waiting.length === 2')  # the second question comes after the answer to the upload
        assert len(sent(server, '/fw-upload')) == 1
        answer(browser, 200, old)
        assert browser.run(INSTALLING) == ['Starting…', KEEP] and is_blocked(browser, 'Install…'), f'after "{old}": {browser.run(INSTALLING)}'
        wait_for(browser, 'waiting.length')
        answer(browser, 200, new)
        wanted = {'fail': 'Failed', 'run': '75%', 'done': 'Restarting…'}[new.split(':')[0]]
        assert browser.run(INSTALLING)[0] == wanted, f'after "{new}": {browser.run(INSTALLING)}'
        told = ['Update failed. The version from before is still running'] if wanted == 'Failed' else []
        assert browser.run(MESSAGES) == told, f'after "{new}": {browser.run(MESSAGES)}'


def connection_breaks_after_the_whole_file(browser, server):
    """The thermostat goes on, so "Nothing was changed" would be wrong."""
    for progress, wanted in (('run:75:1.3.0', '75%'), ('done:100:1.3.0', 'Restarting…')):
        open_update(browser, server)
        browser.run(HOLD_ANSWERS % '/fw-upload')
        press_install(browser, FILES['good'])
        server.change({'ota': progress})
        browser.run("waiting.shift().done(Promise.reject(new TypeError('Failed to fetch')))")
        wait_for(browser, f"{INSTALLING}?.[0] === '{wanted}'")
        assert browser.run(MESSAGES) == [], f'{progress}: {browser.run(MESSAGES)}'


def connection_and_thermostat_are_gone(browser, server):
    """No claim before there is an answer that shows it."""
    nothing = 'Upload failed — Connection lost. Nothing was changed. You can upload the file again.'
    for answered, shown, message in (
            ({'ota': 'run:60:1.3.0'}, '60%', None), ({'ota': 'idle:'}, None, nothing), ({'ota': 'fail:0:-:lost'}, None, nothing),
            ({'ota': 'fail:0:-:damaged'}, None, 'Upload failed — The file is damaged. Download it again. Nothing was changed.'),
            ({'ota': 'fail:0:1.3.0:flash'}, 'Failed', 'Update failed. The version from before is still running'),
            ({'ota': 'idle:', 'update': {'build': NEW_BUILD}}, 'loads again', None)):
        open_update(browser, server)
        browser.run(FAST + HOLD_ANSWERS % '/fw-upload' + 'window.old = true;')
        press_install(browser, FILES['good'])
        server.change({'reachable': False})
        browser.run("waiting.shift().done(Promise.reject(new TypeError('Failed to fetch')))")
        browser.wait(1)
        assert browser.run(INSTALLING)[1] == 'Connection lost. Asking the thermostat…' and is_blocked(browser, 'Install…') and browser.run(MESSAGES) == []
        server.change({'ota': 'run:40:1.3.0', 'reachable': True})  # it has not noticed yet
        browser.wait(1)
        assert browser.run(INSTALLING)[1] == 'Connection lost. Asking the thermostat…' and browser.run(MESSAGES) == []
        server.change(answered)
        if shown == 'loads again':
            wait_for(browser, "!window.old && document.querySelector('.card')")
            continue
        wait_for(browser, "document.querySelector('.message')" if message else f"{INSTALLING}[0] === '{shown}'")
        assert browser.run(MESSAGES) == ([message] if message else []), f'{answered}: {browser.run(MESSAGES)}'
        assert (browser.run(INSTALLING) or [None])[0] == shown, f'{answered}: {browser.run(INSTALLING)}'


def older_failure_is_not_the_reason(browser, server):
    """The upload never arrives, and /ota-progress still tells of an earlier one, from before this page or sent by it."""
    for by_this_page in (False, True):
        open_update(browser, server, {} if by_this_page else {'ota': 'fail:0:-:damaged'})
        if by_this_page:
            press_install(browser, FILES['damaged'])
            wait_for(browser, "document.querySelector('.message')")
            browser.run("document.querySelector('.message').remove()")
        browser.run(HOLD_ANSWERS % '/fw-upload')
        press_install(browser, FILES['good'])
        browser.run("waiting.shift().done(Promise.reject(new TypeError('Failed to fetch')))")
        wait_for(browser, "document.querySelector('.message')")
        assert browser.run(MESSAGES) == ['Upload failed — Connection lost. Nothing was changed. You can upload the file again.'], f'{by_this_page}: {browser.run(MESSAGES)}'


def missed_end_is_found_out(browser, server):
    """The page hears nothing for a while, for example on a locked phone; "done" was over by then."""
    for number, build in (('1.3.0', NEW_BUILD), ('1.2.0', NEW_BUILD), ('1.2.0', '00' * 32)):  # the last one is the installed version once more
        open_update(browser, server, {'ota': 'run:70:1.3.0'})
        browser.run('window.old = true')
        server.change({'ota': 'idle:', 'status': {'fwVersion': number}, 'update': {'build': build, 'trial': 500}})
        wait_for(browser, "!window.old && document.querySelector('.banners > .banner')")
        assert browser.run("document.querySelector('.row-value').textContent") == number
    open_update(browser, server, {'ota': 'run:70:1.3.0'})
    removed = {'from': '1.2.0', 'to': '1.3.0', 'build': NEW_BUILD, 'result': 'returned', 'reason': 'wifi', 'seen': False}
    server.change({'ota': 'idle:', 'update': {'last': removed}})  # tried and returned meanwhile
    wait_for(browser, "document.querySelector('.banners > .banner')")
    assert browser.run(INSTALLING)[0] == 'Failed' and browser.run(MESSAGES) == ['Update failed. The version from before is still running']
    assert 'was removed: no Wi-Fi.' in browser.run(NOTICES)[0][1]


def file_written_anew_after_choosing(browser, server):
    """For example the next own build. The browser gives such a file only after it was chosen again."""
    choose_file = lambda: browser.call('DOM.setFileInputFiles', files=[file.name], backendNodeId=browser.find('Install from a file'))
    with tempfile.NamedTemporaryFile(suffix='-update.bin') as file:
        for write_anew in (False, True):
            Path(file.name).write_bytes(FILES['good'])
            open_update(browser, server)
            choose_file()
            wait_for(browser, "document.body.innerText.includes('Newer than')")
            if write_anew:
                browser.wait(0.1)
                Path(file.name).write_bytes(mock_update.image('1.4.0', contents=b'x' * 50000))
                browser.click('Install…')
                wait_for(browser, "document.querySelector('.row-problem:not([hidden])')")
                assert browser.run("document.querySelector('.row-problem:not([hidden])').textContent") == 'The file cannot be read any more; it was changed or is gone. Choose it again.'
                assert not browser.run("document.querySelector('dialog') || document.body.innerText.includes('Newer than')")
                choose_file()
                wait_for(browser, "document.body.innerText.includes('Newer than')")
            browser.click('Install…')
            assert browser.run(DIALOG)[0] == ('Install 1.4.0?' if write_anew else 'Install 1.3.0?')
            browser.click('Install', 'button', -1)
            wait_for(browser, INSTALLING)
            assert sent(server, '/fw-upload') == [f'{Path(file.name).stat().st_size} bytes']


# Firefox reads on in a file that was written anew: other bytes at the beginning, or the same ones in a file that has become shorter.
READS_ON = {
    'other build': 'new Blob([part.slice(0, 200), new Uint8Array([1]), part.slice(201)])',
    'shorter': 'from < 0 ? new Blob([]) : part',
}


def file_written_anew_in_firefox(browser, server):
    for name, what in READS_ON.items():
        open_update(browser, server)
        choose(browser, THERMOSTAT, FILES['good'])
        browser.run('{ const real = File.prototype.slice; File.prototype.slice = function (from, to) { const part = real.call(this, from, to); return %s; }; }' % what)
        browser.click('Install…')
        wait_for(browser, "document.querySelector('.row-problem:not([hidden])')")
        assert browser.run("document.querySelector('.row-problem:not([hidden])').textContent") == 'The file cannot be read any more; it was changed or is gone. Choose it again.', name
        assert not browser.run("document.querySelector('dialog') || document.body.innerText.includes('Newer than')") and sent(server, '/fw-upload') == [], name


def failed_chip_upload_can_be_repeated(browser, server):
    """B112: after a fault the STM32 may be without a program. A refusal comes before the first step, so there it says nothing."""
    again = 'You can upload the file again. Heating may stay off until an upload succeeds.'
    hint = "[...document.querySelectorAll('.row-hint')].filter(line => line.checkVisibility()).map(line => line.textContent).filter(text => text.startsWith('You can upload')).join()"
    for server.fixes in (True, False):
        open_page(browser, server, '/fwupdate', hold='/fw-upload-stm')
        browser.run("for (const section of document.querySelectorAll('details')) section.open = true")
        browser.run("window.lose = () => waiting.shift().done(Promise.reject(new TypeError('Failed to fetch')))")
        for wanted, end in ((True, 'answer(500, "The co-processor could not be written.")'), (False, 'answer(409, "Another update is running.")'), (True, 'lose()'),
                            (False, 'answer(400, "The file must have 1 to 65536 bytes")'), (False, 'answer(200, "File uploaded successfully")')):
            choose(browser, CHIP, FILES['stm32'])
            browser.click('Upload…')
            browser.click('Flash', 'button', -1)
            assert browser.run(hint) == '', 'gone with the next upload'
            browser.run(end)
            browser.settle()
            assert browser.run(hint) == (again if wanted and server.fixes else ''), f'{end}, fixes {server.fixes}: {browser.run(hint)}'


def another_update_is_followed(browser, server):
    open_update(browser, server)
    choose(browser, THERMOSTAT, FILES['good'])
    server.change({'ota': 'run:60:1.4.0'})  # started on another device
    browser.click('Install…')
    browser.click('Install', 'button', -1)
    wait_for(browser, "document.querySelector('.message')")
    assert browser.run(MESSAGES) == ['Upload failed — Another update is running.']
    wait_for(browser, f"{INSTALLING}?.[0] === '60%'")
    assert is_blocked(browser, 'Install…')


def going_back_during_the_trial(browser, server):
    """It ends the trial at once. The version did not fail, so nothing says that it did."""
    open_update(browser, server, {'status': {'fwVersion': '1.3.0'}, 'update': {'previous': PREVIOUS, 'trial': 500, 'build': NEW_BUILD}})
    browser.run(FAST)
    browser.click('Go back…')
    browser.click('Go back', 'button', -1)
    wait_for(browser, "document.querySelector('.card')?.innerText.startsWith('Installed version\\n1.1.0')")
    browser.settle()
    assert browser.run(NOTICES) == [] and not browser.run("document.body.innerText.includes('Previous version')")
    choose(browser, THERMOSTAT, FILES['good'])
    assert not browser.run("document.body.innerText.includes('tried before')")


def questions_about_the_vendors_firmware(browser, server):
    open_update(browser, server, {'update': {'previous': {'version': '3.0.0', 'built': '', 'build': '', 'vendor': True}}})
    card = browser.run("document.querySelector('.card').innerText.split('\\n').filter(Boolean)")
    assert card[2:] == ['Previous version', 'The vendor’s original firmware, kept in the second memory slot', '3.0.0', 'Go back…'], card
    choose(browser, THERMOSTAT, FILES['good'])
    browser.click('Install…')
    assert browser.run(DIALOG)[1].endswith('by itself. This replaces the vendor’s firmware kept in the second slot. To go back later you need original-app.bin from the first installation; keep it.')
    browser.click('Cancel')
    choose(browser, THERMOSTAT, FILES['vendor'])
    browser.click('Install…')
    title, text = browser.run(DIALOG)
    assert title == 'Install the vendor’s firmware?' and 'you need a USB cable' in text
    assert 'Values out of range, which Open Thermostat replaced, count there again. Check the target temperature afterwards.' in text, text
    browser.click('Cancel')
    browser.click('Go back…')
    assert browser.run(DIALOG) == ['Go back to the vendor’s firmware?', text]
    browser.click('Cancel')
    assert not sent(server, '/fw-upload') and not sent(server, '/ota-back')


def settings_on_the_way_back(browser, server):
    """F11, B: what ends is said, and our own settings are removed only if the box is ticked, and only once the vendor's firmware is there."""
    ours = {'heatingAlgorithm': 0, 'pidFloor': 37, 'sensorFallback': True, 'boostDelta': 1.5}
    losses = "[...document.querySelectorAll('.losses li')].map(line => line.textContent)"
    box = 'Also remove the settings that only Open Thermostat knows'
    vendors = {'version': '3.0.0', 'built': '', 'build': '33' * 32, 'vendor': True}

    def stored():
        return {name: server.thermostat['settings'][name] for name in ours}

    for ticks, body in ((0, {}), (1, {'removeExtras': True}), (2, {})):
        open_update(browser, server, {'settings': ours, 'update': {'previous': vendors}})
        browser.click('Go back…')
        assert browser.run(losses) == ['PID floor 37 °C is not known there: PID can ask for less.',
                                       'Set CH min there if your boiler needs a lowest temperature. From 10 °C on, PID then goes on heating in a warm room too.',
                                       'Fallback to the built-in sensor ends.', 'Boost is +2 °C for 1 hour again.'], browser.run(losses)
        for _ in range(ticks):
            browser.click(box, 'checkbox')
        hint = browser.run("document.querySelector('.check-line .row-hint').textContent")
        assert hint.startswith('If Open Thermostat comes back' if ticks == 1 else 'They do no harm there'), hint
        browser.click('Go back', 'button', -1)
        assert sent(server, '/ota-back') == [body], sent(server, '/ota-back')
        assert (stored() == ours) == (ticks != 1), stored()

    for bad_flash, kept in ((True, True), (False, False)):
        open_update(browser, server, {'settings': ours, 'update': {'bad_flash': bad_flash}})
        browser.run(FAST)
        choose(browser, THERMOSTAT, FILES['vendor'], 'original-app.bin')
        browser.click('Install…')
        browser.click(box, 'checkbox')
        browser.click('Install', 'button', -1)
        for _ in range(80):
            if not server.thermostat['update']['steps']:
                break
            browser.wait(0.1)
        assert (stored() == ours) == kept, f'bad flash {bad_flash}: {stored()}'

    open_update(browser, server, {'settings': {'heatingAlgorithm': 3}, 'algo': {'openWindowEn': False}, 'update': {'previous': vendors}})
    browser.click('Go back…')
    assert browser.run(losses) == ['Hybrid’s open window detection is on again.'] and browser.run(DIALOG)[1].endswith('Leave the power on for a minute afterwards.'), browser.run(losses)
    open_update(browser, server, {'update': {'previous': vendors}, 'refuses': {'/config-state': 500}})
    browser.click('Go back…')
    assert browser.run(losses) == [] and browser.run(DIALOG)[0] == 'Go back to the vendor’s firmware?', 'the question does not depend on the settings'


def way_back_to_the_previous_version(browser, server):
    open_update(browser, server)
    assert not browser.run("document.body.innerText.includes('Previous version')"), 'nothing valid in the other slot'
    open_update(browser, server, {'update': {'previous': PREVIOUS, 'busy': True}})
    assert browser.run("document.querySelector('.card').innerText.split('\\n').filter(Boolean)") == ['Installed version', '1.2.0', 'Previous version', 'Kept in the second memory slot', '1.1.0', 'Go back…']
    browser.click('Go back…')
    assert browser.run(DIALOG) == ['Go back to 1.1.0?', 'The thermostat restarts with the previous version. Settings stay.']
    browser.click('Go back', 'button', -1)
    wait_for(browser, "document.querySelector('.message')")
    assert browser.run(MESSAGES) == ['Going back failed — Another update is running.']
    server.change({'update': {'busy': False}})
    browser.run(FAST)
    browser.click('Go back…')
    browser.click('Go back', 'button', -1)
    assert browser.run(INSTALLING) == ['Restarting…', 'This page opens again when the thermostat answers.'] and is_blocked(browser, 'Go back…')
    wait_for(browser, "document.querySelector('.card')?.innerText.startsWith('Installed version\\n1.1.0\\nPrevious version')")


def notices_about_a_version(browser, server):
    removed = {'from': '1.2.0', 'to': '1.3.0', 'build': NEW_BUILD, 'result': 'returned', 'reason': 'stm32', 'seen': False}
    open_update(browser, server, {'update': {'last': removed, 'rollback': False}})
    returned = ['warning', 'Version 1.3.0 did not work and was removed: no contact with the STM32. The thermostat runs Open Thermostat 1.2.0 again.']
    no_return = ['warning', 'This thermostat cannot return to the previous version by itself. Update only with a USB cable at hand.']
    assert browser.run(NOTICES) == [returned, no_return]
    server.change({'update': {'last': dict(removed, result='kept')}})
    browser.open(server.address + '/fwupdate')
    kept = 'Version 1.3.0 did not pass its trial: no contact with the STM32. It stays, because there is no other version that works. Install one that does.'
    assert browser.run(NOTICES) == [['warning', kept], no_return]
    browser.click('Dismiss')
    assert browser.run(NOTICES) == [no_return] and sent(server, '/ota-seen') == [{}]
    browser.open(server.address + '/fwupdate')
    assert browser.run(NOTICES) == [no_return], 'stays closed'
    server.change({'status': {'fwVersion': '1.3.0'}, 'update': {'trial': 60, 'rollback': True, 'last': None}})
    browser.open(server.address + '/fwupdate')
    assert browser.run(NOTICES) == [TRIAL]
    server.change({'update': {'trial': 0}})
    wait_for(browser, "!document.querySelector('.banners > .banner')", 12)


def update_that_lost_something(browser, server):
    """What answered before the update and does not at its confirmation is said once, with the way back (F08, 2). Nothing happens by itself."""
    confirmed = {'from': '1.2.0', 'to': '1.3.0', 'build': NEW_BUILD, 'result': 'confirmed', 'reason': '', 'seen': False}
    way_back = ' You can use “Go back…” to return to the version before.'
    open_update(browser, server, {'status': {'fwVersion': '1.3.0'}, 'update': {'previous': PREVIOUS, 'trial': 60, 'build': NEW_BUILD}})
    assert browser.run(NOTICES) == [TRIAL]
    server.change({'update': {'trial': 0, 'last': dict(confirmed, lost=['boiler'])}})
    boiler = ['warning', 'Since the update the boiler does not answer.' + way_back]
    wait_for(browser, f"{NOTICES}.some(([tone]) => tone === 'warning')", 12)
    assert browser.run(NOTICES) == [boiler] and browser.run("document.body.innerText.includes('Go back…')")
    for lost, previous, told in (
            (['room'], PREVIOUS, ['Since the update the room sensor does not answer.' + way_back]),
            (['boiler', 'room'], PREVIOUS, ['Since the update the boiler and the room sensor do not answer.' + way_back]),
            (['boiler'], None, ['Since the update the boiler does not answer.']),
            ([], PREVIOUS, []), (None, PREVIOUS, []), (['<b>x</b>', 'constructor'], PREVIOUS, [])):
        server.change({'update': {'previous': previous, 'last': confirmed if lost is None else dict(confirmed, lost=lost)}})
        browser.open(server.address + '/fwupdate')
        assert browser.run(NOTICES) == [['warning', text] for text in told], f'{lost}: {browser.run(NOTICES)}'
    server.change({'update': {'previous': PREVIOUS, 'last': dict(confirmed, lost=['boiler'])}})
    browser.open(server.address + '/fwupdate')
    browser.click('Dismiss')
    assert browser.run(NOTICES) == [] and sent(server, '/ota-seen') == [{}] and sent(server, '/ota-back') == []
    browser.open(server.address + '/fwupdate')
    assert browser.run(NOTICES) == [], 'stays closed'


def previous_version_is_found_later(browser, server):
    """Right after a start the thermostat does not know yet what is in the other slot (F08, 9). The page asks again, and only one round of questions goes on."""
    open_update(browser, server, {'status': {'fwVersion': '1.3.0'}, 'update': {'previous': PREVIOUS, 'looking': True, 'trial': 500, 'build': NEW_BUILD}})
    asked = lambda: len([request for request in server.requests if request['target'] == '/ota-state'])  # noqa: E731
    shown = "document.body.innerText.includes('Previous version')"
    browser.wait(5)  # two more questions, each with a new round
    assert browser.run(NOTICES) == [TRIAL] and not browser.run(shown) and asked() >= 4
    server.change({'update': {'looking': False}})
    wait_for(browser, shown, 4)
    before = asked()
    browser.wait(21)
    assert 2 <= asked() - before <= 3, f'{asked() - before} questions in 21 s, one every 10 s'
    assert browser.run("document.querySelectorAll('.card')[0].innerText.match(/Previous version/g).length") == 1


def restart_ends_a_trial(browser, server):
    """The questions before a restart say so, but only while the new version has not passed its checks. Resetting and restoring do not restart."""
    server.fixes = True
    warning = ' The version on trial will be removed.'
    for address, press, restarts in (('/system', 'Restart…', True), ('/system', 'Reset…', False), ('/system', CHOOSE_BACKUP, False), ('/connect', 'Forget…', True)):
        for update, warns in (({}, False), ({'trial': 60}, True), ({'trial': 60, 'passed': True}, False)):
            open_page(browser, server, address, changes={'update': update})
            browser.run("for (const section of document.querySelectorAll('details')) section.open = true")
            browser.run(press) if press == CHOOSE_BACKUP else browser.click(press)
            wait_for(browser, "document.querySelector('dialog')")
            assert browser.run(DIALOG)[1].endswith(warning) == (warns and restarts), f'{press[:9]} {update}: {browser.run(DIALOG)}'


def refused_during_an_update(browser, server):
    """Restoring and resetting wait for its end; the thermostat's own text says why."""
    server.fixes = True
    for address, press, action, wanted in (
            ('/system', 'Reset…', 'Reset settings', 'Request failed — Another update is running.'),
            ('/system', CHOOSE_BACKUP, 'Restore', 'Restore failed — Another update is running.'),
            ('/connect', 'Forget…', 'Forget network', 'Request failed — Another update is running.')):
        open_page(browser, server, address, changes={'update': {'busy': True}})
        browser.run("for (const section of document.querySelectorAll('details')) section.open = true")
        browser.run(press) if press == CHOOSE_BACKUP else browser.click(press)
        wait_for(browser, "document.querySelector('dialog')")
        browser.click(action, 'button', -1)
        wait_for(browser, "document.querySelector('.message')")
        assert browser.run(MESSAGES) == [wanted], browser.run(MESSAGES)


def two_presses_one_question(browser, server):
    server.fixes = True
    open_page(browser, server, '/system', hold='/ota-state')
    browser.click('Restart…')
    browser.click('Restart…')
    assert browser.run('waiting.length') == 1
    answer(browser, 200, '{"trial": 0}')
    assert browser.run("document.querySelectorAll('dialog').length") == 1
    browser.click('Cancel')
    browser.click('Restart…')
    assert browser.run('waiting.length') == 1, 'works again afterwards'


UPDATE_TESTS = [
    update_from_a_file, upload_is_refused, memory_cannot_be_written, an_old_answer_does_not_end_the_installation,
    connection_breaks_after_the_whole_file, connection_and_thermostat_are_gone, older_failure_is_not_the_reason, missed_end_is_found_out, file_written_anew_in_firefox, file_written_anew_after_choosing,
    failed_chip_upload_can_be_repeated, another_update_is_followed, going_back_during_the_trial, update_that_lost_something, previous_version_is_found_later, refused_during_an_update, two_presses_one_question, questions_about_the_vendors_firmware, settings_on_the_way_back, way_back_to_the_previous_version, notices_about_a_version, restart_ends_a_trial,
    file_tells_what_it_is, each_field_refuses_the_wrong_file, limit_of_the_slot, file_dropped_beside_the_field, password_note,
    file_field_has_its_button_in_the_middle, original_page_without_the_switch,
]
