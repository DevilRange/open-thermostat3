#!/usr/bin/env python3
"""Checks the MQTT client of a running unit in the emulator against the small broker next to it. Usage:
  OT3_BROKER_PORT=1883 tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/mqtt_check.py PORT [name of a check ...]
OT3_PATIENCE=4 makes the time limits four times as long, for a computer under load.
PORT is that of the web page, where the checks change the settings. `login` always comes first. Exit code 1 if something is wrong.
`tls` runs only if it is named, and needs an image with CONFIG_MBEDTLS_HARDWARE_AES=n: the emulator's AES unit never tells that it has finished, and
TLS waits for it for ever. firmware/build.sh does not build such an image, because the option is not that of the original."""
import http.client
import json
import os
import ssl
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import web_check  # noqa: E402
from broker import Broker  # noqa: E402
from web_check import Failure, expect, save, state  # noqa: E402

ADDRESS = '10.0.2.100'   # the broker as the unit sees it (firmware/emulate.sh)
BROKER = Broker(int(os.environ['OT3_BROKER_PORT']))
STATE = '/stat/things/thermostat/properties'
RIGHT = {'mqttUser': ' user ', 'mqttPassword': 'secret'}
PATIENCE = float(os.environ.get('OT3_PATIENCE', '1'))


def wait(condition, seconds, text):
    """The result of `condition` as soon as it is true, and the time it took."""
    begun = time.monotonic()
    while time.monotonic() - begun < seconds * PATIENCE:
        if result := condition():
            return result, time.monotonic() - begun
        time.sleep(0.05)
    raise Failure(f'{text}: not within {seconds * PATIENCE:g} s')


def uptime():
    return state('/system-status')['uptime']


def wait_for_login(seconds, text='login'):
    count = len(BROKER.logins)
    return wait(lambda: len(BROKER.logins) > count and BROKER.logins[-1], seconds, text)


def wait_for_state(seconds, text, condition=lambda values: True):
    """The first state message from now on that fits."""
    seen = len(BROKER.messages)

    def fitting():
        for message in BROKER.messages[seen:]:
            if message.topic.endswith(STATE) and condition(json.loads(message.payload)):
                return json.loads(message.payload)
        return None
    return wait(fitting, seconds, text)


def base():
    return 'diyless_thermostat_' + BROKER.logins[-1].client_id.replace(':', '')


def topic_of_command(name):
    """Taken from what the unit announces, as Home Assistant does it."""
    announced = [json.loads(message.payload) for message in BROKER.messages if message.topic.startswith('homeassistant/') and message.payload]
    for entity in announced:
        for key, value in entity.items():
            if isinstance(value, str) and value.endswith('/' + name):
                return value.replace('~', entity.get('~', ''))
    raise Failure(f'no entity announces the command {name}')


def announcements(since=0):
    return [message for message in BROKER.messages[since:] if message.topic.startswith('homeassistant/')]


def check_login():
    """Address and login by the web page; last will, subscriptions, all entities, state."""
    BROKER.open()
    save(mqttAddress=ADDRESS, mqttPort=1883, **RIGHT)
    login, seconds = wait_for_login(20)
    expect((login.user, login.password, login.keep_alive_s) == ('user', 'secret', 20), login)
    expect(login.will.retained and login.will.topic == base() + '/avail' and json.loads(login.will.payload), login.will)
    wait(lambda: len(BROKER.filters) == 2, 5, 'subscriptions')
    expect(BROKER.filters == [base() + '/cmnd/#', base() + '/iterm'], BROKER.filters)
    wait_for_state(8, 'state')
    entities = announcements()
    told = [json.loads(message.payload) for message in entities if message.payload]  # the empty ones remove entities
    ids = [entity['unique_id'] for entity in told]
    expect(all(message.retained for message in entities) and len(ids) == len(set(ids)) >= 68, f'{len(ids)} entities')
    expect(told[-1]['o'] == {'name': 'Open Thermostat 3'}, told[-1])
    return f'connected {seconds:.1f} s after the address was saved; {len(ids)} entities, {sum(len(message.payload) for message in entities)} bytes'


def check_commands():
    """Boost, its end by a setpoint and by "off", a setpoint, a message in several pieces."""
    boost = topic_of_command('boost')
    BROKER.publish(boost, 'on')
    _, seconds = wait_for_state(8, 'Boost', lambda values: values['holdMode'] == 'boost')
    BROKER.publish(topic_of_command('targetTemperature'), '17.5')
    values, until_end = wait_for_state(8, 'setpoint during Boost', lambda values: values['targetTemperature'] == 17.5)
    expect(values['holdMode'] == 'off', 'a state with the new setpoint still names the Boost that it has ended')
    BROKER.publish(boost, 'on')
    wait_for_state(8, 'second Boost', lambda values: values['holdMode'] == 'boost')
    BROKER.publish(boost, 'off')
    wait_for_state(8, 'end of Boost', lambda values: values['holdMode'] != 'boost')
    BROKER.publish(topic_of_command('targetTemperature'), '21.5')
    wait_for_state(8, 'setpoint', lambda values: values['targetTemperature'] == 21.5)
    BROKER.publish(boost.rsplit('/', 1)[0] + '/config', json.dumps({'padding': 'x' * 12000, 'roomSpMax': 27}))
    wait(lambda: state()['roomSpMax'] == 27, 5, 'config of 12 KB')
    BROKER.publish(boost.rsplit('/', 1)[0] + '/config', json.dumps({'padding': 'x' * 17000, 'roomSpMax': 26}))
    BROKER.publish(boost.rsplit('/', 1)[0] + '/config', json.dumps({'roomSpMin': 6}))
    wait(lambda: state()['roomSpMin'] == 6, 5, 'config after one that is too long')
    expect(state()['roomSpMax'] == 27, 'a message above 16 KB was not dropped')
    return f'Boost shown after {seconds:.1f} s, its end by a new setpoint after {until_end:.1f} s'


def check_long():
    """A schedule of almost the longest text that can be stored. It does not fit the library's send buffer of 2,048 bytes and goes out in pieces."""
    points = [{'t': f'{hour:02}:{minute:02}', 'v': 16.25 + minute / 60} for hour in range(24) for minute in (0, 30)]
    days = {'mo': points, 'tu': points, 'we': points, 'th': points[:20]}
    schedule = json.dumps(days, separators=(',', ':'))
    expect(3500 < len(schedule) < 4000, f'{len(schedule)} bytes')
    logins, seen = len(BROKER.logins), len(BROKER.messages)
    BROKER.publish(topic_of_command('schedule'), '{"skd_en":false,"skd":' + schedule + '}')
    message, _ = wait(lambda: next((m for m in BROKER.messages[seen:] if m.topic.endswith(STATE + '/schedule')), None), 10, 'schedule')
    expect(message.payload == '{"skd_en":false,"skd":' + schedule + '}', f'{len(message.payload)} bytes: {message.payload[:60]} ... {message.payload[-60:]}')
    BROKER.publish(topic_of_command('schedule'), '{"skd":{}}')
    BROKER.publish(topic_of_command('targetTemperature'), '20.5')
    wait_for_state(8, 'state behind it', lambda values: values['targetTemperature'] == 20.5)
    expect(len(BROKER.logins) == logins, 'the connection broke')
    return f'{len(message.payload)} bytes arrive as they were stored'


def check_retained():
    """The broker has kept every command: two logins carry out none, and a running Boost goes on. A kept temperature counts only until another one.
    Once per start of the unit: the kept temperature needs a unit that has got none yet."""
    commands = topic_of_command('boost').rsplit('/', 1)[0] + '/'
    BROKER.publish(commands + 'tempSource', 'MQTT')
    BROKER.publish(commands + 'schedule', '{"skd_en":false}')
    BROKER.publish(commands + 'boost', 'on')
    BROKER.publish(commands + 'btnDisplayOn', 'PRESS')
    told = ('mode', 'targetTemperature', 'DHWMode', 'DHWSetpoint', 'chMin', 'chMax', 'scheduleEnabled', 'holdMode', 'dispLit')
    values, _ = wait_for_state(8, 'Boost', lambda values: values['holdMode'] == 'boost' and values['mqttSenState'] and values['dispLit'] and not values['scheduleEnabled'])
    before, settings = {key: values[key] for key in told}, state()
    kept = {'mode': 'off' if before['mode'] == 'heat' else 'heat', 'mode_manual': 'heat', 'targetTemperature': '9.5', 'targetTemperature_manual': '33',
            'DHWMode': 'off' if before['DHWMode'] != 'off' else 'heat', 'DHWSetpoint': '37', 'chmax': '41', 'max_modulation': '13', 'tempSource': 'BuiltIn',
            'schedule': '{"skd_en":true}', 'config': '{"roomSpMin":8}', 'btnDisplayOff': 'PRESS', 'boost': 'off', 'preset': 'none', 'hold': '{"mode":"off"}',
            'temperature': '5'}
    BROKER.retained.update({commands + name: payload.encode() for name, payload in kept.items()})
    try:
        seconds = two_logins(commands, told, before, settings)
    finally:
        for name in kept:
            del BROKER.retained[commands + name]
    BROKER.publish(commands + 'boost', 'off', retained=True)    # sent while the unit is connected, it comes without the mark
    wait_for_state(8, 'end of Boost', lambda values: values['holdMode'] == 'off')
    del BROKER.retained[commands + 'boost']
    return f'{len(kept)} kept messages, connected again {seconds:.1f} s after the break'


def two_logins(commands, told, before, settings):
    """The state keeps the values `before` under the keys `told`, the page its `settings`. The seconds until the second login."""
    for room, text in ((5, 'the kept temperature'), (21, 'the live temperature')):
        BROKER.publish(commands + 'btnDisplayOn', 'PRESS')    # it goes dark by itself after 60 s
        wait_for_state(8, 'light', lambda values: values['dispLit'])
        BROKER.drop()
        _, seconds = wait_for_login(20)
        for _ in range(3):
            values, _ = wait_for_state(8, text, lambda values, room=room: values['mqttSenTemp'] == room)
            expect({key: values[key] for key in told} == before, f'{before} has become {values}')
        expect(state() == settings, f'{settings} has become {state()}')
        BROKER.publish(commands + 'temperature', '21')    # 16 K more than the kept one, which is taken at once
        wait_for_state(8, 'a live temperature', lambda values: values['mqttSenTemp'] == 21)
    return seconds


def check_gone():
    """The broker goes away for half a minute; its last will is told; the unit comes back by itself."""
    before = uptime()
    avail = base() + '/avail'
    BROKER.close()
    wait(lambda: json.loads(BROKER.retained[avail]) == json.loads(BROKER.logins[-1].will.payload), 5, 'last will')
    time.sleep(30)
    count = len(BROKER.logins)
    BROKER.open()
    _, seconds = wait(lambda: len(BROKER.logins) > count, 25, 'login')
    wait_for_state(8, 'state')
    wait(lambda: json.loads(BROKER.retained[avail]) != json.loads(BROKER.logins[-1].will.payload), 15, 'available again')
    expect(uptime() > before + 30, 'the unit has restarted')
    return f'connected again {seconds:.1f} s after the broker was back'


def check_password():
    """A wrong password: 30 s until the next try. The right one: at once."""
    BROKER.answer = 5
    save(mqttPassword='wrong')
    login, _ = wait_for_login(10)
    expect(login.password == 'wrong', login)
    _, pause = wait_for_login(45, 'second try')
    expect(29 < pause < 33, f'second try after {pause:.1f} s')
    BROKER.answer = 0
    save(**RIGHT)
    login, seconds = wait_for_login(5)
    expect(login.password == 'secret', login)
    wait_for_state(8, 'state')
    return f'second try after {pause:.1f} s, the right password after {seconds:.1f} s'


def check_farewell():
    """MQTT is switched off on the web page: the broker forgets the last will, so the unit itself has to say that it is gone."""
    avail, will = base() + '/avail', json.loads(BROKER.logins[-1].will.payload)
    expect(json.loads(BROKER.retained[avail]) != will, 'not available before')
    farewells = BROKER.farewells
    save(mqttAddress='')
    wait(lambda: BROKER.farewells > farewells, 5, 'farewell')
    expect(json.loads(BROKER.retained[avail]) == will, BROKER.retained[avail])
    save(mqttAddress=ADDRESS)
    wait_for_login(5)
    wait(lambda: json.loads(BROKER.retained[avail]) != will, 10, 'available again')
    return 'told to be gone, and available again after the next login'


def check_deaf():
    """A broker that does not allow to subscribe keeps the connection and the values. One that does not answer is left and tried again."""
    BROKER.suback = 128
    BROKER.drop()
    wait_for_login(20)
    count = len(BROKER.logins)
    time.sleep(40)    # longer than the unit waits for an answer
    wait_for_state(35, 'state without subscriptions')    # a text that stays the same is only repeated every 30 s
    expect(len(BROKER.logins) == count, 'connected again although the broker had said no')
    BROKER.suback = None
    BROKER.drop()
    wait_for_login(20)
    _, seconds = wait_for_login(60, 'new connection without an answer')
    BROKER.suback = 0
    BROKER.drop()    # its subscription may have come before the broker answers again
    wait_for_login(20, 'the last one')
    wait_for_state(8, 'state')    # behind the subscriptions; before them the broker would drop the command
    BROKER.publish(topic_of_command('targetTemperature'), '19.5')
    wait_for_state(8, 'a command after it', lambda values: values['targetTemperature'] == 19.5)
    return f'refused: stays; no answer: a new connection after {seconds:.1f} s'


def check_tls():
    """With TLS the unit wants a certificate that it can check. Our own is none, so there is no login."""
    with tempfile.TemporaryDirectory() as folder:
        key, certificate = f'{folder}/key.pem', f'{folder}/certificate.pem'
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2', '-subj', f'/CN={ADDRESS}',
                        '-addext', f'subjectAltName=IP:{ADDRESS}', '-keyout', key, '-out', certificate], check=True, capture_output=True)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate, key)
    logins, begun = len(BROKER.logins), time.monotonic()
    BROKER.tls = context
    save(mqttUseTls=True)
    wait(lambda: len(BROKER.refused_tls) == 2, 60, 'two refused certificates')
    expect(len(BROKER.logins) == logins, 'a login went to a broker with a wrong certificate')
    seconds = time.monotonic() - begun
    BROKER.tls = None
    save(mqttUseTls=False)
    wait_for_login(20)
    wait_for_state(8, 'state')
    return f'{BROKER.refused_tls} within {seconds:.1f} s, without TLS connected again'


def narrow_the_way():
    """The PC would take several MB between unit and broker, and the unit would never notice. Possible in the network of run_unit.sh only."""
    for name in ('wmem', 'rmem'):
        with open(f'/proc/sys/net/ipv4/tcp_{name}', 'w', encoding='ascii') as buffers:
            buffers.write('4096 4096 4096')
    BROKER.drop()   # it counts for new connections
    wait_for_login(20)
    wait_for_state(8, 'state')


def stall(seconds, limit_ms):
    """The broker reads nothing for so long, while the unit wants to send much more than fits into all buffers."""
    period = state()['mqttHaStatePeriod']
    save(mqttConnectionTimeout=limit_ms)
    narrow_the_way()
    before, logins = uptime(), len(BROKER.logins)
    BROKER.reads.clear()
    begun, slowest, number = time.monotonic(), 0, 0
    while time.monotonic() - begun < seconds:
        number += 1
        asked = time.monotonic()
        save(mqttHaStatePeriod=31 + number % 2)   # is part of nearly every announcement: 50 KB to send
        slowest = max(slowest, time.monotonic() - asked)
        time.sleep(1)
    save(mqttHaStatePeriod=period, mqttConnectionTimeout=10000)
    BROKER.reads.set()
    _, back = wait_for_state(150, 'state after the pause')
    expect(uptime() >= before + seconds, 'the unit has restarted')
    return f'state {back:.1f} s after the pause, {len(BROKER.logins) - logins} new logins; the web page answered within {slowest:.1f} s'


def check_slow():
    return stall(45, 10000)


def check_very_slow():
    """With the longest time limit that a user can set, a write takes longer than the 30 s of the watchdog."""
    return stall(75, 60000)


def check_memory():
    """Forty new connections: the memory comes back."""
    def free():
        time.sleep(3)
        return state('/system-status')
    before = free()
    for number in range(40):
        save(mqttUser=f'user{number}')
        wait_for_login(12)
        wait(lambda: len(BROKER.filters) == 2, 5, 'subscriptions')
    save(**RIGHT)
    wait_for_login(12)
    after = free()
    return {key: (before[key], after[key]) for key in before if 'eap' in key or 'mem' in key.lower() or 'block' in key.lower()}


CHECKS = {name.removeprefix('check_'): check for name, check in list(globals().items()) if name.startswith('check_')}


def main(port, *names):
    web_check.PORT = int(port)
    failed = False
    names = names or [name for name in CHECKS if name != 'tls']
    # login gives the unit its broker; without it every other check waits for nothing
    for name in dict.fromkeys(('login', *names)):
        begun = time.monotonic()
        try:
            result = CHECKS[name]()
        except (Failure, OSError, http.client.HTTPException, KeyError, ValueError, AttributeError) as error:
            result, failed = f'WRONG: {type(error).__name__} {error}', True
        print(f'{name:10} {time.monotonic() - begun:5.1f} s  {result}', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    if len(sys.argv) < 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
