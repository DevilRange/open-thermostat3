#!/usr/bin/env python3
"""No secret in the log, with the real web server: sends every password and key in every way that the page, the set-up page and the broker know, and searches the whole
console for them. Usage, in two starts, the second with the flash of the first, so that it begins with the set-up page:

  tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/portal_check.py PORT forget
  OT3_KEEP_FLASH=1 OT3_BROKER_PORT=1883 tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/secrets_check.py PORT

Puts nothing back. What the unit sends to a weather service is searched for by weather_check.py. Exit code 1 if something is wrong."""
import http.client
import json
import os
import re
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import web_check  # noqa: E402
from portal_check import try_network  # noqa: E402
from web_check import JSON, Browser, Failure, ask, expect, log_in, state  # noqa: E402

CONSOLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../firmware/build/unit.console')
SERVICES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../firmware/components/app/src/system_services.cpp')
CORE_DUMP = 'esp_core_dump_flash'   # two fixed lines at the start; this part of ESP-IDF looks only at the highest level in the image
MARK = 'Xq7'   # at both ends of every secret, so that a part of one is found as well
IN_HEX = ' '.join(f'{byte:02x}' for byte in MARK.encode())
BROKER_ADDRESS, BROKER_PORT = '10.0.2.100', 1883   # as the unit sees the one at OT3_BROKER_PORT of this computer (firmware/emulate.sh)
BROKER_WAIT_S = 60
REFUSED = b'\x20\x02\x00\x04'   # the broker's answer to a wrong password


def secret(name):
    return f'{MARK} {name} {MARK}'


def keys_of(name):
    return {'mqttPassword': secret(name), 'weatherApiKey': secret(name), 'openWeatherMapApiKey': secret(name), 'remotePassword': secret(name)}


def send_raw(text, path, method='POST', headers='', missing=0):
    """A request as it is, also one that no browser sends; `missing` bytes of the body never come."""
    with socket.create_connection((web_check.HOST, web_check.PORT), 20) as connection:
        connection.sendall((f'{method} {path} HTTP/1.1\r\nHost: {web_check.HOST}\r\nContent-Type: application/json\r\n{headers}'
                            f'Content-Length: {len(text) + missing}\r\n\r\n{text}').encode())
        try:
            return connection.recv(4096).split(b'\r\n')[0].decode()
        except OSError:
            return 'closed'


def set_up():
    """The set-up page: a network that is not there, one that refuses the password, damaged requests, and at last the right one."""
    expect('/api/scan' in ask('GET', '/')[2], 'not the set-up page: run "portal_check.py PORT forget" before')
    expect(try_network('Nowhere', secret('nowhere'))['state'] == 'failed', 'the network that is not there')
    whole = json.dumps({'ssid': 'Home', 'password': secret('Home')})
    result = [send_raw(whole[:-3], '/api/configure'), send_raw(whole, '/api/configure', missing=9),
              send_raw(json.dumps({'ssid': 'Home', 'password': secret('x' * 100)}), '/api/configure')]
    expect(not any(' 200 ' in line and 'success' in line for line in result), f'{result}')
    answer = try_network('Emulated', secret('Emulated'))
    expect(answer['state'] == 'connected', f'{answer}')
    expect(ask('POST', '/api/done', '{}', JSON)[0] == 200, '/api/done')
    time.sleep(2)
    return result


def log_in_and_out():
    """Right, wrong and damaged logins, as cookie, as Bearer and for the WebSocket. Never five wrong ones in a row: that locks the login."""
    web_check.save(webAuthEn=True, webAuthPass=secret('page'), **keys_of('page'))
    expect(ask('POST', '/login', json.dumps({'password': secret('wrong')}), JSON)[0] == 401, 'a wrong password')
    cookie = log_in(secret('page'))
    expect(ask('POST', '/api/set', '{}', JSON | {'Authorization': f"Bearer {secret('no')}"})[0] == 401, 'a wrong Bearer')
    expect(ask('POST', '/api/set', '{}', JSON | {'Authorization': f"Bearer {secret('page')}"})[0] == 200, 'the right Bearer')
    expect(ask('GET', '/config-state', headers={'Cookie': f"{cookie['Cookie']}{MARK}"})[0] == 401, 'a wrong cookie')
    Browser(headers=f"Cookie: {cookie['Cookie']}\r\n").close()
    return cookie


def damaged(cookie):
    """What the server refuses before anybody reads it: damaged, cut off, too long, a method that it does not have."""
    signed_in = f"Cookie: {cookie['Cookie']}\r\n"
    body = json.dumps(keys_of('damaged'))
    return [send_raw(body[:-3], '/save-config', headers=signed_in),
            send_raw(body, '/save-config', headers=signed_in, missing=50),
            send_raw(body + ' ' * 60000, '/save-config', headers=signed_in),
            send_raw(body, '/save-config', method='PUT', headers=signed_in),
            send_raw(body, '/save-config', headers=signed_in + f"Authorization: Bearer {secret('y' * 6000)}\r\n"),
            send_raw(body, '/unknown', headers=signed_in)]


def back_up(cookie):
    """The file contains the secrets, so they have really arrived; it is taken back whole and refused when it is damaged."""
    status, _, file = ask('GET', '/download-config', headers=cookie)
    expect(status == 200 and file.count(secret('page')) == len(keys_of('page')), f'the backup: {status}, {file.count(MARK)} marks')
    expect(ask('POST', '/upload-config', file[:-1], JSON | cookie)[0] == 400, 'a damaged backup')
    status, _, text = ask('POST', '/upload-config', file, JSON | cookie)
    expect(status == 200, f'the backup is not taken back: {status} {text}')
    return f'{len(file)} bytes'


def refused_by_broker(cookie):
    """The password goes to a broker, which refuses it."""
    seen = []
    with socket.create_server(('127.0.0.1', int(os.environ['OT3_BROKER_PORT']))) as server:
        server.settimeout(BROKER_WAIT_S)

        def serve():
            connection, _ = server.accept()
            with connection:
                seen.append(connection.recv(1024))
                connection.sendall(REFUSED)
                time.sleep(1)

        broker = threading.Thread(target=serve, daemon=True)
        broker.start()
        fields = {'mqttAddress': BROKER_ADDRESS, 'mqttPort': BROKER_PORT, 'mqttUser': 'user', 'mqttPassword': secret('broker')}
        status, _, text = ask('POST', '/save-config', json.dumps(fields), JSON | cookie)
        expect(status == 200, f'/save-config: {status} {text}')
        broker.join(BROKER_WAIT_S)
    expect(seen and secret('broker').encode() in seen[0], 'the password has not reached the broker')
    return 'refused'


def search(others):
    """Also in hexadecimal, as ESP-IDF prints a buffer. The line of the start shows that this is the console of a unit."""
    time.sleep(3)
    with open(CONSOLE, encoding='utf-8', errors='replace') as file:
        lines = file.read().splitlines()
    expect(any('Open Thermostat 3, version' in line for line in lines), 'this is not the console of a unit')
    with open(SERVICES, encoding='utf-8') as file:
        own_tags = set(re.findall(r'"([^"]+)"', re.search(r'kOwnTags = \{(.*?)\}', file.read(), re.S).group(1)))
    strange = {tag for line in lines for tag in re.findall(r'I \(\d+\) ([^:]+):', line)} - own_tags - {CORE_DUMP}
    expect(not strange, f'lines at INFO that are not ours: {sorted(strange)}')
    # Only the number of the line: the result of a check is kept and shown around.
    found = [number for number, line in enumerate(lines, 1) if any(word in line for word in (MARK, *others)) or IN_HEX in line.lower()]
    expect(not found, f'a secret is on the console, lines {found[:20]}')
    return f'{len(lines)} lines, none with a secret'


def main(port):
    web_check.PORT = int(port)
    try:
        print('set-up page  ', set_up(), flush=True)
        cookie = log_in_and_out()
        session = cookie['Cookie'].split('=', 1)[1]
        expect(len(session) > len(MARK), 'the cookie is empty')
        print('login         ok', flush=True)
        print('damaged      ', damaged(cookie), flush=True)
        print('backup       ', back_up(cookie), flush=True)
        cookie = log_in(secret('page'))   # a restored backup may have ended the session
        print('broker       ', refused_by_broker(cookie), flush=True)
        state(headers=cookie)
        print('console      ', search((session, cookie['Cookie'].split('=', 1)[1])), flush=True)
    except (Failure, OSError, http.client.HTTPException, KeyError, ValueError) as error:
        print(f'WRONG: {type(error).__name__} {error}', flush=True)
        return 1
    return 0


if __name__ == '__main__':
    if len(sys.argv) != 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
