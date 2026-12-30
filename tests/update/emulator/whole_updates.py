#!/usr/bin/env python3
"""Updates of the whole firmware from a file, one after the other in one emulated unit. Started by whole_updates.sh: whole_updates.py PORT HOW_MANY.

After every update these must be true, or the exit code is 1:
- the program that runs has the new name, in its memory (whole_restarts.py) and on its page; the chip has started exactly once, and no crash was seen;
- the flash holds the sent file byte for byte in the other slot, and the version before, unchanged, in the slot that ran;
- the new version was on trial and confirmed itself, no earlier than the shortest trial, and the boot loader's list says so;
- every setting is the same as before, in the storage itself (read with ESP-IDF's nvs_tool.py) and in what the pages ask.
In update OT3_BUSY setpoints over MQTT, a finger on the screen and, if the unit has a radio, 50 Bluetooth packets a second have to be seen while the file comes in and
is written, pages and packets also while it is written alone, or it does not count either; the setpoint afterwards is the last one that was carried out."""
import base64
import bisect
import importlib.util
import json
import os
import pathlib
import re
import struct
import subprocess
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
TOP = HERE.parents[2]
sys.path.insert(0, str(TOP / 'tests/network/emulated'))
import mqtt_check as mqtt  # noqa: E402
import web_check as web  # noqa: E402
from web_check import Failure, expect  # noqa: E402

BUILD = TOP / 'firmware/build' / os.environ['OT3_VARIANT']
IMAGE, FLASH = BUILD / 'open_thermostat3_emulator.bin', BUILD / 'emulated_flash.bin'
CONSOLE = TOP / 'firmware/build/unit.console'
RESULTS = TOP / 'build/whole_updates'
DEBUGGER, RADIO, WORDS, FLAG = CONSOLE.with_name('unit.console.gdb'), RESULTS / 'air', RESULTS / 'words', RESULTS / 'busy'
HAS_RADIO = os.environ['OT3_VARIANT'].endswith('bluetooth')   # its line is that of the console, so there is none
FILE = {'Content-Type': 'application/octet-stream'}
AREAS = {'nvs': (0x9000, 0x5000), 'nvs1': (0x7B0000, 0x5000)}   # of nvs1 the firmware uses 20 KB (own_area.cpp)
CHOICES_AT, CHOICE_SECTOR, CONFIRMED = 0xE000, 0x1000, 2        # otadata, ESP_OTA_IMG_VALID
SLOTS = (0x10000, 0x3E0000)     # partitions.csv
SHORTEST_TRIAL_S = 60           # F08, section 5
BUSY_TRIAL_S = 15
OWN = 'ot3-update:'         # what the update itself keeps
SHOWN = ('/config-state', '/schedule-state', '/sensor-config-state', '/config-thermostat-state', '/algo-state')
QUIET_S = 12                # nothing is sent to the unit while it starts
TARGET, SETPOINT, SHOWN_SETPOINT = 20.5, 'ot-thermostat:roomSp', '/algo-state roomSetpoint'   # as set up; where it is stored; where a page shows it
# B79: CH max as the boiler has it from us. The unit stores that once, when it first tells the boiler: at every second turn of ID 57, about 1 or 2 min after a start.
BOILERS_LIMIT, BOILERS_LIMIT_WITHIN_S = 'ot3:capChLimit', 300
BUILT_IN_ROOM = 19.0            # of whole_restarts.py; the played thermometer says something between 20 and 22
LEAST = {'setpoints': 5, 'pages': 2, 'packets': 300}   # carried out, opened and taken while a file comes in and is written, to call the unit busy
LEAST_WRITING = {'pages': 1, 'packets': 50}    # the same between the answer to the upload and the end of the writing, which takes only seconds
# The end of a file, which waits for the unit to be busy: at most 4 min, because the unit ends an upload after 5. Before it comes nothing for BREAK_S, as after a gap in
# the Wi-Fi: Reception::kSilenceMs is longer. In the image without a console it also shows that a log line that cannot be written leaves `errno` alone (console_port.cpp).
BREAK_S = 8
HELD_BACK, PIECE, PIECE_EVERY_S = 240 * 1024, 256, 0.25
# None of them is the usual one. What the control does with them does not matter here, only that they stay.
CHOSEN = {'roomSpMax': 27, 'roomSpMin': 6, 'roomSpStep': 0.25, 'pidKp': 17, 'pidKi': 0.007, 'pidFloor': 36, 'chMax': 57, 'curveOffset': 50, 'curveSlope': -1.1,
          'hysteresisTop': 0.2, 'hysteresisBot': -0.25, 'sensorFailureSp': 41, 'sensorFaultChangeThreshold': 2, 'sensorFaultCountIgnore': 4, 'boostDelta': 1.5,
          'boostMinutes': 45, 'intSensorOffset': -0.5, 'extSensorOffset': 0.5, 'dispActBrightness': 200, 'dispDimBrightness': 90, 'dispOffTimeout': 240,
          'locationLat': 12.5, 'locationLng': -7.25, 'openWeatherMapApiKey': 'no key', 'mqttHaStatePeriod': 7, 'telemetryEn': False}


def image_named(version):
    """The program that runs, as if it had been built again under this name."""
    spec = importlib.util.spec_from_file_location('update_web_check', HERE / 'web_check.py')   # another file has the same name
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.IMAGE = IMAGE
    return module.renamed(version)


def partition_tool():
    folder = subprocess.run(['git', '-C', HERE, 'rev-parse', '--path-format=absolute', '--git-common-dir'], check=True, capture_output=True, text=True).stdout.strip()
    return next(pathlib.Path(folder).parent.glob('.toolchain/esp/esp-idf-v5.5.7/components/nvs_flash/nvs_partition_tool/nvs_tool.py'))


def stored():
    """{namespace:key: kind and value} of both areas, without what the update keeps for itself. As JSON, because as text the tool leaves out what is in a blob."""
    tool, environment = partition_tool(), os.environ | {'PYTHONDONTWRITEBYTECODE': '1'}
    entries = {}
    for name, (start, size) in AREAS.items():
        part = RESULTS / f'{name}.bin'
        part.write_bytes(in_flash(start, size))
        found = subprocess.run([sys.executable, tool, '-d', 'minimal', '-f', 'json', '--color', 'never', part], check=True, capture_output=True, text=True, env=environment).stdout
        for entry in json.loads(found):
            entries.setdefault(f'{entry["namespace"]}:{entry["key"]}', []).append((entry['encoding'], entry['data']))
    return {key: value for key, value in entries.items() if not key.startswith(OWN)}


def in_flash(start, size):
    with FLASH.open('rb') as flash:
        flash.seek(start)
        return flash.read(size)


def running_slot():
    """From otadata: the slot of the highest number, and the state of its entry."""
    content = in_flash(CHOICES_AT, 2 * CHOICE_SECTOR)
    entries = [struct.unpack('<I20xI', content[at:at + 28]) for at in (0, CHOICE_SECTOR)]
    number, state = max(entry for entry in entries if entry[0] != 0xFFFFFFFF)
    return (number - 1) % 2, state


def on_pages():
    return {f'{path} {name}': value for path in SHOWN for name, value in web.state(path).items()}


def is_changing(name):
    """What the unit measures, hears, works out or does. The names are exact, so that no setting is left out with them."""
    return re.search(r'algo-state (capMap|roomTemp)$|config-state pidIntegral$|config-thermostat-state chTarget$|config-thermostat-state (\w*Temp|\w*(LastSeen|Connected|FeelsLike)|curveOutsideState)$|uptime|rssi', name)


def changing():
    return {name: value for name, value in on_pages().items() if is_changing(name)}


def shown():
    """What the pages ask for, without what goes on by itself. `capMap` is what the boiler has answered since the start."""
    return {name: value for name, value in on_pages().items() if not is_changing(name)}


def compare(before, after, what):
    different = {name: (before.get(name), after.get(name)) for name in before.keys() | after.keys() if before.get(name) != after.get(name)}
    expect(not different, f'{what} before and after: {different}')


def patiently(question, seconds, text):
    """The first answer that is neither false nor a broken connection."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            if answer := question():
                return answer
        except (OSError, web.http.client.HTTPException, Failure):
            pass
        time.sleep(1)
    raise Failure(f'{text}: not within {seconds} s')


def settle():
    """Settings are written a few seconds after the change."""
    last, same_since = stored(), time.monotonic()
    while time.monotonic() - same_since < 8:
        time.sleep(1)
        if (now := stored()) != last:
            last, same_since = now, time.monotonic()
    expect(len(last) > len(CHOSEN), f'only {len(last)} settings in the storage')
    return last


def told(path, since, pattern):
    """(time, text) of the lines "... @TIME" of the debugger or "KIND TIME ..." of the radio that fit, from this time on."""
    lines = (re.fullmatch(pattern, line) for line in path.read_text(errors='replace').splitlines())
    return [(float(match['time']), match['text']) for match in lines if match and float(match['time']) >= since]


def by_debugger(since, what):
    return told(DEBUGGER, since, rf'(?P<text>{what}.*) @(?P<time>[0-9.]+)')


def packets_between(begin, end):
    """How many Bluetooth packets the unit has taken."""
    counts = told(RADIO, 0, r'air (?P<time>[0-9.]+) (?P<text>-?\d+)')
    first, last = (max(bisect.bisect([at for at, _ in counts], time_s) - 1, 0) for time_s in (begin, end))
    return int(counts[last][1]) - int(counts[first][1])


def rooms_told(place):
    """The room temperatures that the boiler was told from this place of its log on (ID 24)."""
    words = [int(line.split()[1], 16) for line in WORDS.read_text().splitlines()[place:] if len(line.split()) == 3]
    return [(word & 0xFFFF) / 256 for word in words if word >> 16 & 255 == 24]


class Disturber:
    """A setpoint a second over MQTT until the unit restarts, each another than the one before: it is shown on the screen, sent to every page and due to be stored. More
    would only wait in front of the unit, because while a file comes in the emulator needs seconds for a pass of the main loop."""
    LOWEST, STEP, COUNT = 8, 0.5, 38

    def __init__(self):
        self.sent, self.heard, self.goes_on = [], [], True
        self.topic = mqtt.topic_of_command('targetTemperature')
        self.page = web.Browser()
        self.tasks = [threading.Thread(target=run, daemon=True) for run in (self.send, self.listen)]
        for task in self.tasks:
            task.start()

    def send(self):
        while self.goes_on:
            self.sent.append(self.LOWEST + self.STEP * (len(self.sent) % self.COUNT))
            mqtt.BROKER.publish(self.topic, str(self.sent[-1]))
            time.sleep(1)

    def listen(self):
        """What a page hears of has really been carried out."""
        try:
            while True:
                target = float(self.page.state()['c_target'])
                if target in self.sent and [target] != self.heard[-1:]:
                    self.heard.append(target)
        except (OSError, Failure):
            pass    # the unit has restarted

    def end(self):
        self.goes_on = False
        self.tasks[0].join()

    def may_be_stored(self):
        """The last setpoint that a page has heard of, or a later one, which no page was told of any more. An older one must not be there."""
        return self.sent[len(self.sent) - 1 - self.sent[::-1].index(self.heard[-1]):]


def set_target():
    mqtt.BROKER.publish(mqtt.topic_of_command('targetTemperature'), str(TARGET))
    mqtt.wait_for_state(20, 'the setpoint', lambda values: values['targetTemperature'] == TARGET)


def set_up():
    """Settings that are not the usual ones, by page and MQTT."""
    mqtt.BROKER.open()
    web.save(mqttAddress=mqtt.ADDRESS, mqttPort=int(os.environ['OT3_BROKER_PORT']), **CHOSEN, **mqtt.RIGHT)
    mqtt.wait_for_login(40)
    mqtt.wait(lambda: len(mqtt.BROKER.filters) == 2, 20, 'subscriptions')
    mqtt.wait_for_state(20, 'state')
    mqtt.BROKER.publish(mqtt.topic_of_command('schedule'), json.dumps({'skd_en': False, 'skd': {'mo': [{'t': '06:30', 'v': 21.5}, {'t': '22:00', 'v': 17}]}}))
    set_target()
    now = web.state()
    different = {name: (value, now[name]) for name, value in CHOSEN.items() if name in now and not isinstance(value, str) and abs(now[name] - value) > 1e-5}
    expect(not different, f'not taken: {different}')


def wait_for_boilers_limit():
    """Before the first picture of the storage, because an update is faster than this entry. From then on it is compared like every other one."""
    began = time.monotonic()
    entry = patiently(lambda: stored().get(BOILERS_LIMIT), BOILERS_LIMIT_WITHIN_S, f'{BOILERS_LIMIT} in the storage')
    expect(entry == [('uint8_t', CHOSEN['chMax'])], f'{BOILERS_LIMIT} is {entry}, but CH max is {CHOSEN["chMax"]}')
    print(f'{BOILERS_LIMIT} is stored, {entry[0][1]}, {time.monotonic() - began:.0f} s after the settings', flush=True)


def in_pieces(file, is_enough):
    """The file as a slow connection sends it: with a break, and its end takes until the unit was busy enough, however slow this computer is just now, but at most 4 minutes."""
    place = len(file) - HELD_BACK
    yield file[:place]
    time.sleep(BREAK_S)
    while place < len(file) and not is_enough():
        yield file[place:place + PIECE]
        place += PIECE
        time.sleep(PIECE_EVERY_S)
    yield file[place:]


def upload(file, version, is_enough):
    """Returns when all of it had come and when it was written."""
    connection = web.http.client.HTTPConnection(web.HOST, web.PORT, timeout=120)
    connection.request('POST', '/fw-upload', in_pieces(file, is_enough), FILE | {'Content-Length': str(len(file))})
    answer = connection.getresponse()
    status, text = answer.status, answer.read().decode()
    connection.close()
    expect(status == 200 and json.loads(text) == {'ok': True, 'id': version}, f'{status} {text}')
    received = time.monotonic()
    while not (now := web.ask('GET', '/ota-progress')[2]).startswith('done:'):
        expect(now.startswith('run:') and time.monotonic() - received < 300, f'not written: {now}')
        time.sleep(0.3)
    return received, time.monotonic()


def disturbances(begin, end, disturber):
    counts = {'setpoints': len(disturber.heard), 'pages': len(by_debugger(begin, 'page')) - len(by_debugger(end, 'page'))}
    if HAS_RADIO:
        counts['packets'] = packets_between(begin, end)
    return counts


def is_busy(counts, least=LEAST):
    return all(count >= least.get(name, 0) for name, count in counts.items())


def check_busy(begin, received, written, disturber):
    counts = disturbances(begin, written, disturber)
    print(f'    busy during the {written - begin:.0f} s of the update: {counts}', flush=True)
    expect(is_busy(counts), f'not busy enough: {counts}, at least {LEAST}')
    counts = {name: count for name, count in disturbances(received, written, disturber).items() if name in LEAST_WRITING}
    print(f'    of these during the {written - received:.1f} s of the writing: {counts}', flush=True)
    expect(is_busy(counts, LEAST_WRITING), f'not busy enough while it was written: {counts}, at least {LEAST_WRITING}')


def with_last_setpoint(settings, pages, kept, disturber):
    """The settings and pages from before, but with the last setpoint of the disturber, if it is the one that was stored."""
    [(kind, data)] = kept[SETPOINT]
    [setpoint] = struct.unpack('<f', base64.b64decode(data))
    expect(setpoint in disturber.may_be_stored(), f'{setpoint} is stored, but one of {disturber.may_be_stored()} was due; pages heard {disturber.heard}')
    print(f'    the last setpoint, {setpoint}, was kept over the restart', flush=True)
    return settings | {SETPOINT: [(kind, data)]}, pages | {SHOWN_SETPOINT: setpoint}


def check_flash(slot, before, file):
    """The other slot holds the file, and the one that ran is untouched."""
    expect(in_flash(SLOTS[1 - slot], len(file)) == file, 'the other slot does not hold the file')
    expect(in_flash(SLOTS[slot], len(before)) == before, 'the slot of the version before has changed')


def check_starts(since, version):
    """What the chip did, seen from outside of the firmware."""
    starts, runs = by_debugger(since, 'start'), {text for _, text in by_debugger(since, 'runs')}
    expect(len(starts) == 1 and runs == {f'runs {version}'} and not by_debugger(since, 'crash'), f'starts {starts}, {runs}, crashes {by_debugger(since, "crash")}')
    if HAS_RADIO:   # the chip's own ROM tells the radio
        resets = told(RADIO, since, r'rst (?P<time>[0-9.]+) (?P<text>.*)')
        expect(len(resets) == 1 and resets[0][1] == '0xc (RTC_SW_CPU_RST)', f'resets {resets}')


def check_console(place, version, slot):
    text = re.sub(r'\x1b\[[0-9;]*m', '', CONSOLE.read_bytes()[place:].decode(errors='replace'))
    expect(not re.search(r'Guru Meditation|abort\(\)|assert failed|panic|Backtrace', text) and text.count('rst:0x') == 1, f'more than one start, or a crash: {re.findall("rst:.*", text)}')
    after = text[text.index('rst:0x'):]
    names = set(re.findall(r'App version: +(\S+)|Open Thermostat 3, version (\S+) of .*, in (\S+)', after))
    expect(names == {(version, '', ''), ('', version, f'app{slot}')} and 'this version is on trial' in after, f'started: {names}')


def update(number, version, before_version, before_file):
    settings, pages, (slot, _), console = settle(), shown(), running_slot(), CONSOLE.stat().st_size
    file = image_named(version)
    begin = time.monotonic()
    disturber = Disturber() if number == int(os.environ['OT3_BUSY']) else None
    if disturber:
        FLAG.touch()
    received, written = upload(file, version, lambda: not disturber or is_busy(disturbances(begin, time.monotonic(), disturber)))
    if disturber:
        check_busy(begin, received, written, disturber)
    patiently(lambda: by_debugger(begin, 'start'), 60, 'the restart')
    if disturber:
        disturber.end()
        FLAG.unlink()   # a start under this load took the emulator 47 s once, and the trial allows 60 s until the first pass of the control
    time.sleep(QUIET_S)
    words = len(WORDS.read_text().splitlines())
    now = patiently(lambda: 'looking' not in (state := web.state('/ota-state')) and state, 90, 'the page of the new version')   # it reads the other slot first
    expect(now['installed']['version'] == version and now['previous'] and now['previous']['version'] == before_version, now)
    expect(now['trial'] > 0 and now['last'] is None, f'not on trial: {now}')
    if disturber:
        FLAG.touch()   # and again for the first part of the trial
        time.sleep(BUSY_TRIAL_S)
        FLAG.unlink()
    now = patiently(lambda: (state := web.state('/ota-state'))['trial'] == 0 and state, 240, 'the confirmation')
    last = now['last']
    expect((last['from'], last['to'], last['result'], 'lost' in last) == (before_version, version, 'confirmed', False), now)
    expect(now['installed']['version'] == version, now)
    confirmed = time.monotonic() - by_debugger(begin, 'start')[0][0]
    expect(confirmed >= SHORTEST_TRIAL_S, f'confirmed after {confirmed:.0f} s')
    expect(running_slot() == (1 - slot, CONFIRMED), f'slot {slot} before, now {running_slot()}')
    check_flash(slot, before_file, file)
    kept = settle()
    if disturber:
        settings, pages = with_last_setpoint(settings, pages, kept, disturber)
    compare(settings, kept, 'settings in the storage')
    compare(pages, shown(), 'settings on the pages')
    check_starts(begin, version)
    if not HAS_RADIO:
        check_console(console, version, 1 - slot)
    rooms = rooms_told(words)
    expect(rooms and (20 < rooms[-1] < 22) == HAS_RADIO and (HAS_RADIO or rooms[-1] == BUILT_IN_ROOM + CHOSEN['intSensorOffset']), f'the boiler hears {rooms}')
    if disturber:
        set_target()
    memory = {name: value for name, value in web.state('/system-status').items() if name.startswith('memFree')}
    print(f'update {number} {"busy " if disturber else ""}to {version}: slot {slot} to {1 - slot}, received in {received - begin:.0f} s, written after {written - begin:.0f} s, '
          f'confirmed {confirmed:.0f} s after the start; {len(settings)} settings and {len(pages)} values on pages are the same; room {rooms[-1]:.2f}; {memory}', flush=True)
    return file


def main(port, count):
    web.PORT = int(port)
    set_up()
    wait_for_boilers_limit()
    version, file = web.state('/ota-state')['installed']['version'], IMAGE.read_bytes()
    print(f'{os.environ["OT3_VARIANT"]}, version {version}; not compared, because it goes on by itself: {sorted(changing())}', flush=True)
    for number in range(1, int(count) + 1):
        new = f'9.9.{number}'
        file = update(number, new, version, file)
        version = new
    print(f'{count} updates in a row', flush=True)


if __name__ == '__main__':
    try:
        main(*sys.argv[1:])
    except (Failure, OSError, web.http.client.HTTPException, ValueError, KeyError, IndexError) as fault:
        sys.exit(f'FAILED {type(fault).__name__} {fault}')
