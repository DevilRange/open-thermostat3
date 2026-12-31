"""A real Home Assistant, a real broker and our thermostat on this computer, for run.py. Everything runs inside the box that run.sh makes:
without any network but its own 127.0.0.1, and with one folder to write to."""
import asyncio
import json
import os
import re
import subprocess
import threading
import time
from pathlib import Path

import aiohttp
import paho.mqtt.client as mqtt
from paho.mqtt.subscribeoptions import SubscribeOptions

HOST = '127.0.0.1'
BROKER_PORT, WEB_PORT = 18831, 18123
USER, PASSWORD = 'tester', 'only-for-this-test'
TOOLS = Path(os.environ['OT3_HA_TOOLS'])  # .toolchain/homeassistant
WORK = Path(os.environ['OT3_HA_WORK'])  # the only folder that can be written to
PROGRAM = os.environ['OT3_HA_PROGRAM']  # ha_thermostat
VERSION_1 = os.environ.get('OT3_HA_OLD')  # the one of our version 1.0.0, if there is one

CONFIGURATION = f"""
homeassistant:
  name: Test house
  time_zone: UTC
  unit_system: metric
  latitude: 0
  longitude: 0
  elevation: 0
  country: NL
  currency: EUR
http:
  server_host: {HOST}
  server_port: {WEB_PORT}
api:
websocket_api:
config:
logger:
  default: warning
automation: !include automations.yaml
script: !include scripts.yaml
"""


def wait_until(condition, seconds, step=0.05):
    """The first true result of condition(), or its last one when the time is over."""
    end = time.monotonic() + seconds
    while True:
        result = condition()
        if result or time.monotonic() > end:
            return result
        time.sleep(step)


class Broker:
    """Mosquitto with a login, and with a memory like the usual add-on."""

    def __init__(self):
        self.folder = WORK / 'broker'
        self.folder.mkdir(parents=True, exist_ok=True)
        self.root = TOOLS / 'mosquitto/root/usr'
        self.env = {'LD_LIBRARY_PATH': str(self.root / 'lib/x86_64-linux-gnu'), 'PATH': '/usr/bin'}
        self.process = None
        password_file = self.folder / 'passwords'
        password_file.unlink(missing_ok=True)
        subprocess.run([self.root / 'bin/mosquitto_passwd', '-b', '-c', password_file, USER, PASSWORD], env=self.env, check=True,
                       stderr=subprocess.DEVNULL)
        (self.folder / 'mosquitto.conf').write_text(
            f'listener {BROKER_PORT} {HOST}\nallow_anonymous false\npassword_file {password_file}\npersistence true\n'
            f'persistence_location {self.folder}/\nlog_dest file {self.folder}/mosquitto.log\nlog_type all\n')

    def start(self, forget=False):
        if forget:
            (self.folder / 'mosquitto.db').unlink(missing_ok=True)
        self.process = subprocess.Popen([self.root / 'sbin/mosquitto', '-c', self.folder / 'mosquitto.conf'], env=self.env,
                                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.5)

    def stop(self):
        self.process.terminate()
        self.process.wait(20)


class Listener:
    """Hears every message, with the flag that it was sent with. Also sends what Home Assistant does not."""

    def __init__(self):
        self.messages = []  # (time, topic, bytes, retained)
        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id='listener', protocol=mqtt.MQTTv5)
        self.client.username_pw_set(USER, PASSWORD)
        self.client.on_connect = lambda client, *_: client.subscribe('#', options=SubscribeOptions(retainAsPublished=True))
        self.client.on_message = lambda _c, _u, m: self.messages.append((time.monotonic(), m.topic, bytes(m.payload), m.retain))
        self.client.reconnect_delay_set(1, 1)
        self.client.connect_async(HOST, BROKER_PORT)
        self.client.loop_start()

    def since(self, start, part=''):
        return [message for message in list(self.messages) if message[0] >= start and part in message[1]]

    def send(self, topic, payload, retain=False):
        self.client.publish(topic, payload, retain=retain).wait_for_publish(5)


class Thermostat:
    """Connects the lines of ha_thermostat with the broker, as the device's client does."""

    def __init__(self, mac, original=False, pause_s=1.0, program=PROGRAM):
        self.mac, self.is_original, self.pause_s = mac, original, pause_s
        self.notes, self.orders, self.sent = [], [], []
        self.client, self.is_wanted, self.will = None, False, None
        self.lock = threading.Lock()
        self.answers = 0
        self.process = subprocess.Popen([program, mac] + (['original'] if original else []), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, bufsize=1)
        threading.Thread(target=self._read, daemon=True).start()

    def tell(self, line):
        with self.lock:
            before = self.answers
            self.process.stdin.write(line + '\n')
            self.process.stdin.flush()
        return before

    def ask(self, line):
        """tell() that waits until it is done."""
        before = self.tell(line)
        wait_until(lambda: self.answers > before, 60, 0.005)

    def settings(self, **values):
        self.ask('settings ' + json.dumps(values))

    def live(self, **values):
        self.ask('live ' + json.dumps(values))

    def _read(self):
        for line in self.process.stdout:
            word, _, rest = line.rstrip('\n').partition(' ')
            if word == 'done':
                self.answers += 1
            elif word == 'pub':
                retained, topic, payload = rest.split(' ')
                data = b'' if payload == '-' else bytes.fromhex(payload)
                self.sent.append((time.monotonic(), topic, data, retained == '1'))
                if self.client:
                    self.client.publish(topic, data, retain=retained == '1')
            elif word == 'sub' and self.client:
                self.client.subscribe(rest)
            elif word == 'will':
                topic, payload = rest.split(' ')
                self.will = (topic, bytes.fromhex(payload))
            elif word == 'break':
                threading.Thread(target=self._begin_again, daemon=True).start()
            elif word == 'note':
                (self.orders if rest.startswith('order') else self.notes).append((time.monotonic(), rest))

    def _begin_again(self):
        self.leave()
        time.sleep(self.pause_s)
        self.connect()

    def connect(self):
        self.will = None
        self.ask('will')
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=':'.join(re.findall('..', self.mac)), protocol=mqtt.MQTTv311)
        client.username_pw_set(USER, PASSWORD)
        if self.will:
            client.will_set(*self.will, qos=0, retain=True)
        client.on_connect = lambda _c, _u, _f, reason, _p: self.tell('connect') if not reason.is_failure else None
        client.on_disconnect = lambda *_: self.tell('lost')
        client.on_message = lambda _c, _u, m: self.tell(f'msg {int(m.retain)} {m.topic} {m.payload.hex() or "-"}')
        client.reconnect_delay_set(1, 1)
        self.client = client
        client.connect_async(HOST, BROKER_PORT, keepalive=20)
        client.loop_start()

    def leave(self):
        """With a farewell to the broker."""
        client, self.client = self.client, None
        if client:
            client.disconnect()
            client.loop_stop()

    def vanish(self):
        """Without one: power cut, new firmware."""
        client, self.client = self.client, None
        if client:
            client.on_disconnect = None
            client.loop_stop()
            connection = client.socket()
            if connection:
                connection.close()
        self.ask('lost')

    def end(self):
        self.vanish()
        self.process.stdin.close()
        self.process.wait(10)


class HomeAssistant:
    """Home Assistant with its web interfaces. The calls wait for the answer; the state changes are collected in `changes`."""

    def __init__(self, records=False):
        """`records`: with history and statistics."""
        self.folder = WORK / 'config'
        self.folder.mkdir(parents=True, exist_ok=True)
        (self.folder / 'configuration.yaml').write_text(CONFIGURATION + ('recorder:\n  commit_interval: 1\n' if records else ''))
        self.process = None
        self.changes = []  # (time, entity, old state, new state)
        self.token = None
        self.loop = asyncio.new_event_loop()
        threading.Thread(target=self.loop.run_forever, daemon=True).start()

    def start(self):
        self.process = subprocess.Popen([TOOLS / 'venv/bin/python', Path(__file__).with_name('start_home_assistant.py'), '-c', self.folder, '--skip-pip'],
                                        stdout=(WORK / 'hass.out').open('a'), stderr=subprocess.STDOUT)
        self._run(self._open())

    def stop(self):
        self._run(self._close())
        self.process.terminate()
        self.process.wait(60)

    def restart(self):
        self.stop()
        self.start()

    def _run(self, job, seconds=180):
        return asyncio.run_coroutine_threadsafe(job, self.loop).result(seconds)

    async def _open(self):
        self.session = aiohttp.ClientSession(f'http://{HOST}:{WEB_PORT}')
        self.answers, self.number = {}, 0
        for _ in range(600):
            try:
                async with self.session.get('/api/onboarding') as answer:
                    if answer.status == 200:
                        break
            except aiohttp.ClientError:
                pass
            await asyncio.sleep(0.2)
        if self.token is None:
            await self._make_user()
        self.socket = await self.session.ws_connect('/api/websocket', max_msg_size=0)
        await self.socket.receive_json()
        await self.socket.send_json({'type': 'auth', 'access_token': self.token})
        assert (await self.socket.receive_json())['type'] == 'auth_ok'
        self.reader = asyncio.ensure_future(self._receive())
        for _ in range(600):
            if (await self._ws(type='get_config'))['result']['state'] == 'RUNNING':
                break
            await asyncio.sleep(0.2)
        if (await self._ws(type='http/config'))['result'].get('pending'):  # otherwise it starts again after 5 minutes, with the usual address and port
            assert (await self._ws(type='http/config/promote'))['success']
        await self._ws(type='subscribe_events', event_type='state_changed')

    async def _make_user(self):
        """Only the first step of the set-up: the next one would add a weather service and an internet radio."""
        client = f'http://{HOST}:{WEB_PORT}/'
        user = {'client_id': client, 'name': 'Tester', 'username': USER, 'password': PASSWORD, 'language': 'en'}
        async with self.session.post('/api/onboarding/users', json=user) as answer:
            code = (await answer.json())['auth_code']
        async with self.session.post('/auth/token', data={'client_id': client, 'grant_type': 'authorization_code', 'code': code}) as answer:
            self.token = (await answer.json())['access_token']
        socket = await self.session.ws_connect('/api/websocket')
        await socket.receive_json()
        await socket.send_json({'type': 'auth', 'access_token': self.token})
        await socket.receive_json()
        await socket.send_json({'id': 1, 'type': 'auth/long_lived_access_token', 'client_name': 'test', 'lifespan': 2})
        self.token = (await socket.receive_json())['result']
        await socket.close()

    async def _close(self):
        self.reader.cancel()
        await self.socket.close()
        await self.session.close()

    async def _receive(self):
        async for message in self.socket:
            data = json.loads(message.data)
            if data['type'] == 'result' or data['type'] == 'pong':
                self.answers.pop(data['id']).set_result(data)
            elif data['type'] == 'event' and data['event'].get('event_type') == 'state_changed':
                change = data['event']['data']
                self.changes.append((time.monotonic(), change['entity_id'], change['old_state'], change['new_state']))

    async def _ws(self, **message):
        self.number += 1
        answer = self.answers[self.number] = self.loop.create_future()
        await self.socket.send_json({'id': self.number, **message})
        return await asyncio.wait_for(answer, 60)

    async def _http(self, method, path, **more):
        async with self.session.request(method, path, headers={'Authorization': f'Bearer {self.token}'}, **more) as answer:
            text = await answer.text()
            return answer.status, json.loads(text) if text[:1] in ('{', '[') else text

    def ws(self, **message):
        """The result, or the error as {'error': ...}."""
        answer = self._run(self._ws(**message))
        return answer.get('result') if answer['success'] else {'error': answer['error']}

    def http(self, method, path, **more):
        return self._run(self._http(method, path, **more))

    def call(self, action, target=None, **data):
        """An action as the interface calls it. Returns the error or None."""
        domain, _, service = action.partition('.')
        answer = self.ws(type='call_service', domain=domain, service=service, service_data=data, **({'target': {'entity_id': target}} if target else {}))
        return answer.get('error') if isinstance(answer, dict) else None

    def states(self):
        return {state['entity_id']: state for state in self.ws(type='get_states')}

    def state(self, entity):
        return self.states().get(entity)

    def entities(self):
        """The register of the entities, by unique ID."""
        return {row['unique_id']: self.ws(type='config/entity_registry/get', entity_id=row['entity_id'])
                for row in self.ws(type='config/entity_registry/list') if row['platform'] == 'mqtt'}

    def add_broker(self):
        """The MQTT integration, as a user adds it."""
        _, form = self.http('POST', '/api/config/config_entries/flow', json={'handler': 'mqtt', 'show_advanced_options': False})
        login = {'broker': HOST, 'port': BROKER_PORT, 'username': USER, 'password': PASSWORD, 'other_settings': {'set_client_cert': False, 'set_ca_cert': 'off'}}
        if form.get('step_id') != 'broker':
            raise RuntimeError(f'unexpected form: {form}')
        _, result = self.http('POST', f'/api/config/config_entries/flow/{form["flow_id"]}', json=login)
        if result.get('type') != 'create_entry':
            raise RuntimeError(f'the broker was not taken: {result}')

    def log_lines(self):
        """Warnings and errors, with the lines that belong to them."""
        entries = []
        for path in (WORK / 'hass.out',):
            for line in path.read_text(errors='replace').splitlines():
                line = re.sub('\x1b\\[[0-9;]*m', '', line)
                if re.match(r'\d{4}-\d\d-\d\d ', line):
                    entries.append(line)
                elif entries:
                    entries[-1] += '\n' + line
        return [entry for entry in entries if re.match(r'\S+ \S+ (WARNING|ERROR|CRITICAL)', entry)]
