#!/usr/bin/env python3
"""Checks the update from a file on the web server of the whole firmware in the emulator, up to the restart into the new version. Usage:
  OT3_EMULATOR="-accel tcg,thread=single" tests/network/emulated/run_unit.sh python3 -I tests/update/emulator/web_check.py PORT [checks]
Checks: first_state refusals damaged two_at_once failures_in_a_row good (all of them without a name), show_failures=ROUNDS, which only prints the memory, and
confirmed, the end of the trial after `good`, only with OT3_GDB_SCRIPT=tests/update/emulator/whole_restarts.py, because without it the new version hangs at the display.
This script needs OT3_ROOT, the top folder of this working copy, in its environment too.
Why one thread for both cores: with two the emulator itself can crash while one core writes the flash and the other runs. One thread hides races of ours as well.
Needs firmware/build.sh emulator, or the variant in OT3_VARIANT. The new version is the running one under another name. More of what happens after the restart is the
matter of run.py and whole_updates.py. Exit code 1 if something is wrong."""
import hashlib
import http.client
import json
import os
import pathlib
import re
import socket
import struct
import sys
import time

TOP = pathlib.Path(__file__).resolve().parents[3]
BUILD = TOP / 'firmware/build' / os.environ.get('OT3_VARIANT', 'emulator')
IMAGE, FLASH = BUILD / 'open_thermostat3_emulator.bin', BUILD / 'emulated_flash.bin'
CONSOLE = TOP / 'firmware/build/unit.console'
HOST, PORT = '127.0.0.1', 0
SLOT_BYTES = 0x3D0000
CHIP_AT, HAS_SUM_AT, VERSION_AT, PROJECT_AT, BUILD_AT, PARTITIONS_AT = 12, 23, 48, 80, 176, 0x8000
AREAS = {'nvs': (0x9000, 0x5000), 'otadata': (0xE000, 0x2000), 'app0': (0x10000, SLOT_BYTES), 'app1': (0x3E0000, SLOT_BYTES), 'nvs1': (0x7B0000, 0x40000)}
FILE, JSON = {'Content-Type': 'application/octet-stream'}, {'Content-Type': 'application/json'}


def expect(condition, text):
    if not condition:
        raise AssertionError(text)


def ask(method, path, body=None, headers=(), connection=None):
    own = connection or http.client.HTTPConnection(HOST, PORT, timeout=60)
    own.request(method, path, body, dict(headers))
    answer = own.getresponse()
    text = answer.read().decode()
    if connection is None:
        own.close()
    return answer.status, text


def state():
    status, text = ask('GET', '/ota-state')
    expect(status == 200, f'/ota-state: {status} {text}')
    return json.loads(text)


def progress():
    return ask('GET', '/ota-progress')[1]


def refused(answer, status, code):
    expect(answer[0] == status and json.loads(answer[1])['error'] == code, f'{answer}, expected {status} {code}')


def refused_soon(request, status, code):
    """The answer to an upload leaves a moment before the update lock is free. If the next request is quicker, it hears "busy", but not for long."""
    begin, count = time.monotonic(), 0
    while (answer := request())[0] == 409 and time.monotonic() - begin < 1:
        count += 1
        time.sleep(0.05)
    refused(answer, status, code)
    if count:
        print(f'    before "{code}": busy {count} times, {time.monotonic() - begin:.1f} s until the right answer', flush=True)


def changed(places):
    """The running program with other bytes at these places, and with the right sums."""
    image = bytearray(IMAGE.read_bytes()[:-32])
    for place, content in places.items():
        for byte in image[place:place + len(content)] + content:
            image[-1] ^= byte
        image[place:place + len(content)] = content
    return bytes(image) + hashlib.sha256(image).digest()


def renamed(version):
    """The running program as if it had been built again under this name."""
    return changed({VERSION_AT: version.encode().ljust(32, b'\0'), BUILD_AT: hashlib.sha256(version.encode()).digest()})


def begun(file, length):
    """An upload of which only `file` has been sent so far."""
    connection = socket.create_connection((HOST, PORT), timeout=60)
    head = f'POST /fw-upload HTTP/1.1\r\nHost: {HOST}\r\nContent-Type: application/octet-stream\r\nContent-Length: {length}\r\n\r\n'
    connection.sendall(head.encode() + file)
    return connection


def wait_for(condition, seconds, text):
    end = time.monotonic() + seconds
    while not condition():
        expect(time.monotonic() < end, text)
        time.sleep(0.5)


def check_first_state():
    now = state()
    expect(now['installed']['version'] and now['previous'] is None and now['slot'] == SLOT_BYTES, now)
    expect(now['trial'] == 0 and now['last'] is None and now['password'] is False, now)
    expect(progress() == 'idle:', progress())


def check_refusals():
    refused(ask('POST', '/fw-upload', b'x' * 5000, {'Content-Type': 'text/plain'}), 415, 'type')
    refused(ask('POST', '/fw-upload', b'x' * 5000, FILE | {'Origin': 'http://example.com'}), 403, 'foreign')
    refused(ask('POST', '/ota-back', b'true', JSON), 400, 'json')
    refused(ask('POST', '/ota-back', b'{}', JSON), 404, 'none')
    expect(ask('POST', '/ota-seen', b'{}', JSON)[0] == 200, '/ota-seen')


def check_damaged(file):
    broken = bytearray(file)
    broken[len(file) // 2] ^= 4
    connection = http.client.HTTPConnection(HOST, PORT, timeout=120)
    status, text = ask('POST', '/fw-upload', bytes(broken), FILE, connection)
    expect(status == 400 and json.loads(text)['error'] == 'damaged', f'{status} {text}')
    expect(ask('GET', '/ota-progress', connection=connection)[1].startswith('fail:0:'), 'progress after a damaged file')
    connection.close()
    expect(state()['previous'] is None, 'something was written')


def check_two_at_once(file):
    """The page and other requests go on during an upload; a second upload hears that it is one too many; a lost connection frees the way."""
    first = begun(file[:200_000], len(file))
    wait_for(lambda: progress().startswith('run:'), 30, 'the upload does not begin')
    refused(ask('POST', '/fw-upload', file[:3000], FILE), 409, 'busy')
    refused(ask('POST', '/ota-back', b'{}', JSON), 409, 'busy')
    begin = time.monotonic()
    expect(ask('GET', '/config-state')[0] == 200, '/config-state during an upload')
    expect(time.monotonic() - begin < 5, 'the web server waits for the upload')
    first.close()
    wait_for(lambda: progress().startswith('fail:0:'), 60, f'after a lost connection: {progress()}')
    wait_for(lambda: ask('POST', '/ota-back', b'{}', JSON)[0] == 404, 30, 'the lock stays taken')


def answer_to_part(part, length):
    """What an upload hears of which only this part comes."""
    connection = begun(part, length)
    answer = http.client.HTTPResponse(connection)
    answer.begin()
    text = answer.read().decode()
    connection.close()
    return answer.status, text


def memory():
    """Bytes of internal memory, free and the largest block, each time that the unit has written them. It does so every 5 s."""
    return [tuple(map(int, line)) for line in re.findall(r'internal memory: (\d+) left, lowest \d+, block (\d+)', CONSOLE.read_text(errors='replace'))]


def flash():
    """A sum of every area of the flash that an update writes."""
    with FLASH.open('rb') as file:
        sums = {}
        for name, (start, size) in AREAS.items():
            file.seek(start)
            sums[name] = hashlib.sha256(file.read(size)).hexdigest()
    return sums


def kinds_of_failure(file):
    full = bytearray(b'\xe9' + bytes(PARTITIONS_AT + 4095))
    full[PARTITIONS_AT:PARTITIONS_AT + 2] = b'\xaa\x50'
    broken = bytearray(file)
    broken[-5000] ^= 1
    return {
        'stm32': struct.pack('<II', 0x20010000, 0x08000101) + bytes(5000), 'packed': b'\x1f\x8b' + bytes(5000), 'full': bytes(full),
        'notfw': bytes(5000), 'chip': file[:CHIP_AT] + b'\x05' + file[CHIP_AT + 1:], 'project': changed({PROJECT_AT: b'another\0'}),
        'nosum': file[:HAS_SUM_AT] + b'\0' + file[HAS_SUM_AT + 1:], 'cut': file[:-1000], 'damaged': bytes(broken),
        'unit': changed({PROJECT_AT: b'ot-thermostat-ard-idf\0'}),
    }


def fail_in_every_way(file):
    """14 requests that are refused or break off, one after the other."""
    for code, content in kinds_of_failure(file).items():
        refused_soon(lambda content=content: ask('POST', '/fw-upload', content, FILE), 400, code)
    refused_soon(lambda: answer_to_part(file[:3000], SLOT_BYTES + 1), 413, 'size')
    refused_soon(lambda: answer_to_part(file[:300_000], len(file)), 408, 'timeout')
    begun(file[:300_000], len(file)).close()
    wait_for(lambda: progress().startswith('fail:0:') and progress().endswith(':lost'), 60, 'an upload that broke off is not "lost"')
    refused_soon(lambda: ask('POST', '/ota-back', b'{}', JSON), 404, 'none')


def check_failures_in_a_row(file):
    """Every kind of failure, twice: the memory that an upload takes comes back each time, and nothing is written into the flash."""
    count = len(memory())
    wait_for(lambda: len(memory()) >= count + 4, 60, 'the unit does not tell its memory')
    before, content = tuple(map(max, zip(*memory()[-3:]))), flash()
    for count in (14, 28):
        fail_in_every_way(file)
        begin, told = time.monotonic(), len(memory())
        # What a closed connection leaves in lwIP goes after two minutes. Only what the unit writes from now on counts, twice in a row: the line before may be
        # older than the last failure.
        while len(new := memory()[told:]) < 2 or any(now < then for line in new[-2:] for now, then in zip(line, before)):
            expect(time.monotonic() - begin < 180, f'memory before {before}, now {new[-2:]}')
            time.sleep(0.5)
        print(f'    {count} failures; free and largest block before {before}, at once {new[0]}, after {time.monotonic() - begin:.0f} s {new[-1]}', flush=True)
        changed_areas = [name for name, now in flash().items() if now != content[name]]
        expect(not changed_areas, f'written into the flash after {count} failures: {changed_areas}')


def show_failures(file, rounds):
    """The same `rounds` times without judging the memory: it only prints it, 30 s after every round."""
    time.sleep(11)
    print(f'    before: free and largest block {memory()[-1]}', flush=True)
    for count in range(1, rounds + 1):
        fail_in_every_way(file)
        time.sleep(30)
        print(f'    {count * 14} failures: {memory()[-1]}', flush=True)


def check_good(file):
    place = CONSOLE.stat().st_size
    status, text = ask('POST', '/fw-upload', file, FILE)
    expect(status == 200 and json.loads(text) == {'ok': True, 'id': '9.9.9'}, f'{status} {text}')
    seen = []

    def is_done():
        seen.append(progress())
        return seen[-1].startswith('done:100:')
    wait_for(is_done, 240, f'not written: {seen[-3:]}')
    # The chip says that it starts, and then the program its own name: our bootloader is silent. Only what comes after the start counts, not what the old one wrote.
    start = r'rst:0x.*this version is on trial.*version 9\.9\.9 of [^\n]* in app1'
    wait_for(lambda: re.search(start, CONSOLE.read_bytes()[place:].decode(errors='replace'), re.DOTALL), 60, 'the new version does not start on trial in app1')
    expect(CONSOLE.read_bytes()[place:].count(b'rst:0x') == 1, 'more than one start')


def check_confirmed():
    """The page of the new version tells the end of its trial."""
    def is_over():
        try:
            return state()['last'] is not None
        except (OSError, http.client.HTTPException):
            return False    # it starts
    time.sleep(12)
    wait_for(is_over, 240, 'the trial does not end')
    now = state()
    expect((now['installed']['version'], now['trial'], now['last']['to'], now['last']['result']) == ('9.9.9', 0, '9.9.9', 'confirmed'), now)


def main():
    global PORT
    PORT = int(sys.argv[1])
    file = renamed('9.9.9')
    own = IMAGE.read_bytes()[VERSION_AT:VERSION_AT + 32].split(bytes(1))[0].decode()
    print(f'{IMAGE.parent.name}, version {own}', flush=True)
    checks = {'first_state': (check_first_state,), 'refusals': (check_refusals,), 'damaged': (check_damaged, file), 'two_at_once': (check_two_at_once, file),
              'failures_in_a_row': (check_failures_in_a_row, file), 'good': (check_good, file)}
    names = sys.argv[2:] or list(checks)
    checks['confirmed'] = (check_confirmed,)
    checks |= {f'show_failures={rounds}': (show_failures, file, rounds) for rounds in range(1, 13)}
    for name in names:
        check, *arguments = checks[name]
        begin = time.monotonic()
        try:
            check(*arguments)
        except (AssertionError, OSError, http.client.HTTPException, ValueError) as fault:
            sys.exit(f'FAILED {name}: {type(fault).__name__} {fault}')
        print(f'ok  {name}  {time.monotonic() - begin:.0f} s', flush=True)


if __name__ == '__main__':
    main()
