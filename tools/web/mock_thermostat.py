#!/usr/bin/env python3
"""A small simulated thermostat for working on the web page: serves a folder of page files and answers specs 03c and 04b.

    mock_thermostat.py FOLDER [--port 8080] [--scenario heating]

FOLDER holds index.html, heating.html, ... and the files they load. Listens on 127.0.0.1 only.
Control while it runs: GET /mock/scenarios, POST /mock/scenario (name as text), POST /mock/change (JSON, see mock_scenarios.py),
GET /mock/requests (everything received since the last scenario).
"""

import argparse
import base64
import hashlib
import json
import mimetypes
import re
import secrets
import struct
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

import mock_update
from mock_scenarios import SCENARIOS
from mock_state import RequestError, Thermostat, read_fields

HOST = '127.0.0.1'
PUSH_PERIOD_S = 5.0
PUSH_DELAY_S = 0.01
WRONG_PASSWORD_DELAY_S = 0.25
MAX_BODY = 16384
MAX_FILE = 65536
SESSION_COOKIE = 'otsess'
SESSION_S = 30 * 24 * 3600
PAGES = ('heating', 'config', 'dhw', 'fwupdate', 'schedule', 'sensor', 'connect', 'system', 'algo', 'login')
# Of the files only these, as the original (03c 4.6): /js/forms.js, for example, needs a login.
FREE_WITHOUT_LOGIN = (
    '/login', '/logout', '/auth/callback', '/favicon.ico', '/img/favicon.png', '/css/tokens.css', '/css/device.css',
    '/js/icons.js', '/js/diyless-kit.js', '/js/app.js',
)
NEEDS_JSON_TYPE = ('/restart', '/reset-wifi', '/reset-config', '/extras-seen')
FIXES_FILE = 'js/fixes.js'  # of our page only
SWITCH_ON = re.compile(rb'^(  \w+: )true,', re.MULTILINE)
WS_MAGIC = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11'
WS_TEXT, WS_CLOSE, WS_PING, WS_PONG = 1, 8, 9, 10
GONE = (OSError, ValueError)  # writing to a browser that has left: broken connection, or already closed by its own thread


class WebSocket:
    """Server side of one WebSocket connection (RFC 6455), text messages only, no fragments."""

    def __init__(self, handler):
        self.reader, self.writer = handler.rfile, handler.wfile
        self.lock = threading.Lock()

    def send(self, text, opcode=WS_TEXT):
        data = text.encode() if isinstance(text, str) else text
        size = len(data)
        length = bytes([size]) if size < 126 else struct.pack('>BH', 126, size)
        with self.lock:
            self.writer.write(bytes([0x80 | opcode]) + length + data)
            self.writer.flush()

    def receive(self):
        """The next text message, or None when the other side is gone."""
        while True:
            head = self.reader.read(2)
            if len(head) < 2:
                return None
            opcode, size = head[0] & 0x0F, head[1] & 0x7F
            if size == 126:
                size = struct.unpack('>H', self.reader.read(2))[0]
            mask, data = self.reader.read(4), self.reader.read(size)
            data = bytes(byte ^ mask[index % 4] for index, byte in enumerate(data))
            if opcode == WS_CLOSE:
                return None
            if opcode == WS_PING:
                self.send(data, WS_PONG)
            elif opcode == WS_TEXT:
                return data.decode()


def without_fixes(data):
    """js/fixes.js of our page with every switch off."""
    changed, count = SWITCH_ON.subn(rb'\1false,', data)
    if not count:
        raise ValueError(f'{FIXES_FILE}: no switch found')
    return changed


class MockServer(ThreadingHTTPServer):
    """The web server with the thermostat's state, the list of received requests and the open WebSockets."""

    daemon_threads = True

    def __init__(self, folder, port=0, scenario='normal', clock=time.time, inject='', fixes=False):
        super().__init__((HOST, port), Handler)
        self.folder = Path(folder).resolve()
        self.thermostat = Thermostat(scenario, clock)
        self.inject = inject  # HTML added to every page; used by the self-test to plant faults
        self.fixes = fixes  # False: our page with all its fixes switched off, as it has to be to equal the original
        self.requests = []
        self.sockets = []
        self.lock = threading.RLock()

    @property
    def address(self):
        return f'http://{HOST}:{self.server_port}'

    def start(self):
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def stop(self):
        self.drop_sockets()
        self.shutdown()
        self.server_close()

    def handle_error(self, request, client_address):
        if not isinstance(sys.exception(), ConnectionError):  # a browser that closes an old connection is no error
            super().handle_error(request, client_address)

    def load(self, scenario):
        """Starts a scenario afresh and forgets the requests of the last one."""
        self.drop_sockets()
        with self.lock:
            self.thermostat.load(scenario)
            self.requests.clear()

    def change(self, changes):
        with self.lock:
            self.thermostat.change(changes)
        if self.thermostat['reachable']:
            self.push()
        else:
            self.drop_sockets()

    def record(self, kind, target, body=None):
        with self.lock:
            self.requests.append({'kind': kind, 'target': target, 'body': body})

    def push(self):
        """Sends the present state to every WebSocket client."""
        with self.lock:
            text, sockets = json.dumps(self.thermostat.push_message()), list(self.sockets)
        for socket in sockets:
            try:
                socket.send(text)
            except GONE:
                self.forget(socket)

    def push_soon(self):
        threading.Timer(PUSH_DELAY_S, self.push).start()

    def forget(self, socket):
        with self.lock:
            if socket in self.sockets:
                self.sockets.remove(socket)

    def drop_sockets(self):
        with self.lock:
            sockets, self.sockets = self.sockets, []
        for socket in sockets:
            try:
                socket.send(b'', WS_CLOSE)
            except GONE:
                pass  # already gone


def readable(body, content_type=''):
    """A request body for the record: JSON as data, text as text, files as their size."""
    try:
        text = body.decode()
    except UnicodeDecodeError:
        return f'{len(body)} bytes'
    if 'form' in content_type:
        return text
    try:
        return json.loads(text)
    except ValueError:
        return text


def change_state(method):
    """Makes a POST route from a method of Thermostat that takes the fields of the JSON body. It may return names it did not take."""
    def route(handler, body):
        with handler.server.lock:
            left_out = method(handler.state, read_fields(body.decode()))
        if left_out:
            handler.answer(400, f'Not taken: {", ".join(left_out)}. Everything else in the request is saved')
        else:
            handler.answer(200, 'OK')
        handler.server.push_soon()
    return route


def start_scan(handler, body):
    handler.state.start_scan()
    handler.answer(200, 'OK')


class Handler(BaseHTTPRequestHandler):
    """Answers one connection. The routes are in GET_JSON and POST below the methods."""

    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        """No log on the console: the requests are in server.requests."""

    @property
    def state(self):
        return self.server.thermostat

    def answer(self, status, body=b'', content_type='text/html', headers=()):
        data = body.encode() if isinstance(body, str) else body
        self.send_response(status)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        for name, value in headers:
            self.send_header(name, value)
        try:
            self.end_headers()
            self.wfile.write(data)
        except GONE:
            self.close_connection = True

    def answer_json(self, value, status=200, headers=()):
        self.answer(status, json.dumps(value, indent=2), 'application/json', headers)

    def hang_up(self):
        """Behaves like a thermostat without power: no answer at all."""
        self.close_connection = True

    def signed_in(self, path):
        settings, sessions = self.state['settings'], self.state['login']['sessions']
        if not settings['webAuthEn'] or path in FREE_WITHOUT_LOGIN or path.startswith('/a/'):
            return True
        if self.state['login']['password'] == '':
            return True
        cookies = self.headers.get('Cookie', '')
        return any(f'{SESSION_COOKIE}={session}' in cookies for session in sessions)

    def refuse(self):
        if 'text/html' in self.headers.get('Accept', ''):
            self.answer(302, headers=[('Location', '/login')])
        else:
            self.answer_json({'error': 'unauthorized'}, 401)

    # ---- GET ----
    def do_GET(self):
        path = urlsplit(self.path).path
        if path.startswith('/mock/'):
            self.control(path, b'')
        elif not self.state['reachable']:
            self.hang_up()
        elif not self.signed_in(path):
            self.refuse()
        elif path in self.state['refuses']:
            self.answer(self.state['refuses'][path], 'Error')
        elif path == '/ws':
            self.serve_socket() if self.state['live_data'] else self.hang_up()
        elif path in self.GET_JSON:
            self.server.record('GET', path)
            time.sleep(self.state['delays'].get(path, 0))
            with self.server.lock:
                value = self.GET_JSON[path](self.state)
            self.answer_json(value)
        elif path == '/ota-progress':
            self.server.record('GET', path)
            self.answer(200, mock_update.progress(self.state), 'text/plain')
        elif path == '/api/status':
            self.answer_json(self.setup_status())
        else:
            self.serve_file(path)

    def setup_status(self):
        setup = self.state['setup']
        name = {'host': self.state['wifi']['host'] + '.local'}
        if self.state['status']['nvsStatus'] == 'FAILED':  # ours only, and only then (B144)
            name['nvsStatus'] = 'FAILED'
        if not setup.get('configured') or not setup['progress']:
            return dict(name, state='idle')
        step = setup['progress'].pop(0) if len(setup['progress']) > 1 else setup['progress'][0]
        return dict(name, **step)

    def serve_file(self, path):
        own = f"/a/{self.state['status']['fwVersion']}/"
        if path.startswith('/a/') and not path.startswith(own):  # a browser would keep the present file under the old address
            self.answer(404, 'Not found')
            return
        name = path.removeprefix(own).strip('/')
        if name == '' and self.state['setup']['active']:
            name = 'setup.html'
        elif name == '':
            name = 'index.html'
        elif name in PAGES:
            name = {'config': 'heating'}.get(name, name) + '.html'
        file = (self.server.folder / name).resolve()
        if not file.is_relative_to(self.server.folder) or not file.is_file():
            self.answer(404, 'Not found')
            return
        data, kind = file.read_bytes(), mimetypes.guess_type(file.name)[0] or 'application/octet-stream'
        if kind == 'text/html':
            data = data.replace(b'/a/VERSION/', own.encode())
        if kind == 'text/html' and self.server.inject:
            data = data.replace(b'</body>', self.server.inject.encode() + b'</body>')
        if name == FIXES_FILE and not self.server.fixes:
            data = without_fixes(data)
        self.answer(200, data, kind)

    def serve_socket(self):
        key = self.headers.get('Sec-WebSocket-Key', '')
        accept = base64.b64encode(hashlib.sha1((key + WS_MAGIC).encode()).digest()).decode()
        self.send_response(101)
        for name, value in (('Upgrade', 'websocket'), ('Connection', 'Upgrade'), ('Sec-WebSocket-Accept', accept)):
            self.send_header(name, value)
        self.end_headers()
        self.close_connection = True
        socket = WebSocket(self)
        self.server.sockets.append(socket)
        self.server.record('WS open', '/ws')
        self.server.push_soon()
        try:
            while (text := socket.receive()) is not None:
                self.server.record('WS', text)
                with self.server.lock:
                    self.state.receive(text)
                socket.send(text)  # the original sends every message back
                self.server.push_soon()
        except (*GONE, struct.error):
            pass  # the browser closed the page
        self.server.forget(socket)

    # ---- POST ----
    def do_POST(self):
        path = urlsplit(self.path).path
        body = self.rfile.read(int(self.headers.get('Content-Length') or 0))
        if path.startswith('/mock/'):
            self.control(path, body)
        elif not self.state['reachable']:
            self.hang_up()
        elif not self.signed_in(path):
            self.refuse()
        else:
            self.server.record('POST', path, readable(body, self.headers.get('Content-Type', '')))
            time.sleep(self.state['delays'].get(path, 0))
            self.handle_action(path, body)

    def handle_action(self, path, body):
        if path == '/fw-upload':
            mock_update.upload(self, body)
            return
        limit = MAX_FILE if path == '/fw-upload-stm' else MAX_BODY
        content_type = self.headers.get('Content-Type', '').split(';')[0].strip().lower()
        if path in NEEDS_JSON_TYPE and content_type != 'application/json':
            self.answer(415, 'This endpoint requires Content-Type: application/json')
        elif path not in self.POST:
            self.answer(404, 'Not found')
        elif path in self.state['refuses']:
            self.answer(self.state['refuses'][path], 'Error')
        elif not body and path not in ('/api/done', '/ota-back') or len(body) > limit:
            self.answer(400, 'Invalid request body size')
        else:
            try:
                self.POST[path](self, body)
            except mock_update.Refused as error:
                if path == '/fw-upload-stm':  # the original's request, with plain texts
                    self.answer(error.status, error.text)
                else:
                    self.answer_json({'error': error.code, 'text': error.text}, error.status)
            except (RequestError, ValueError, AttributeError) as error:
                self.answer(getattr(error, 'status', 400), str(error))

    def restart(self, body):
        self.answer(200, 'Restarting')

    def update_firmware(self, body):
        if 'version' not in read_fields(body.decode()):
            raise RequestError('Error: no target version to update')
        self.answer(200, 'OK')

    def reset_wifi(self, body):
        mock_update.take_lock(self.state, during_trial=True)
        self.answer(200, 'Restarting into setup mode')

    def reset_config(self, body):
        mock_update.take_lock(self.state, during_trial=True)
        with self.server.lock:
            self.state.load('normal')
        self.answer(200, 'OK')

    def upload_config(self, body):
        mock_update.take_lock(self.state, during_trial=True)
        json.loads(body)
        self.answer(200, self.state['restored'])

    def disable_cloud(self, body):
        self.state['cloud'].update(enabled=False, connected=False)
        self.answer(200, 'OK')

    def login(self, body):
        if not self.state['settings']['webAuthEn']:
            self.answer(200, 'OK')
        elif locked_for := self.state.locked_for():
            self.answer_json({'error': 'locked'}, 429, [('Retry-After', str(locked_for))])
        elif self.state.judge_password(read_fields(body.decode()).get('password')):
            session = secrets.token_hex(16)
            self.state['login']['sessions'].append(session)
            self.answer(200, 'OK', headers=[('Set-Cookie', f'{SESSION_COOKIE}={session}; Path=/; HttpOnly; SameSite=Lax; Max-Age={SESSION_S}')])
        else:
            time.sleep(WRONG_PASSWORD_DELAY_S)
            self.answer_json({'error': 'bad password'}, 401)

    def logout(self, body):
        self.state['login']['sessions'].clear()
        self.answer(200, 'OK', headers=[('Set-Cookie', f'{SESSION_COOKIE}=; Path=/; Max-Age=0')])

    def configure_wifi(self, body):
        if not json.loads(body).get('ssid'):
            self.answer_json({'success': False, 'error': 'missing ssid'})
            return
        self.state['setup']['configured'] = True
        self.answer_json({'success': True})

    def setup_done(self, body):
        self.answer(200, 'OK')

    # ---- Control for tests and people ----
    def control(self, path, body):
        if path == '/mock/scenarios':
            self.answer_json(sorted(SCENARIOS))
        elif path == '/mock/requests':
            self.answer_json(self.server.requests)
        elif path == '/mock/scenario' and body.decode() in SCENARIOS:
            self.server.load(body.decode())
            self.answer(200, 'OK')
        elif path == '/mock/change':
            self.server.change(json.loads(body))
            self.answer(200, 'OK')
        else:
            self.answer(404, 'Not found')

    GET_JSON = {
        '/config-state': Thermostat.config_state,
        '/system-status': Thermostat.system_status,
        '/system-data': Thermostat.system_data,
        '/algo-state': Thermostat.algo_state,
        '/burner-protection': Thermostat.burner_protection,
        '/last-scan-results': Thermostat.scan_results,
        '/ota-state': Thermostat.ota_state,
        '/config-thermostat-state': lambda state: state['thermostat'],
        '/schedule-state': lambda state: state['schedule'],
        '/sensor-config-state': lambda state: state['sensor'],
        '/wifi-state': lambda state: state['wifi'],
        '/auth/status': lambda state: state['cloud'],
        '/download-config': lambda state: state['settings'],
        '/api/scan': lambda state: state['setup']['networks'],
    }
    POST = {
        '/save-config': change_state(Thermostat.save_config),
        '/save-sensor-config': change_state(Thermostat.save_sensor),
        '/save-schedule': change_state(Thermostat.save_schedule),
        '/save-member-id': change_state(Thermostat.save_member_id),
        '/save-max-mod-level': change_state(Thermostat.save_max_modulation),
        '/hold': change_state(Thermostat.set_hold),
        '/algo-action': change_state(Thermostat.algo_action),
        '/extras-seen': change_state(Thermostat.answer_extras),
        '/start-scan': start_scan,
        '/restart': restart, '/reset-wifi': reset_wifi, '/reset-config': reset_config, '/upload-config': upload_config,
        '/fw-upload-stm': mock_update.upload_to_stm32, '/ota-back': mock_update.go_back, '/ota-seen': mock_update.close_notice,
        '/do-fwupdate': update_firmware, '/auth/disable': disable_cloud,
        '/login': login, '/logout': logout, '/api/configure': configure_wifi, '/api/done': setup_done,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--port', type=int, default=8080)
    parser.add_argument('--scenario', choices=sorted(SCENARIOS), default='normal')
    parser.add_argument('--fixes', choices=('on', 'off'), default='on', help='off: our page with the faults of the original')
    options = parser.parse_args()
    server = MockServer(options.folder, options.port, options.scenario, fixes=options.fixes == 'on')
    server.start()
    print(f'{server.address}  scenario: {options.scenario}  (Ctrl+C ends it)', flush=True)
    try:
        while True:
            time.sleep(PUSH_PERIOD_S)
            server.push()
    except KeyboardInterrupt:
        server.stop()


if __name__ == '__main__':
    main()
