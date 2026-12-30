"""The standard run for the memory of the whole unit: what a house does with it at the worst moment. Used by bluetooth_in_emulator.py (run `whole`), which plays
the radio and the boiler. The figures are the unit's own (`/system-status`, KiB of internal memory); docs/resource-budget.md, "The whole image", takes them over.
Not possible in the emulator: the Wi-Fi driver and its search, the Bluetooth controller, TLS."""
import os
import pathlib
import socket
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'network/emulated'))
with socket.socket() as place:   # mqtt_check makes its broker when it is loaded
    place.bind(('127.0.0.1', 0))
    os.environ['OT3_BROKER_PORT'] = str(place.getsockname()[1])
import mqtt_check  # noqa: E402
import web_check  # noqa: E402

FIGURES = {'free': 'memFreeTotal', 'block': 'memFreeLargest', 'lowest': 'memFreeSmallest'}
LIVE_PAGES = web_check.WEB_CONNECTIONS - 1  # the last place is for the questions
WITH_LIVE_PAGES_S = 20


def figures():
    now = web_check.state('/system-status')
    return {name: now[field] for name, field in FIGURES.items()}


def least(seconds, live=()):
    """The least of each figure in that time, while the live pages take what they are sent."""
    until, found = time.monotonic() + seconds, figures()
    while time.monotonic() < until:
        for browser in live:
            browser.state()
        found = {name: min(found[name], value) for name, value in figures().items()}
        time.sleep(0.2)
    return found


def standard():
    """Yields the name of each part and its figures."""
    yield 'after the start', least(5)
    said = mqtt_check.check_login()
    yield f'MQTT ({said})', least(5)
    for page in web_check.PAGES:
        web_check.ask('GET', page)
    yield 'all pages loaded', figures()
    live = [web_check.Browser() for _ in range(LIVE_PAGES)]
    yield f'{LIVE_PAGES} live pages', least(WITH_LIVE_PAGES_S, live)
    web_check.save(roomSpMax=27)
    yield 'and a page saved', least(5, live)
    logins = len(mqtt_check.BROKER.logins)
    mqtt_check.BROKER.drop()
    mqtt_check.wait(lambda: len(mqtt_check.BROKER.logins) > logins, 30, 'login after the break')
    yield 'and MQTT connected again, with all announcements', least(10, live)
    for browser in live:
        browser.close()
    yield 'afterwards', least(10)
