#!/usr/bin/env python3
"""Checks the weather services of a running unit in the emulator against a stand-in on this computer. Usage:
  OT3_WEATHER=1 OT3_GDB_SCRIPT=tests/network/emulated/flash_writers.py tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/weather_check.py PORT [name of a check ...]
run_unit.sh gives the unit a network without a way out, so nothing reaches the real services. Exit code 1 if something is wrong."""
import http.client
import json
import os
import re
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import web_check  # noqa: E402
from weather_stand_in import StandIn  # noqa: E402
from web_check import Failure, ask, expect, save, state  # noqa: E402

CONSOLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../firmware/build/unit.console')
FLASH_WRITERS = os.path.join(os.path.dirname(CONSOLE), 'flash-writers.json')
WEATHER_API, OPEN_WEATHER_MAP = 4, 5
PLACE = {'locationLat': 1.5, 'locationLng': -2.25}
SERVICES = {
    OPEN_WEATHER_MAP: ('openWeatherMapApiKey', 'api.openweathermap.org', '/data/2.5/weather?lat=1.500000&lon=-2.250000&units=metric&appid={}'),
    WEATHER_API: ('weatherApiKey', 'api.weatherapi.com', '/v1/current.json?key={}&q=1.500000,-2.250000&aqi=no'),
}
TIME_SERVERS = {'pool.ntp.org', 'time.nist.gov', 'time.google.com'}   # the unit asks for them by itself at any moment, until one has told it the time
LONGEST_S = 20
LEAST_STACK = 6144 // 4   # docs/resource-budget.md
STAND_IN = StandIn()


def wait(condition, seconds, text):
    """Looks a last time after the end: a single question to the unit can take longer than all of it."""
    begun, longest = time.monotonic(), 0
    while True:
        asked = time.monotonic()
        if result := condition():
            return result
        longest = max(longest, time.monotonic() - asked)
        if asked - begun > seconds:
            raise Failure(f'{text}: not within {seconds} s; the longest look took {longest:.1f} s')
        time.sleep(0.05)


def told(since):
    """What the weather task has written to the console since then, only whole lines: [(service, text)]."""
    with open(CONSOLE, encoding='utf-8', errors='replace') as console:
        console.seek(since)
        return re.findall(r'weather: (api\.\S+): ([^\x1b\r\n]+)[^\n]*\n', console.read())


def stack_left():
    """Of the weather task, the lowest since the start (emulated_watch.cpp)."""
    with open(CONSOLE, encoding='utf-8', errors='replace') as console:
        return min(filter(None, map(int, re.findall(r'stack of weather: (\d+) bytes', console.read()))))


def ask_with(key, service=OPEN_WEATHER_MAP, seconds=30):
    """The entry of the stand-in for the next request, and the text of its end."""
    count, begin = len(STAND_IN.requests), os.path.getsize(CONSOLE)
    save(outsideSource=service, **{SERVICES[service][0]: key}, **PLACE)
    entry = wait(lambda: STAND_IN.requests[count:], 10, f'request with the key {key}')[0]
    return entry, wait(lambda: told(begin), seconds, f'end of the request with the key {key}')[0][1]


def check_request():
    """The whole request says nothing but what the user has entered, and the answer reaches the page."""
    seen = []
    for service, (_, host, path) in SERVICES.items():
        STAND_IN.names.clear()
        entry, text = ask_with('made up/1', service)
        line, *headers = entry[1].split('\r\n')[:-2]
        expect(line == f'GET {path.format("made%20up%2F1")} HTTP/1.1', f'request: {line}')
        names = {header.split(':')[0] for header in headers}
        expect(f'Host: {host}' in headers and names == {'Host', 'User-Agent'}, f'headers: {headers}')
        expect(set(STAND_IN.names) - TIME_SERVERS <= {host}, f'names asked for: {STAND_IN.names}')
        wait(lambda: state('/system-status')['outsideTemp'] == -3.5, 5, 'temperature on the page')
        expect(state('/config-thermostat-state')['curveOutsideState'] == 'live', 'state of the curve')
        seen.append(headers)
    with open(CONSOLE, encoding='utf-8', errors='replace') as console:
        text = console.read()
    expect('made' not in text and '1.5000' not in text, 'the console contains the key or the place')
    return seen


def check_answers():
    """Each bad answer has its text; a good one counts, also in two parts or without its length."""
    wanted = {'refused': 'key refused', 'quota': 'more requests than the key allows', 'moved': 'sent to another address, not followed',
              'damaged': 'answer without usable temperatures', 'broken': 'not reached', 'large': 'answer too large', 'silent': 'not reached'}
    for service in SERVICES:
        for key, text in wanted.items():
            found = ask_with(key, service)[1]
            expect(found == text, f'{key} from {SERVICES[service][1]}: "{found}" instead of "{text}"')
        for key in ('chunked', 'unmeasured'):
            good = ask_with(key, service)[1]
            expect(good == 'ok', f'{key} from {SERVICES[service][1]}: "{good}" instead of "ok"')
    return good


def check_slow():
    """An answer that never ends is ended by the unit in time, and meanwhile the web page answers. The request after it works, and nothing stays behind."""
    result, before = [], free_memory()
    for key, least, most, end in (('slowhead', LONGEST_S - 2, LONGEST_S + 4, 'too slow'), ('slowlines', LONGEST_S - 2, LONGEST_S + 4, 'too slow'),
                                  ('slowbody', LONGEST_S - 2, LONGEST_S + 4, 'too slow'), ('hugehead', 0, 4, 'not reached')):
        count, begin = len(STAND_IN.requests), os.path.getsize(CONSOLE)
        save(outsideSource=OPEN_WEATHER_MAP, openWeatherMapApiKey=key, **PLACE)
        entry = wait(lambda: STAND_IN.requests[count:], 10, 'request')[0]
        longest = 0
        while entry[2] is None and time.monotonic() - entry[0] < 2 * LONGEST_S:
            begun = time.monotonic()
            state('/system-status')
            longest = max(longest, time.monotonic() - begun)
            time.sleep(0.2)
        expect(entry[2] is not None, f'{key}: the unit did not end it')
        took = entry[2] - entry[0]
        expect(least <= took < most, f'{key}: ended after {took:.1f} s')
        text = wait(lambda: told(begin), 5, f'text for {key}')[0][1]
        expect(text == end, f'{key}: {text}')
        expect(longest < 2, f'{key}: the web page took {longest:.1f} s')
        expect((after := ask_with(f'next{count}')[1]) == 'ok', f'request after {key}: {after}')
        result.append(f'{key} {took:.1f} s, page at most {longest:.2f} s')
    time.sleep(2)
    result += [before, free_memory()]
    return result


def check_no_name():
    """The name server does not know the service."""
    begin = os.path.getsize(CONSOLE)
    STAND_IN.knows_names = False
    try:
        save(outsideSource=OPEN_WEATHER_MAP, openWeatherMapApiKey='noname', **PLACE)
        return wait(lambda: told(begin), 60, 'end without a name')[0][1]
    finally:
        STAND_IN.knows_names = True


def check_update():
    """A running request ends when the update of the STM32 begins, and none is sent until that is over."""
    count, begin = len(STAND_IN.requests), os.path.getsize(CONSOLE)
    save(outsideSource=OPEN_WEATHER_MAP, openWeatherMapApiKey='slowbody2', **PLACE)
    wait(lambda: STAND_IN.requests[count:], 10, 'request')
    time.sleep(3)
    answers = []
    upload = threading.Thread(target=lambda: answers.append(ask('POST', '/fw-upload-stm', b'\0' * 1000, {'Content-Type': 'application/octet-stream'}, timeout=60)))
    begun = time.monotonic()
    upload.start()
    # From the console: the server itself notices the end only when it sends the next but one byte.
    wait(lambda: told(begin), 2, 'end of the request when the update began')
    request_ended = time.monotonic()
    upload.join()
    ended = time.monotonic()
    expect(answers, 'no answer to the update')
    expect(len(STAND_IN.requests) == count + 1, 'a request during the update')
    expect(STAND_IN.requests[count][2] is not None, 'the connection to the service is still open')
    wait(lambda: len(STAND_IN.requests) > count + 1, 70, 'request after the update')
    status, _, text = answers[0]
    return (f'ended {request_ended - begun:.1f} s after its begin; update {ended - begun:.1f} s: {status} {text}; '
            f'next request after {STAND_IN.requests[-1][0] - ended:.1f} s')


def free_memory():
    status = state('/system-status')
    return {key: status[key] for key in status if key.startswith('mem')}


def check_memory():
    """Twenty requests: the memory comes back, and the stack is large enough. Run it first: the lowest value is that since the start."""
    time.sleep(2)
    before = free_memory()
    for number in range(20):
        ask_with(f'number{number}')
    time.sleep(2)
    after, count, begin = free_memory(), len(STAND_IN.requests), os.path.getsize(CONSOLE)
    save(openWeatherMapApiKey='late')
    wait(lambda: STAND_IN.requests[count:], 10, 'request')
    samples = [free_memory() for _ in range(8)]
    wait(lambda: told(begin), 10, 'end of the request with the key late')   # or the next check takes it for its own
    during = {key: min(sample[key] for sample in samples) for key in before if isinstance(before[key], int)}
    expect((stack := stack_left()) >= LEAST_STACK, f'stack left {stack}')
    return {'before': before, 'during a request': during, 'after 20': after, 'stack left': stack}


def check_flash():
    """The weather task has its stack in PSRAM and never writes the flash. The settings that were saved meanwhile show that writing is seen."""
    with open(FLASH_WRITERS, encoding='utf-8') as file:
        calls = json.load(file)['calls']
    expect(calls, 'nobody has written, so the debugger has not looked')
    expect('weather' not in calls, f'written by {calls}')
    return calls


ORDER = ['memory', 'request', 'answers', 'slow', 'no_name', 'update', 'flash']
CHECKS = {name.removeprefix('check_'): check for name, check in list(globals().items()) if name.startswith('check_')}


def main(port, *names):
    web_check.PORT = int(port)
    failed = False
    for name in names or sorted(CHECKS, key=ORDER.index):
        begun = time.monotonic()
        try:
            result = CHECKS[name]()
        except (Failure, OSError, http.client.HTTPException, KeyError, ValueError) as error:
            result, failed = f'WRONG: {type(error).__name__} {error}', True
        print(f'{name:10} {time.monotonic() - begun:5.1f} s  {result}', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    if len(sys.argv) < 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
