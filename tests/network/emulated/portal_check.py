#!/usr/bin/env python3
"""Checks the set-up portal in the emulator. Needs two starts of the unit, because the emulator cannot restart it by itself. The second one goes on with
the flash of the first:

  tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/portal_check.py PORT forget
  OT3_KEEP_FLASH=1 tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/portal_check.py PORT setup

"unsteady" in place of "setup" stores another network; the start after that, with "losses", checks B150.
For B144: "damage" without a unit, then "closed" with one that keeps the flash.

The emulator has no Wi-Fi: emulator/emulated_radio.h plays the networks "Emulated" and "Nowhere". The driver itself is not checked here."""
import json
import os
import re
import struct
import sys
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import web_check  # noqa: E402
from web_check import JSON, ask, expect, socket_opens, state  # noqa: E402

SETUP_PAGE = 'http://192.168.4.1/'
LONGEST_TRY_S = 60
LONGEST_CHANGE_S = 15
LONGEST_LOSSES_S = 700
IN_USE = 0xFFFFFFFE   # state of a page of the storage (nvs_constants.h)
NEWER_VERSION = 0xFD   # it counts down, ours is 0xFE
SPARE_BYTES = 512  # what other tasks happen to hold at that moment


def forget():
    """Deletes the stored network, as "Reset WiFi" on the page does. The unit wants to restart then, which ends this run."""
    status, _, text = ask('POST', '/reset-wifi', '{}', JSON)
    expect(status == 200, f'/reset-wifi: {status} {text}')
    time.sleep(3)
    return 'the network is forgotten'


def try_network(name, password):
    """What the page does: sends the data and asks until the result is there."""
    status, _, text = ask('POST', '/api/configure', json.dumps({'ssid': name, 'password': password}), JSON)
    expect(status == 200 and json.loads(text)['success'], f'/api/configure: {status} {text}')
    end = time.monotonic() + LONGEST_TRY_S
    while (answer := state('/api/status'))['state'] == 'connecting':
        expect(time.monotonic() < end, f'{name} is still being tried')
        time.sleep(0.2)
    return answer


def damage():
    """Before a start that keeps the flash: the storage of the settings looks as if a newer ESP-IDF had written it, which this one refuses to open.
    With mere rubbish it would begin a new one."""
    content = struct.pack('<IB', 0, NEWER_VERSION) + bytes([255] * 19)
    page = struct.pack('<I', IN_USE) + content + struct.pack('<I', zlib.crc32(content, 0xFFFFFFFF))
    firmware = Path(__file__).resolve().parents[3] / 'firmware'
    offset, size = re.search(r'^nvs,.*?(0x\w+),\s*(0x\w+)', (firmware / 'partitions.csv').read_text(), re.MULTILINE).groups()
    with (firmware / 'build' / os.environ.get('OT3_VARIANT', 'emulator') / 'emulated_flash.bin').open('r+b') as flash:
        flash.seek(int(offset, 16))
        flash.write(page.ljust(int(size, 16), bytes([255])))
    return 'the storage is damaged'


def closed():
    """B144: without a storage the unit is set up and heats all the same, until the next restart."""
    first = state('/api/status')
    expect(first['state'] == 'idle' and first['nvsStatus'] == 'FAILED', f'{first}')
    answer = try_network('Emulated', 'right password')
    expect(answer['state'] == 'connected' and answer['notSaved'] == ['wifi'], f'{answer}')
    expect(ask('POST', '/api/done', '{}', JSON)[0] == 200, '/api/done')
    time.sleep(2)
    web_check.save(chMax=47)
    expect(state('/config-state')['chMax'] == 47, 'chMax was not taken')
    browser = web_check.Browser()
    browser.send('c_mode=heat')
    browser.send('c_target=21.5')
    end = time.monotonic() + LONGEST_CHANGE_S
    while ((now := browser.state())['c_mode'], now['c_target']) != ('heat', '21.5'):
        expect(time.monotonic() < end, f'mode and target were not taken: {now}')
    status = state('/system-status')
    expect(status['nvsStatus'] == 'FAILED' and 'wifi' in status['notSaved'], f'{status}')
    return 'ok'


def unsteady():
    """Stores the network that goes away 100 times from the next start on."""
    answer = try_network('Unsteady', 'any password')
    expect(answer['state'] == 'connected' and 'notSaved' not in answer, f'{answer}')
    expect(ask('POST', '/api/done', '{}', JSON)[0] == 200, '/api/done')
    return 'the network "Unsteady" is stored'


def losses():
    """B150: 100 losses of the connection cost no memory. The first one is left out, because some memory is only taken when it is needed."""
    console = Path(__file__).resolve().parents[3] / 'firmware/build/unit.console'
    end = time.monotonic() + LONGEST_LOSSES_S
    while 100 not in (left := memory_after_losses(console)):
        expect(time.monotonic() < end, f'only {max(left, default=0)} losses')
        time.sleep(1)
    expect('chMax' in state('/config-state'), 'no settings after the losses')
    first, last = left[1], left[100]
    expect(last[0] >= first[0] - SPARE_BYTES and last[1] >= first[1] - SPARE_BYTES, f'{first} bytes after the first loss, {last} after the last')
    return f'{first} bytes and block after the first loss, {last} after 100'


def memory_after_losses(console):
    found = re.findall(r'after (\d+) losses: (\d+) bytes left, block (\d+)', console.read_text(errors='replace'))
    return {int(count): (int(free), int(block)) for count, free, block in found}


def setup():
    status, _, page = ask('GET', '/')
    expect(status == 200 and '/api/scan' in page, f'not the set-up page: {status} {page[:80]}')
    for path in ('/heating', '/config-state', '/generate_204', '/hotspot-detect.html'):
        status, answer, _ = ask('GET', path)
        expect(status == 302 and answer.get('Location') == SETUP_PAGE, f'{path}: {status} {answer}')
    expect(ask('GET', '/connecttest.txt')[2] == 'Microsoft NCSI', '/connecttest.txt')
    for path in ('/save-config', '/restart', '/reset-config'):
        expect(ask('POST', path, '{}', JSON)[0] == 404, f'{path} can be reached from the open network')
    expect(not socket_opens(), 'the WebSocket opens in the open network')

    first = state('/api/status')
    expect(first['state'] == 'idle' and first['host'].endswith('.local'), f'{first}')
    names = [network['ssid'] for network in state('/api/scan')]
    expect(names == ['Emulated', 'Nowhere'], f'found: {names}')

    answer = try_network('Nowhere', 'any password')
    expect((answer['state'], answer['reason']) == ('failed', 'Network not found'), f'{answer}')
    answer = try_network('Home', 'wrong-password')
    expect((answer['state'], answer['reason']) == ('failed', 'Incorrect password'), f'{answer}')
    answer = try_network('Emulated', 'right password')
    expect(answer['state'] == 'connected' and answer['ip'] and 'notSaved' not in answer, f'{answer}')

    expect(ask('POST', '/api/done', '{}', JSON)[0] == 200, '/api/done')
    time.sleep(2)
    settings = state('/config-state')
    expect('chMax' in settings, f'not the settings: {settings}')
    status, _, page = ask('GET', '/')
    expect(status == 200 and '/api/scan' not in page, 'the set-up page is still there')
    return 'ok'


if __name__ == '__main__':
    web_check.PORT = 0 if sys.argv[2] == 'damage' else int(sys.argv[1])
    try:
        print({'forget': forget, 'setup': setup, 'unsteady': unsteady, 'losses': losses, 'damage': damage, 'closed': closed}[sys.argv[2]]())
    except (web_check.Failure, OSError, ValueError, KeyError) as problem:
        sys.exit(f'FAILED: {type(problem).__name__}: {problem}')
