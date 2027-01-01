#!/usr/bin/env python3
"""Checks the web server of a running unit in the emulator. Usage: web_check.py PORT [name of a check ...]

Start the unit before: OT3_WEB_PORT=PORT firmware/emulate.sh emulator 900. Talks to 127.0.0.1 only. The unit starts with default settings;
the checks put back what they change. Exit code 1 if something is wrong."""
import base64
import gzip
import http.client
import json
import os
import re
import socket
import struct
import sys
import time

HOST = '127.0.0.1'
PORT = 0
PAGES = ('/', '/heating', '/config', '/dhw', '/fwupdate', '/schedule', '/sensor', '/connect', '/system', '/algo', '/login')
STATES = ('/config-state', '/schedule-state', '/sensor-config-state', '/system-status', '/system-data', '/config-thermostat-state', '/wifi-state',
          '/algo-state', '/last-scan-results', '/download-config')
JSON = {'Content-Type': 'application/json'}
WEB_CONNECTIONS = 7
FILLING_CHANGES = 900   # enough to fill every buffer on the way to a browser that does not read: at 431 it was 4 of 7, whatever the time
CLOSED_AFTER_S = 5   # without room for so long
LONGEST_FILL_S = 600
LONGEST_S = 4   # nobody waits for a browser that does not read; this is for the emulator's own delays (2.4 s seen). Without the correction 6.9 s


class Failure(Exception):
    """A check has found something."""


def expect(condition, text):
    if not condition:
        raise Failure(text)


def ask(method, path, body=None, headers=(), timeout=20):
    """Status, headers and body of one request on a connection of its own."""
    connection = http.client.HTTPConnection(HOST, PORT, timeout=timeout)
    try:
        connection.request(method, path, body if body is None or isinstance(body, bytes) else body.encode(), dict(headers))
        answer = connection.getresponse()
        data = answer.read()
    finally:
        connection.close()
    if answer.getheader('Content-Encoding') == 'gzip':
        data = gzip.decompress(data)
    return answer.status, dict(answer.getheaders()), data.decode()


def state(path='/config-state', headers=()):
    status, _, text = ask('GET', path, headers=headers)
    expect(status == 200, f'{path}: {status} {text}')
    return json.loads(text)


def save(**fields):
    status, _, text = ask('POST', '/save-config', json.dumps(fields), JSON)
    expect(status == 200, f'/save-config {fields}: {status} {text}')


class Browser:
    """A WebSocket. With reads=False it takes nothing any more after the handshake, like a phone that has left the house."""

    def __init__(self, reads=True, headers=''):
        self.socket = socket.socket()
        if not reads:
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
        self.socket.settimeout(20)
        self.socket.connect((HOST, PORT))
        key = base64.b64encode(os.urandom(16)).decode()
        self.socket.sendall((f'GET /ws HTTP/1.1\r\nHost: {HOST}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\n'
                             f'Sec-WebSocket-Version: 13\r\n{headers}\r\n').encode())
        self.data = b''
        while b'\r\n\r\n' not in self.data:
            piece = self.socket.recv(4096 if reads else 1)
            expect(piece, 'the WebSocket was refused')
            self.data += piece
        head, self.data = self.data.split(b'\r\n\r\n', 1)
        expect(head.startswith(b'HTTP/1.1 101'), head.decode())

    def take(self, count):
        while len(self.data) < count:
            piece = self.socket.recv(4096)
            expect(piece, 'the thermostat has closed the WebSocket')
            self.data += piece
        taken, self.data = self.data[:count], self.data[count:]
        return taken

    def receive(self):
        kind, length = self.take(2)
        if length == 126:
            length = struct.unpack('>H', self.take(2))[0]
        return kind & 15, self.take(length).decode()

    def state(self):
        """The next message that is a state."""
        while True:
            kind, text = self.receive()
            if kind == 1 and text.startswith('{'):
                return json.loads(text)

    def send(self, text):
        mask, data = os.urandom(4), text.encode()
        self.socket.sendall(bytes([0x81, 0x80 | len(data)]) + mask + bytes(byte ^ mask[place % 4] for place, byte in enumerate(data)))

    def close(self):
        self.socket.close()


def check_pages():
    """Every page and every file that a page names."""
    version = state('/system-status')['fwVersion']
    files = set()
    for path in PAGES:
        status, headers, text = ask('GET', path)
        expect(status == 200 and headers['Content-Type'] == 'text/html', f'{path}: {status} {headers}')
        expect(headers['Cache-Control'] == 'no-cache', f'{path}: {headers}')
        expect('/a/VERSION/' not in text, f'{path}: placeholder left')
        files.update(re.findall(r'"(/a/[^"]+)"', text))
    for path in sorted(files):
        status, headers, _ = ask('GET', path)
        expect(status == 200 and 'immutable' in headers['Cache-Control'], f'{path}: {status} {headers}')
        expect(path.startswith(f'/a/{version}/'), f'{path} is not below {version}')
    for path in ('/a/0.0.1/js/dial.js', '/nothing', '/js/', '/a/'):
        expect(ask('GET', path)[0] == 404, path)
    return f'{len(PAGES)} pages, {len(files)} files, version {version}'


def check_states():
    for path in STATES:
        state(path)
    expect(ask('GET', '/ota-progress')[2] == 'idle:', '/ota-progress')
    return f'{len(STATES)} answers'


def check_settings():
    """Saved, read back, refused."""
    before = state()['chMax']
    save(chMax=57)
    expect(state()['chMax'] == 57, 'chMax was not taken')
    save(chMax=before)
    status, _, text = ask('POST', '/save-config', '{"chMax":41', JSON)
    expect(status == 400 and state()['chMax'] == before, f'broken JSON: {status} {text}')
    expect(ask('POST', '/restart', 'x=1', {'Content-Type': 'application/x-www-form-urlencoded'})[0] == 415, '/restart by a form')
    expect(ask('POST', '/save-config', b' ' * 16385, JSON)[0] == 400, 'a body that is too long')
    return 'ok'


def check_live():
    """The state comes at once, after a change and every 5 s."""
    browser = Browser()
    first = browser.state()
    browser.send('c_mode=heat')
    browser.send('c_target=19.5')
    begun = time.monotonic()
    while browser.state()['c_target'] != '19.5':
        expect(time.monotonic() - begun < 5, 'the change does not come back')
    delay = time.monotonic() - begun
    waits = []
    for _ in range(2):
        begun = time.monotonic()
        browser.state()
        waits.append(time.monotonic() - begun)
    expect(4 < waits[-1] < 7, f'period {waits}')
    browser.send(f"c_target={first['c_target']}")
    browser.send(f"c_mode={first['c_mode']}")
    browser.state()
    browser.close()
    return f'change after {delay * 1000:.0f} ms, period {waits[-1]:.1f} s'


def socket_opens(headers=''):
    try:
        Browser(headers=headers).close()
    except (Failure, OSError):
        return False
    return True


def log_in(password):
    """The header that shows the login."""
    status, answer, _ = ask('POST', '/login', json.dumps({'password': password}), JSON)
    expect(status == 200, f'login: {status}')
    return {'Cookie': answer['Set-Cookie'].split(';')[0]}


def check_hold():
    """Without a clock the page gets the seconds that are left; the emulator has none."""
    browser = Browser()
    expect('holdLeft' not in browser.state(), 'holdLeft without a hold')
    status, _, text = ask('POST', '/hold', '{"mode":"boost","temp":23,"minutes":60}', JSON)
    expect(status == 200, f'/hold: {status} {text}')
    try:
        now = browser.state()
        while now['holdMode'] != 'boost':
            now = browser.state()
        expect(now['holdUntil'] == 0 and 3590 <= now.get('holdLeft', 0) <= 3600, f'{now}')
    finally:
        ask('POST', '/hold', '{"mode":"off"}', JSON)
        browser.close()
    return f"left {now['holdLeft']} s"


def check_outside():
    """What the heating curve works with: the same in both answers (the page's part of spec 03c, 4.3)."""
    result = []
    before = state()['outsideSource']
    for source in (1, 3, 4):
        save(outsideSource=source)
        time.sleep(3)
        system, heating = state('/system-status'), state('/config-thermostat-state')
        told = {name: heating[name] for name in ('curveOutsideState', 'curveOutsideTemp', 'outsideTemp')}
        expect(told == {name: system[name] for name in told}, f'source {source}: {told}, /system-status differs')
        expect(told['curveOutsideState'] in ('live', 'last', 'assumed', 'none'), f'source {source}: {told}')
        expect((told['curveOutsideTemp'] is None) == (told['curveOutsideState'] == 'none'), f'source {source}: {told}')
        expect(told['outsideTemp'] is None or told['curveOutsideState'] == 'live', f'source {source}: {told}')
        result.append(f"source {source} {told['curveOutsideState']} {told['curveOutsideTemp']}")
    save(outsideSource=before)
    return result


def check_login():
    save(webAuthEn=True, webAuthPass='pass word')
    cookie = {}
    try:
        chrome = 'application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/apng,*/*;q=0.8,application/signed-exchange;v=b3;q=0.7'
        # B153: the original looks at the first 127 characters only. Chrome's header is longer; then the same with text/html behind them; then far longer ones.
        for accept in (f'text/html,{chrome}', f'{chrome},text/html', 'text/html,' + 'x' * 1000, 'x' * 1000 + ',text/html'):
            status, answer, _ = ask('GET', '/', headers={'Accept': accept})
            expect(status == 302 and answer['Location'] == '/login', f'{status} {answer}')
        expect(ask('GET', '/config-state')[0] == 401, 'settings without a login')
        expect(ask('GET', '/login')[0] == 200, 'the login page')
        expect(ask('POST', '/login', '{"password":"wrong"}', JSON)[0] == 401, 'wrong password')
        expect(not socket_opens(), 'the WebSocket opens without a login')
        cookie = log_in('pass word')
        state(headers=cookie)
        expect(socket_opens(f"Cookie: {cookie['Cookie']}\r\n"), 'the WebSocket with a login')
    finally:
        ask('POST', '/save-config', '{"webAuthEn":false}', JSON | (cookie or log_in('pass word')))
    expect(ask('GET', '/config-state')[0] == 200, 'the login is still on')
    return 'ok'


def check_long_password():
    """B111: the server takes a whole Authorization line, so every password that can be set also works as Bearer."""
    password = 'p' * 241
    save(webAuthEn=True, webAuthPass=password)
    try:
        for given, wanted in ((password, 200), (password[:-1], 401), (password + 'p', 401)):
            status, _, text = ask('POST', '/api/set', '{}', JSON | {'Authorization': f'Bearer {given}'})
            expect(status == wanted, f'Bearer with {len(given)} characters: {status} {text}')
    finally:
        ask('POST', '/save-config', '{"webAuthEn":false}', JSON | log_in(password))
    expect(ask('GET', '/config-state')[0] == 200, 'the login is still on')
    return 'ok'


def check_long_bodies():
    """No address takes more than its buffer holds, with or without a login."""
    before = state('/system-status')['uptime']
    paths = ['/logout', '/login', '/save-config', '/upload-config', '/api/set', '/hold', '/restart', '/reset-wifi', '/unknown']
    for path in paths:
        for length in (16385, 60000, 100000):
            with socket.create_connection((HOST, PORT), 20) as upload:
                upload.sendall(f'POST {path} HTTP/1.1\r\nHost: {HOST}\r\nContent-Type: application/json\r\nContent-Length: {length}\r\n\r\n'.encode())
                try:
                    upload.sendall(b'x' * length)
                    answer = upload.recv(4096)
                except OSError:
                    answer = b''
                status = answer.split(b'\r\n')[0]
                expect(path == '/logout' or b' 200 ' not in status, f'{path} with {length} bytes: {status}')
    expect(state('/system-status')['uptime'] >= before, 'the unit has started again')   # whole seconds, and this can take less than one
    return f'{len(paths) * 3} requests'


def check_silent_upload():
    """A body that stops ends after 5 s, and the next request is served."""
    begun = time.monotonic()
    with socket.create_connection((HOST, PORT), 20) as upload:
        upload.sendall(f'POST /save-config HTTP/1.1\r\nHost: {HOST}\r\nContent-Type: application/json\r\nContent-Length: 500\r\n\r\n{{"chMax":'.encode())
        answer = upload.recv(4096)
    waited = time.monotonic() - begun
    expect(b' 408 ' in answer.split(b'\r\n')[0], f'{answer[:80]}')
    expect(4 < waited < 7, f'{waited:.1f} s')
    state()
    return f'408 after {waited:.1f} s'


def outlast(count):
    """Browsers without room. The thermostat goes on and closes each of them once."""
    # The host would take 2.6 MB for each of them, and the unit would never notice. Possible in the network of run_unit.sh only.
    with open('/proc/sys/net/ipv4/tcp_wmem', 'w', encoding='ascii') as buffers:
        buffers.write('4096 4096 4096')
    gone = [Browser(reads=False) for _ in range(count)]
    begun, answers, slowest, target = time.monotonic(), 0, 0, 20
    full = None
    while full is None or time.monotonic() - full < 2 * CLOSED_AFTER_S:
        expect(time.monotonic() - begun < LONGEST_FILL_S, f'only {answers} changes')
        target = 41 - target   # every change is a new state for all browsers
        asked = time.monotonic()
        try:
            ask('POST', '/upload-config', json.dumps({'roomSp': target}), JSON, timeout=60)
            answers += 1
        except OSError:
            pass   # its place was given to another connection
        slowest = max(slowest, time.monotonic() - asked)
        if full is None and answers >= FILLING_CHANGES:
            full = time.monotonic()
    uptime = state('/system-status')['uptime']
    closed = 0
    for browser in gone:
        browser.socket.settimeout(2)
        try:
            while browser.socket.recv(65536):
                pass
            closed += 1
        except TimeoutError:
            pass
        except OSError:
            closed += 1
        browser.close()
    asked = time.monotonic()
    newcomer = Browser()
    joined = time.monotonic() - asked
    has_target = 'c_target' in newcomer.state()
    waited = time.monotonic() - asked
    newcomer.close()
    expect(has_target and waited < 2, f'a new browser joins after {joined:.1f} s and has the state after {waited:.1f} s; '
           f'before: {closed} of {count} closed, {answers} answers, the slowest after {slowest:.1f} s')
    figures = (f'{closed} of {count} closed, {answers} answers, the slowest after {slowest:.1f} s, a new browser after {waited:.1f} s, '
               f'uptime {uptime} s')
    expect(answers > 0 and closed == count and slowest < LONGEST_S, figures)
    return figures


def check_none_gone():
    """The same load for comparison."""
    return outlast(0)


def check_one_gone():
    return outlast(1)


def check_all_gone():
    return outlast(WEB_CONNECTIONS)


CHECKS = {name.removeprefix('check_'): check for name, check in list(globals().items()) if name.startswith('check_')}


def main(port, *names):
    global PORT
    PORT = int(port)
    failed = False
    for name in names or CHECKS:
        begun = time.monotonic()
        try:
            result = CHECKS[name]()
        except (Failure, OSError, http.client.HTTPException, KeyError, ValueError) as error:
            result, failed = f'WRONG: {type(error).__name__} {error}', True
        print(f'{name:14} {time.monotonic() - begun:5.1f} s  {result}', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    if len(sys.argv) < 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
