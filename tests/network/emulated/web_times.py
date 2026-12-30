#!/usr/bin/env python3
"""Measures the web server of a running unit in the emulator. Usage:
  tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/web_times.py PORT [rounds, 60 unless given]
Prints median and largest time of a first load of the main page with its files, as a browser does it, and of the way from a new target to the live message.
For comparisons of two images one after the other on a quiet computer, not in the lane for small jobs: the emulator is slower than the unit."""
import concurrent.futures
import http.client
import os
import re
import statistics
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import web_check  # noqa: E402
from web_check import HOST, Browser, ask, expect  # noqa: E402

CONNECTIONS = 6   # a browser opens so many to one address


def load():
    """Seconds for the page and its files with new connections, nothing kept from before."""
    begun = time.monotonic()
    status, _, text = ask('GET', '/')
    expect(status == 200, f'/: {status}')
    files = sorted(set(re.findall(r'"(/a/[^"]+)"', text)))
    expect(files, 'the page names no files')

    def fetch(some):
        connection = http.client.HTTPConnection(HOST, web_check.PORT, timeout=30)
        for path in some:
            connection.request('GET', path, headers={'Accept-Encoding': 'gzip'})
            answer = connection.getresponse()
            answer.read()
            expect(answer.status == 200, f'{path}: {answer.status}')
        connection.close()
    with concurrent.futures.ThreadPoolExecutor(CONNECTIONS) as pool:
        list(pool.map(fetch, [files[place::CONNECTIONS] for place in range(min(CONNECTIONS, len(files)))]))
    return time.monotonic() - begun


def live(sender, listener, target):
    """Seconds until another browser is told the new target."""
    begun = time.monotonic()
    sender.send(f'c_target={target}')
    while listener.state()['c_target'] != target:
        pass
    return time.monotonic() - begun


def report(name, times):
    times = [1000 * value for value in times]
    print(f'{name}: median {statistics.median(times):.0f} ms, largest {max(times):.0f} ms, {len(times)} times', flush=True)


def main(port, rounds='60'):
    web_check.PORT = int(port)
    load()   # the very first one also waits for the start of the unit
    report('first load of the main page', [load() for _ in range(int(rounds))])
    sender, listener = Browser(), Browser()
    first = listener.state()
    expect(first['c_mode'] != 'manual', 'the unit is in the mode manual')
    times = []
    for number in range(int(rounds)):
        times.append(live(sender, listener, '20.0' if number % 2 else '20.5'))
        time.sleep(0.3)   # so that nothing waits from the time before
    report('new target to live message', times)
    live(sender, listener, first['c_target'])
    return 0


if __name__ == '__main__':
    if len(sys.argv) < 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
