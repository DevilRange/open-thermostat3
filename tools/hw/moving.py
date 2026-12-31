#!/usr/bin/env python3
"""F11: the original's image and ours one after the other on the same settings storage. Finds what is lost, changed or used differently.

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/hw/moving.py PROGRAM FOLDER [fresh typical full crowded overcrowded | FILE with the whole flash]

PROGRAM is our device_moving (tests/device), FOLDER takes the storage after each step (NAME-1-original.bin and so on: `nvs`, then the first 20 KB of `nvs1`) for tools/hw/nvs_area.py.
The original: its complete image in the CPU emulator, with its own NVS library on 20 KB of flash. Ours: the device application on the PC. What it writes is
put into the same flash with the original's library, because both are built with ESP-IDF 5.5.5. Needs reference/ (not in the repository), without it "skipped". Made-up values only.
Ends with 1 if there is a difference.
"""
import collections
import difflib
import json
import os
import re
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from moving_original import NVS_SIZE, Library, Original, Pages
from hwenv import FW
from nvs_area import FLASH_SIZE, PLACES, by_name, read_area

ROOM = 19.0
SECONDS = {'typical': 180}  # of operation side by side; the other storages 60
LETTER = {'u8': 'b', 'i32': 'i', 'u32': 'u', 'i64': 'l', 'str': 's', 'blob': 'x'}
NAME_OF = {letter: name for name, letter in LETTER.items()}
DAYS = ('mo', 'tu', 'we', 'th', 'fr', 'sa', 'su')
SHORT_WEEK = json.dumps({d: [{'t': '06:30', 'v': 21}, {'t': '22:15', 'v': 18.5}] for d in DAYS}, separators=(',', ':'))
FULL_WEEK = json.dumps({d: [{'t': f'{i:02}:{i:02}', 'v': 18.5 if i % 2 else 21} for i in range(24)] for d in DAYS}, separators=(',', ':'))

TYPICAL = dict(chMode='heat', roomSp=20.5, pidKp=20.0, pidKi=0.008, chMin=37.0, chLimit=56.0, IntSensOffs=236, mqttIp='192.0.2.10', mqttUser='thermostat',
               mqttPass='not-a-secret', HaStatePeriod=10, DispOffTout=0, DispActBright=200, scheduleEn=True, schedule=SHORT_WEEK, tzId=343,
               tz='EET-2EEST,M3.5.0/3,M10.5.0/4', telemetryEn=False)
# Every setting at a value that is not its default and that the original's own page can store; only webAuthEn stays off, otherwise the page wants the password.
FULL = dict(
    sleepDisable=True, otPrint=True, heatSensFail=True, loopMaxModLvl=False, telemetryEn=False, usePerceivTemp=True, HaStatePeriod=60, OtMqttOut=1, HeatingAlgo=1,
    OutTempSrc=5, DispActBright=201, DispDimBright=11, DispDimTout=31, DispOffTout=0, RoomSpMin=7, RoomSpMax=28, IntSensOffs=236, ExtSensOffs=30, OwFaultThrsh=2.5,
    OwFaultCntIgn=7, tempSource=1, mqttPort=8883, mqttTimeout=900, chLimit=56.5, chMin=37.0, manualSetpoint=44.0, roomTempFilter=0.02, pidKi=0.008, pidKp=20.0,
    roomSp=20.5, dhwSp=48.0, sensorFailSp=41.0, locationLat=12.345, locationLng=-54.321, HysteresisTop=0.3, HysteresisBot=-0.4, CurveOffset=50.5, CurveSlope=-1.5,
    RoomSpStep=0.1, chMode='heat', dhwMode='off', bleSensorAddr='a4:c1:38:01:02:03', mqttIp='broker.' + 'x' * 50 + '.example', mqttUser='u' * 64,
    mqttPass='p' * 128, weatherApi='w' * 31, openWeatherApi='o' * 32, mqttUseTls=True, mqttIdTopics=False, OtaMark='', tzId=343,
    tz='EET-2EEST,M3.5.0/3,M10.5.0/4', scheduleEn=True, schedule=FULL_WEEK, memberId=8, modLevel=80, remoteJwt='j' * 400, remoteBrkUri='mqtts://cloud.example:8883',
    remoteUser='r' * 64, remotePass='q' * 64, rmtTopicPfx='prefix/of/the/topics', webAuthEn=False, webAuthHash='0123456789abcdef' * 6,
    sntpSrv1='ntp1.example', sntpSrv2='ntp2.example', sntpSrv3='ntp3.example', applType=2, flowAtDesign=48.0, emitExp=1.3, trimAuth=6.0, kpBase=3.0, minBurnSec=240,
    minOffSec=360, maxCyclesH=4, dmRelease=45.0, rampLimit=1.0, condTarget=50.0, heatLimitD=2.0, quickSetback=False, frostProt=False, frostTemp=7.0, outFilterH=3.0,
    bldTimeConstH=30.0, emitterCap=55.0, boilerFloor=38.0, pwmLowLoad=False, pwmId14Zero=True, adaptCurve=False, optStart=False, maxPreheatMin=120,
    legionellaEn=True, legionellaDay=3, learnM0=41.5, learnTflow=39.25, learnOpv=1.5, learnDemandH=12.75, capUnsup=0x00020004, capQuar=0x100, capKey=0x1814)
# What the original takes over, one after the other. The learned curve comes last: a new flowAtDesign clears it.
STORAGES = {'fresh': [], 'typical': [TYPICAL], 'full': [FULL, {'learnFad': 47.5}]}
# Settings of ours only, at values that are not their defaults.
OWN = {'openWindowEn': ('bool', False), 'boostDelta': ('float', 3.5), 'boostMinutes': ('i32', 90), 'pidFloor': ('float', 37.0), 'sensorFallback': ('bool', True), 'exhaustOther': ('bool', True),
       'burnerProt': ('u8', 2), 'bpRest': ('u8', 25), 'bpLimit': ('float', 0.3)}
# The same right after moving in (F11, point 2): burner protection and everything else that heats differently is off until somebody chooses it.
OWN_AT_FIRST = {'openWindowEn': ('bool', True), 'boostDelta': ('float', 2.0), 'boostMinutes': ('i32', 60), 'pidFloor': ('float', 0.0), 'sensorFallback': ('bool', False), 'exhaustOther': ('bool', False),
                'burnerProt': ('u8', 0), 'bpRest': ('u8', 0), 'bpLimit': ('float', 0.0)}
# Ours alone stores these, once, on a storage without any of the signs that somebody has heated with it, and after a reset (design-decisions.md, no. 89).
START_VALUES = {'pidKp': 20.0, 'pidKi': 0.005, 'pidFloor': 25.0}
SIGNS_OF_HEATING = {'chMode', 'HeatingAlgo', 'pidKp', 'pidKi', 'chMin', 'chLimit', 'pidFloor', 'schedule'}
ROOM_VALUE, STATUS = 24, 0  # OpenTherm messages: the room temperature, what the thermostat asks for
NEVER_CHANGED = ('OtaMark',)  # a text there starts a download
OWN_AREA = 'nvs1/'
SPACES = {name: name for name in ('ot-thermostat', 'ot-hold', 'wifi-recover')}  # name spaces that ours writes: name for ours, name in the area
OWN_SPACES = {OWN_AREA + name: name for name in ('ot3', 'ot3-update')}
NO_FREE_PAGES, NEW_VERSION = 0x110D, 0x1110  # errors of ESP-IDF
OTHER_TEXT = {b'heat': b'off', b'off': b'heat', b'water': b'off'}
ONE_HOUR_MS = 3600000
AT_THE_START_MS = 1000
HEATING_ON, PARITY = 0x100, 0x80000000  # bits of an OpenTherm word
SKIPPED = 77  # exit code: nothing was checked; 0 only after a complete run without a difference
LEARNED = ('learnM0', 'learnTflow', 'learnOpv', 'learnDemandH', 'learnFad', 'capUnsup', 'capQuar', 'capKey')


def content_of(kind, value):
    if kind == 'str':
        return value.encode()
    if kind == 'float':
        return struct.pack('<f', value)
    return int(value).to_bytes(4 if kind == 'i32' else 1, 'little', signed=kind == 'i32')


def close(kind, one, other):
    """The same, or floats that differ only in the last digits: the original reads 12.345 as 12.345001."""
    if kind != 'float':
        return one == other
    a, b = (struct.unpack('<f', x)[0] for x in (one, other))
    return abs(a - b) <= 2e-7 * abs(b)


def readable(kind, content):
    if content is None:
        return 'nothing'
    if kind == 'float' and len(content) == 4:
        return f'{struct.unpack("<f", content)[0]:.7g}'
    if kind == 'str':
        return repr(content.decode('latin1')) if len(content) < 40 else f'{len(content)} characters'
    return str(int.from_bytes(content, 'little', signed=kind == 'i32'))


def room_value(use):
    """The built-in sensor's value with its offset, steps of 0.05 K in a signed byte. The other sources have no value here."""
    return ROOM + int.from_bytes(use['IntSensOffs'], 'little', signed=True) * 0.05 if use['tempSource'] == bytes(4) else None


def before_room_value(words):
    """Until when no value of the room had been sent, in ms."""
    return min((time for time, word in words if word >> 16 & 255 == ROOM_VALUE and word & 0xFFFF), default=0)


class Report:
    def __init__(self):
        self.findings = 0

    def say(self, text):
        print(text, flush=True)

    def finding(self, text):
        self.findings += 1
        print('  ! ' + text, flush=True)

    def end(self):
        """The number of findings, and the exit code."""
        self.say(f'{self.findings} differences')
        return 1 if self.findings else 0

    def compare_storage(self, before, after, wanted=()):
        """Names everything that is not the same, byte by byte. `wanted`: keys that are new."""
        old, new = by_name(read_area(before)[0]), by_name(read_area(after)[0])
        for name in sorted(old.keys() | new.keys()):
            if old.get(name) != new.get(name) and not (name[1] in wanted and name not in old):
                was, now = (f'{e[0]} {e[1].hex()[:40]}' if e else 'missing' for e in (old.get(name), new.get(name)))
                self.finding(f'{name[0]}/{name[1]}: was {was}, now {now}')

    def state_of_area(self, area, name='nvs'):
        entries, problems, use = read_area(area)
        self.say(f'  {name}: {len(entries)} values, {use["used"]} of 630 places used, {use["erased"]} to be cleaned, {use["free"]} free; pages {", ".join(use["pages"])}')
        for problem in problems:
            self.finding(problem)

    def compare_use(self, theirs, ours):
        same = 0
        for key, (kind, content) in theirs.items():
            if ours.get(key) == content:
                same += 1
            else:
                self.finding(f'in use, {key}: original {readable(kind, content)}, ours {readable(kind, ours.get(key))}')
        self.say(f'  settings in use: {same} of {len(theirs)} the same')

    def compare_words(self, theirs, ours, room):
        """Word by word. A word that only one side sends moves all later ones, so the two lists are aligned first. `room`: the room value that ours has to send, None for none."""
        sent = [(time, word & 0xFFFF) for time, word in ours if word >> 16 & 255 == ROOM_VALUE]
        for time, value in sent:
            if room is None or value != round(room * 256):
                self.finding(f'ours sends the room value {value / 256} at {time} ms, measured is {room}')
        if room is not None and not sent:
            self.finding(f'ours never sends the room value, measured is {room}')
        alignment = difflib.SequenceMatcher(None, [word for _, word in theirs], [word for _, word in ours], autojunk=False)
        differing, ahead = 0, 0  # ahead: how many words more the original has sent up to here
        for kind, a, b, c, d in alignment.get_opcodes():
            if kind == 'equal':
                continue
            differing += max(b - a, d - c)
            more, ahead = b - a - (d - c), ahead + b - a - (d - c)
            sides = [', '.join(f'{word:08x} at {time} ms' for time, word in part) or 'nothing' for part in (theirs[a:b], ours[c:d])]
            text = f'original {sides[0]}; ours {sides[1]}'
            if all(word >> 16 & 255 == ROOM_VALUE for _, word in theirs[a:b] + ours[c:d]):
                self.say(f'  as wanted (B03, B13: the room value of the original starts at 0.0), {text}')
            elif before_room_value(theirs) > max((time for time, _ in theirs[a:b] + ours[c:d]), default=0) and only_heating_missing(theirs[a:b], ours[c:d]):
                self.say(f'  as wanted (B03: the original asks for heat before it has read the room), {text}')
            elif b == len(theirs) and d == len(ours) and (a == b or c == d) and (more > 0 > ahead - more or more < 0 < ahead - more) and abs(more) <= abs(ahead - more):
                self.say(f'  end of the time compared, one side is behind by the words above: {text}')
            else:
                self.finding(text)
        self.say(f'  words: original {len(theirs)}, ours {len(ours)}, {differing} differ')


def only_heating_missing(theirs, ours):
    """One status word on each side, the same but for "heating on", which only the original has, and the parity bit."""
    if len(theirs) != 1 or len(ours) != 1:
        return False
    was, now = theirs[0][1], ours[0][1]
    return was >> 16 & 0xFF == STATUS and bool(was & HEATING_ON) and (was ^ now) & ~PARITY == HEATING_ON


def start_original(report, area, changes=(), milliseconds=8000, title='original'):
    """Starts the original on `area`. `changes` are sets of settings that it takes over and saves, one after the other."""
    unit = Original(area, wifi=True)
    unit.temperature = ROOM
    unit.run(8000)
    in_use = unit.raw()
    for change in changes:
        unit.request('/upload-config', 'POST', json.dumps(change).encode())
        unit.run(7000)
        now = unit.raw()
        for key, value in change.items():
            kind, content = now[key]
            if not close(kind, content, content_of(kind, value)):
                report.finding(f'{title} does not take {key} = {str(value)[:30]}: {readable(kind, content)}')
    if unit.now() < milliseconds:
        unit.run(milliseconds - unit.now())
    if unit.ended:
        report.finding(f'{title}: {unit.ended} at {unit.now()} ms')
    if unit.areas != {(1, 2, 'nvs')}:
        report.finding(f'{title} asks for other areas of the flash: {unit.areas}')
    for time, _, line in unit.log:
        if line.startswith('E') and ('PREFS' in line or 'nvs' in line.lower() or 'hold' in line.lower()) and 'NOT_FOUND' not in line:
            report.finding(f'{title} at {time} ms: {line}')
    words = unit.words()
    unit.close()
    return in_use, words


Run = collections.namedtuple('Run', 'use bad words writes entries restarts watch refused areas flash errors never_heated', defaults=((), None, (), None, False))
Change = collections.namedtuple('Change', 'number area at content size')  # of the flash; an erase has no content
Seen = collections.namedtuple('Seen', 'ms who space function key old new')  # a call that writes or erases; content: letter of the type and hex, "-" for none


def name_program(program):
    """First line of every output: which program this result is about. It says so itself (tests/support/commit.cmake)."""
    answer = subprocess.run([program, '--commit'], capture_output=True, text=True, check=False)
    commit = answer.stdout.strip()
    if answer.returncode or not commit:
        sys.exit(f'{program} does not say which commit it was built from')
    print(f'program: {os.path.basename(program)}, commit {commit}; checks: commit {commit_of_checks()}', flush=True)


def commit_of_checks():
    answer = subprocess.run(['git', '-C', HERE, 'describe', '--always', '--abbrev=8', '--dirty', '--exclude=*'], capture_output=True, text=True, check=False)
    return answer.stdout.strip() or 'unknown'


def has_never_heated(names):
    """`names`: (space, key) of the entries in both areas."""
    return not SIGNS_OF_HEATING & {key for _, key in names}


def with_start_values(settings):
    """`settings` {key: (type, content)} of the original, as ours has them when nobody has ever heated."""
    return {**settings, **{key: ('float', content_of('float', value)) for key, value in START_VALUES.items() if key in settings}}


def reason_of(seen, never_heated=False):
    """Why ours may write this into the original's storage although nobody has asked for it. None: it may not."""
    if seen.key == 'mqttIdTopics' and seen.old == '-' and seen.new in ('b00', 'b01') and seen.ms < AT_THE_START_MS:
        return 'first start, as the original does'
    if seen.key.startswith('floorMode') and seen.new == '-' and seen.ms < AT_THE_START_MS:
        return 'entries of older versions, as the original does'
    if seen.key in LEARNED and seen.ms >= ONE_HOUR_MS:
        return 'learned values, once an hour, as the original does'
    if never_heated and seen.key in ('pidKp', 'pidKi') and seen.old == '-' and seen.new == 'x' + content_of('float', START_VALUES[seen.key]).hex():
        return 'start value, nobody has heated yet'
    return None


def check_watch(report, run, title='', allowed=None):
    """Every call of ours that writes or erases in the original's storage without a person: only for a reason that has a name. `allowed`: {key: reason} of this case."""
    reasons, idle = collections.Counter(), set()
    for seen in run.watch:
        if seen.who == 'person' or seen.space.startswith(OWN_AREA):
            continue
        if seen.old == seen.new:
            idle.add(seen.key)  # the library writes nothing then
            continue
        reason = (allowed or {}).get(seen.key) or reason_of(seen, run.never_heated)
        if reason:
            reasons[f'{seen.key} from {seen.old[:24]} to {seen.new[:24]} at {seen.ms} ms ({reason})'] += 1
        else:
            report.finding(f'{title}nobody has asked, ours writes {seen.space}/{seen.key} at {seen.ms} ms: {seen.old[:24]} becomes {seen.new[:24]} ({seen.function})')
    return (', '.join(f'{count} x {name}' for name, count in reasons.items()) or 'nothing') + (f'; asked for without a change: {", ".join(sorted(idle))}' if idle else '')


def run_ours(program, folder, entries, seconds, changes=None, own_area_works=True, clock=None, boiler=None, installed=False, areas=None):
    """Runs our program on `entries` {(space, key): (type, content)}; our own area is in the name spaces "nvs1/...". `changes` {key: content} are saved at the end.

    Without `clock` (Unix time at the start) the clock is not set. `boiler` {data ID: value} are answers of the boiler. `installed`: another version has just installed this one. The Run: settings in use, keys of stored values that it does not take, words, writes [(space, function, key, value)], entries at the end, restarts, `watch`: every call that writes or erases.

    `areas` {'nvs': bytes, 'nvs1': bytes} instead of `entries`: the storage library of the house build works on these bytes, so a full area refuses what it refuses on the unit. The Run has then also:
    `refused` (settings of `changes` that were not saved), `areas` (bytes at the end), `flash` (every Change of it), `errors` {area: error of its start}."""
    files = [os.path.join(folder, name) for name in ('ours-in.txt', 'ours-out.txt', 'ours-changes.txt')]
    with open(files[0], 'w', encoding='latin1') as file:
        file.writelines(f'{space}\t{key}\t{LETTER[kind]}\t{content.hex()}\n' for (space, key), (kind, content) in entries.items())
        for name, content in (areas or {}).items():
            with open(os.path.join(folder, f'ours-{name}.bin'), 'wb') as real:
                real.write(content)
            file.write(f'area\t{name}\t{real.name}\n')
        if not own_area_works:
            file.write('!\n')
        if clock is not None:
            file.write(f'clock\t{clock}\n')
        if installed:
            file.write('installed\n')
        file.writelines(f'boiler\t{number}\t{value}\n' for number, value in (boiler or {}).items())
    if changes is not None:
        with open(files[2], 'w', encoding='latin1') as file:
            file.writelines(f'{key}\t{content.hex()}\n' for key, content in changes.items())
    subprocess.run([program, files[0], files[1], str(seconds), str(ROOM)] + ([files[2]] if changes is not None else []), check=True)
    names = [*entries, *((entry.space, entry.key) for area in (areas or {}).values() for entry in read_area(area)[0])]
    result, waiting = Run({}, [], [], [], {}, [], [], [], {}, [], {}, has_never_heated(names)), []
    with open(files[1], encoding='latin1') as file:
        for line in file:
            kind, *fields = line.rstrip('\n').split('\t')
            if kind == 'use':
                result.use[fields[0]] = bytes.fromhex(fields[1])
            elif kind == 'bad':
                result.bad.append(fields[0])
            elif kind == 'watch':
                result.watch.append(Seen(int(fields[0]), *fields[1:]))
            elif kind == 'refused':
                result.refused.append(fields[0])
            elif kind == 'start':
                result.errors[fields[0]] = int(fields[1])
            elif kind == 'bytes':
                result.areas[fields[0]] = bytes.fromhex(fields[1])
            elif kind == 'flash':
                number, area, at, content, *size = fields
                content = b'' if size else bytes.fromhex(content)
                result.flash.append(Change(int(number), area, int(at), content, int(size[0]) if size else len(content)))
            elif kind == 'entry':
                result.entries[fields[0], fields[1]] = (NAME_OF[fields[2]], bytes.fromhex(fields[3]))
            else:
                text = re.search(r'"call": "nvs_set_str", "key": "([^"]*)", "value": "(.*)"}$', fields[0])  # quotes in a text are not escaped in the trace
                call = {'call': 'nvs_set_str', 'key': text[1], 'value': text[2]} if text else json.loads(fields[0])
                if call['call'] == 'uart_write_bytes':
                    frame = bytes.fromhex(call['data']) if isinstance(call['data'], str) else b''
                    if frame[:3] == b'\xa0\x00\x04':
                        result.words.append((call['t'], int.from_bytes(bytes(frame[i] << 4 | frame[i + 1] for i in range(3, 11, 2)), 'little')))
                elif call['call'] == 'nvs_commit':  # the only call that names the name space: it comes right after each write
                    result.writes.extend((call['namespace'], *write) for write in waiting)
                    waiting.clear()
                elif 'key' in call:
                    waiting.append((call['call'], call['key'], call.get('value')))
                elif call['call'] in ('esp_restart', 'nvs_flash_erase'):
                    result.restarts.append((call['t'], call['call']))
    return result


def start_own_area(library, area):
    """What own_area::start() of ours does with the bytes of `nvs1`. Returns the error of the storage library, 0 if ours can use the area now."""
    result = library.boot(area, 'ot3')
    if result[0] in (NO_FREE_PAGES, NEW_VERSION):
        result = library.boot(b'\xff' * NVS_SIZE, 'ot3')
    return result[0] or result[1]


def apply(library, area, writes, spaces):
    """Lets the storage library do those of `writes` that belong to `spaces` {name for ours: name in the area}. Returns the area and the errors."""
    errors = []
    if library.boot(area, next(iter(spaces.values()))) != (0, 0):
        return area, ['the storage does not open']
    for space, call, key, value in writes:
        if space in spaces:
            library.open(spaces[space])
            error = library.set_entry(key, call, value)
            if error:
                errors.append(f'{space}/{key}: error {error:#x}')
    return bytes(library.flash), errors


def start_ours(report, program, folder, areas, seconds, changes=None):
    """Starts ours on `areas` [nvs, nvs1], which get what it writes. Optionally lets it save `changes`: {key: content}. Returns the Run."""
    entries = {}
    for area, prefix in zip(areas, ('', OWN_AREA)):
        for entry in read_area(area)[0]:
            entries[prefix + entry.space, entry.key] = (entry.kind, entry.content)
    run = run_ours(program, folder, entries, seconds, changes)
    for time, what in run.restarts:
        report.finding(f'ours: {what} at {time} ms')
    report.say(f'  written by ours without a person into the storage of the original: {check_watch(report, run)}')
    library = Library()
    stored = {}
    for area, prefix, spaces in zip(areas, ('', OWN_AREA), (SPACES, OWN_SPACES)):
        area[:], errors = apply(library, area, run.writes, spaces)
        for error in errors:
            report.finding(f'ours cannot save {error}')
        stored.update({(prefix + space, key): value for (space, key), value in by_name(read_area(area)[0]).items()})
    if unknown := {space for space, *_ in run.writes} - SPACES.keys() - OWN_SPACES.keys():
        report.finding(f'ours writes to other name spaces: {unknown}')
    for name, value in run.entries.items():
        if stored.get(name) != value:
            report.finding(f'{name[0]}/{name[1]}: not in the flash as ours has it')
    return run


def other_value(key, kind, content):
    """A different value of the same type."""
    if key in NEVER_CHANGED:
        return content
    if key == 'RoomSpStep':  # the target is rounded to it
        return struct.pack('<f', 0.1 if content == struct.pack('<f', 0.5) else 0.5)
    if key == 'schedule':
        return SHORT_WEEK.encode() if content == b'{}' else b'{}'
    if key == 'webAuthHash':  # one that can be used: ours stores "on" only with it (B190)
        return (b'0123456789abcdef' if content[:1] != b'0' else b'fedcba9876543210') * 6
    if content in OTHER_TEXT:
        return OTHER_TEXT[content]
    if kind == 'bool':
        return bytes([content[0] ^ 1])
    if kind == 'str':
        return content[:-1] if content else b'x'
    if kind == 'float':
        return struct.pack('<f', struct.unpack('<f', content)[0] + 0.5)
    return bytes([content[0] ^ 1]) + content[1:]


def as_json(kind, content):
    if kind == 'str':
        return content.decode()
    if kind == 'float':
        return struct.unpack('<f', content)[0]
    return bool(content[0]) if kind == 'bool' else int.from_bytes(content, 'little', signed=kind == 'i32')


def saved_twice(settings):
    """Uploads that change every setting and put it back. The learned curve goes alone: a new flowAtDesign clears it. The web password stays off: with it the
    page refuses the next upload."""
    alone = {'learnFad': settings['learnFad']}
    rest = {key: value for key, value in settings.items() if key not in ('learnFad', 'webAuthEn')}
    changed = [{key: as_json(kind, other_value(key, kind, content)) for key, (kind, content) in part.items()} for part in (rest, alone)]
    return changed + [{key: as_json(*value) for key, value in part.items()} for part in (rest, alone)]


def check(report, name, program, folder):
    area, own_area = bytearray(b'\xff' * NVS_SIZE), bytearray(b'\xff' * NVS_SIZE)
    areas = area, own_area
    seconds = SECONDS.get(name, 60)

    def keep(step):
        with open(os.path.join(folder, f'{name}-{step}.bin'), 'wb') as file:
            file.write(area + own_area)
        report.state_of_area(area)
        if own_area.strip(b'\xff'):
            report.state_of_area(own_area, 'nvs1')

    report.say(f'{name}: 1. the original writes its storage')
    start_original(report, area, STORAGES[name])
    keep('1-original')

    report.say(f'{name}: 2. in: both start on it, {seconds} s, room {ROOM}')
    before, twin = bytes(area), bytearray(area)
    run = start_ours(report, program, folder, areas, seconds)
    ours = run.use
    report.say(f'  written by ours in this time: {", ".join(space + "/" + key for space, _, key, _ in run.writes) or "nothing"}')
    report.compare_storage(before, area, START_VALUES if run.never_heated else ())
    keep('2-ours')
    theirs, their_words = start_original(report, twin, milliseconds=seconds * 1000)
    report.compare_use(with_start_values(theirs) if run.never_heated else theirs, ours)
    report.say(f'  only in ours: {", ".join(key for key in ours if key not in theirs)}')
    for key, value in {**OWN_AT_FIRST, **({'pidFloor': ('float', START_VALUES['pidFloor'])} if run.never_heated else {})}.items():
        if ours.get(key) != content_of(*value):
            report.finding(f'moved in, {key}: {value[1]} expected, {ours.get(key, b"").hex() or "nothing"} found')
    report.compare_words(*([word for word in words if word[0] < seconds * 1000] for words in (their_words, run.words)), room_value(ours))
    report.say('  the original in the same time:')
    report.compare_storage(before, twin)

    report.say(f'{name}: 3. ours saves every setting: changed, and back again')
    changed = {key: other_value(key, kind, content) for key, (kind, content) in theirs.items()}
    own = {key: content_of(*value) for key, value in OWN.items()}
    if own.keys() != ours.keys() - theirs.keys():
        report.finding(f'the table OWN does not fit our settings: {", ".join(sorted(own.keys() ^ (ours.keys() - theirs.keys())))}')
    known = by_name(read_area(area)[0]).keys() | {('ot-thermostat', key) for key in theirs}
    start_ours(report, program, folder, areas, 8, {**changed, **own})
    report.state_of_area(area)
    start_ours(report, program, folder, areas, 8, {key: content for key, (_, content) in theirs.items()})
    keep('3-ours')
    for space, key in by_name(read_area(area)[0]).keys() - known:
        report.finding(f'ours has written {space}/{key} into the area of the original')

    report.say(f'{name}: 4. back: the original on it, saves every setting twice')
    in_use, _ = start_original(report, area, saved_twice(theirs))
    for key, value in theirs.items():
        if in_use[key] != value:
            report.finding(f'back, {key}: {readable(*value)} has become {readable(*in_use[key])}')
    report.say(f'  settings in use: {sum(in_use[key] == value for key, value in theirs.items())} of {len(theirs)} as before')
    keep('4-original')

    report.say(f'{name}: 5. ours again')
    again = start_ours(report, program, folder, areas, 8).use
    for key, content in {**ours, **{key: content for key, (_, content) in theirs.items()}, **own}.items():  # step 3 has saved those of the original
        if again.get(key) != content:
            report.finding(f'round trip, {key}: {content.hex()[:40]} has become {again.get(key, b"").hex()[:40]}')
    keep('5-ours')


def visit(report, path):
    """The original starts on the storage in a file with the whole flash (8 MB), saves every setting changed and back again, and the file gets the result."""
    with open(path, 'rb') as file:
        flash = bytearray(file.read())
    if len(flash) != FLASH_SIZE:
        sys.exit(f'{path} does not have 8 MB')
    area = flash[PLACES['nvs']]
    report.say(f'{path}: the original on its storage')
    report.state_of_area(area)
    before = bytes(area)
    in_use, _ = start_original(report, area)
    report.compare_storage(before, area)
    start_original(report, area, saved_twice(in_use))
    after, _ = start_original(report, area)
    for key, value in in_use.items():
        if after[key] != value:
            report.finding(f'{key}: {readable(*value)} has become {readable(*after[key])}')
    report.state_of_area(area)
    flash[PLACES['nvs']] = area
    with open(path, 'wb') as file:
        file.write(flash)


def crowded(report, folder, name, every_entry):
    """The original alone, with the radio's entries at their real sizes and every setting used: does it still save everything?
    What it loses is its own limit and no difference to ours, so it is said and not counted."""
    library = Library()
    if library.boot(b'\xff' * NVS_SIZE) != (0, 0):
        report.finding('the empty storage does not open')
    library.set_entry('mqttIdTopics', 'nvs_set_u8', 1)
    library.open('ot-hold')
    for key, call, value in (('mode', 'nvs_set_u8', 0), ('temp', 'nvs_set_blob', '0000b841'), ('revert', 'nvs_set_blob', '0000a841'), ('pend', 'nvs_set_u32', 0)):
        library.set_entry(key, call, value)
    library.add_radio(every_entry)
    area = bytes(library.flash)
    report.state_of_area(area)
    unit = Pages()

    def session(title, *requests):
        """One start, requests to the web page with a save after each, and the next start: which settings are not as they were?"""
        nonlocal area
        report.say(f'{name}: {title}')
        unit.load_from(area)
        for address, body in requests:
            status, _, answer = unit.http('POST', address, body)
            unit.save()
            report.say(f'  {address}: {status} {answer}')
            failed = unit.errors()
            if failed:
                report.say(f'  the original cannot save {len(failed)}, first: {failed[0]}')
        wanted = unit.vals()
        area = bytes(unit.flash)
        report.state_of_area(area)
        found = unit.load_from(area)
        gone = [key for key, value in wanted.items() if found[key] != value]
        report.say(f'  after a restart {len(gone)} of {len(wanted)} settings are not as they were in use')
        if gone:
            report.say('  the original has lost ' + ', '.join(gone))

    session('every setting used, 24 schedule points a day', ('/upload-config', FULL))
    session('nothing done')
    session('another schedule of the same length', ('/save-schedule', {'skd': FULL_WEEK.replace('18.5', '17.5')}))
    session('one other setting', ('/save-config', {'chMin': 41.0}))
    session('several other settings', ('/save-config', {'chMax': 58.0, 'pidKp': 21.0, 'mqttAddress': '192.0.2.99', 'dispActBrightness': 99}))
    session('a short schedule', ('/save-schedule', {'skd': SHORT_WEEK}))
    session('every setting once more', ('/upload-config', {**FULL, 'schedule': SHORT_WEEK}))
    session('config reset', ('/reset-config', {}))
    session('one setting after the reset', ('/save-config', {'chMin': 41.0}))
    with open(os.path.join(folder, f'{name}.bin'), 'wb') as file:
        file.write(area)


def skip_without(program):
    for needed in (program, FW):
        if not os.path.exists(needed):
            print(f'skipped: {os.path.normpath(needed)} is not there')
            sys.exit(SKIPPED)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    program, folder = sys.argv[1:3]
    skip_without(program)
    name_program(program)
    os.makedirs(folder, exist_ok=True)
    report = Report()
    for name in sys.argv[3:] or [*STORAGES, 'crowded', 'overcrowded']:
        if name in ('crowded', 'overcrowded'):
            crowded(report, folder, name, every_entry=name == 'overcrowded')
        elif name not in STORAGES:
            visit(report, name)
        else:
            check(report, name, program, folder)
    sys.exit(report.end())


if __name__ == '__main__':
    main()
