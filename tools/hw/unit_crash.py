#!/usr/bin/env python3
"""The original's whole image crashes on purpose in its control pass, start after start: what the boiler hears and what is written to the flash (B177, to compare the reduced start with).

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/hw/unit_crash.py OUT task|pass [--after-ms 30000] [--starts 9] [--seconds 1500] [--count]

`task`: the crash comes at the first run of the function that holds the control pass; `pass`: at the first control pass with a room temperature; --after-ms: the first one after so
many ms of a start. Mode heat, PID, room 17 degrees, target 21, the boiler of tests/device/emulator_boiler.py, made-up settings, no network. Writes OUT.events, OUT.words and a line for each start.
Times in ms are ticks of the start, times in s come from the emulator's own clock. A busy computer makes both longer. The emulator writes to its flash and its console without waiting.
--count: the emulator's clock counts instructions, 4 ns each, so a busy computer and the debugger do not change the ticks.
"""
import argparse
import collections
import json
import os
import subprocess
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
TESTS = os.path.realpath(os.path.join(HERE, '../../tests/device'))
sys.path[:0] = [HERE, TESTS]
import unit_start
from emulator_boiler import START, WORD, word_in
from moving import TYPICAL, skip_without
from moving_cases import original_storage
from moving_original import Pages
from nvs_area import PLACES

SETTINGS = {**TYPICAL, 'chMode': 'heat', 'HeatingAlgo': 0, 'roomSp': 21.0, 'scheduleEn': False, 'IntSensOffs': 0}
AREAS = {'boot loader and table': 0x9000, 'nvs': 0xE000, 'otadata': 0x10000, 'programs': 0x7B0000, 'nvs1': 0x7F0000, 'crash report': 0x800000}  # name and end
HEATING = 0x100  # bit of the status word
STATUS, FLOW_SETPOINT = 0, 1  # OpenTherm messages about heating


def area_of(address):
    return next(name for name, end in AREAS.items() if address < end)


def words_of(events):
    """The OpenTherm words among these events, as (event, word)."""
    for event in events:
        frame = bytes.fromhex(event['data']) if event['event'] == 'uart' else b''
        frame = frame[max(frame.rfind(START), 0):]
        if len(frame) > 11 and frame[2] == WORD:
            yield event, word_in(frame)


def flash_use(events):
    use = collections.Counter()
    for event in events:
        if event['event'] in ('write', 'erase'):
            use[area_of(event['at']), event['event'], 'times'] += 1
            use[area_of(event['at']), event['event'], 'bytes'] += event['size']
    kinds = sorted({key[:2] for key in use})
    return '; '.join(f'{area}: {use[area, kind, "times"]} x {kind}, {use[area, kind, "bytes"]} bytes' for area, kind in kinds) or 'nothing'


def one_start(number, events, following):
    crash = next((event for event in events if event['event'] in ('crash', 'panic')), None)
    words = list(words_of(events))
    status = [(event, word) for event, word in words if word >> 16 & 0xFF == STATUS]
    asked = [event for event, word in status if word & HEATING]
    about_heating = [(event, word) for event, word in words if word >> 16 & 0xFF in (STATUS, FLOW_SETPOINT)]
    line = f'start {number}: {len(words)} words'
    if words:
        line += f' from {words[0][0]["tick"]} to {words[-1][0]["tick"]} ms, the last {words[-1][1]:08x}'
    if status:
        line += f'; last status word {status[-1][1]:08x} at {status[-1][0]["tick"]} ms: heating {"asked for" if status[-1][1] & HEATING else "not asked for"}'
    if about_heating:
        line += '; first words about heating: ' + ', '.join(f'{word:08x} at {event["tick"]} ms' for event, word in about_heating[:4])
    if asked:
        line += f'; "heating on" from the word at {asked[0]["tick"]} ms, to the last word {words[-1][0]["chip_s"] - asked[0]["chip_s"]:.1f} s'
    hang = next((event for event in events if event['event'] == 'hang'), None)
    if hang:
        line += f'; HANGS at {hang["tick"]} ms, cores: {hang["cores"]}; switched off and on'
    if not crash:
        return line + '; no crash'
    if crash['event'] == 'panic':
        line += f'; NOT PLANNED: {crash["kind"]} on core {crash["core"]}, cause {crash["cause"]}, address {crash["address"]}, pc {crash["pc"]}, called from {crash["called_from"]}'
    line += f'; crash at {crash["tick"]} ms; heating asked for during {(crash["tick"] - asked[0]["tick"]) / 1000 if asked else 0:.1f} s'
    begin = next((event for event in following if event['event'] == 'start'), None)
    first = next(words_of(following), None)
    if begin:
        line += f'; crash to the next start of the program {begin["chip_s"] - crash["chip_s"]:.1f} s'
    if first:
        line += f', to its first word {first[0]["chip_s"] - crash["chip_s"]:.1f} s (at {first[0]["tick"]} ms)'
        if words:
            line += f'; line silent for {first[0]["chip_s"] - words[-1][0]["chip_s"]:.1f} s'
            heating = next((event for event, word in words_of(following) if word >> 16 & 0xFF in (STATUS, FLOW_SETPOINT)), None)
            on = next((event for event, word in words_of(following) if word >> 16 & 0xFF == STATUS and word & HEATING), None)
            for what, event in (('first word about heating', heating), ('"heating on"', on)):
                line += f', to the {what} {event["chip_s"] - words[-1][0]["chip_s"]:.1f} s' if event else f', no {what} after it'
    mine = events.index(crash)
    return line + f'\n  flash before the crash: {flash_use(events[:mine])}\n  flash from the crash on: {flash_use(events[mine:])}'


def seconds_on(status, last):
    """Sum of the stretches with "heating on": from a status word that says so to the next status word, the last one to the last word before the crash. `status`: (time, on)."""
    ends = [time for time, _ in status[1:]] + [last]
    return sum(end - time for (time, on), end in zip(status, ends) if on)


def table(starts):
    """Smallest, middle and largest value of the starts that began with a crash and have another one after them."""
    figures = collections.defaultdict(list)
    for number in sorted(starts):
        events, following = starts[number], starts.get(number + 1, [])
        crash = next((event for event in events if event['event'] == 'crash'), None)
        words, after = list(words_of(events)), list(words_of(following))
        before = {event['event'] for event in starts.get(number - 1, [])}
        if 'crash' not in before or 'hang' in before or not crash or not after or any(event['event'] == 'panic' and event['chip_s'] < crash['chip_s'] for event in events):
            continue
        begin = events[0]['chip_s']
        figures['words in a start'].append(len(words))
        figures['start to start, s'].append(following[0]['chip_s'] - begin)
        status = [(event['chip_s'], bool(word & HEATING)) for event, word in words if word >> 16 & 0xFF == STATUS]
        on = [time for time, heating in status if heating]
        if status:
            figures['"heating on", sum of the stretches, s'].append(seconds_on(status, words[-1][0]['chip_s']))
            figures['status words "off" after the first "on"'].append(sum(not heating for time, heating in status if on and time > on[0]))
        flow = next((event['chip_s'] - begin for event, word in words if word >> 16 & 0xFF == FLOW_SETPOINT), None)
        if flow is not None:
            figures['first flow setpoint after the start, s'].append(flow)
            figures['... its value, degrees'].append(next((word & 0xFFFF) / 256 for _, word in words if word >> 16 & 0xFF == FLOW_SETPOINT))
        if on:
            figures['first "heating on" to the crash, s'].append(crash['chip_s'] - on[0])
        if status:
            figures['first status word after the start, s'].append(status[0][0] - begin)
            figures['... and it says (1 = heating on)'].append(int(status[0][1]))
        room = next((event['chip_s'] - begin for event in events if event['event'] == 'room value'), None)
        if room is not None:
            figures['first room value read after the start, s'].append(room)
        if words:
            last, next_status = words[-1][0]['chip_s'], [event['chip_s'] for event, word in after if word >> 16 & 0xFF == STATUS]
            figures['silence to the first word, s'].append(after[0][0]['chip_s'] - last)
            if next_status:
                figures['silence to the first status word, s'].append(next_status[0] - last)
    for name, values in figures.items():
        values.sort()
        print(f'{name}: {values[0]:.2f}, {(values[(len(values) - 1) // 2] + values[len(values) // 2]) / 2:.2f}, {values[-1]:.2f} ({len(values)} starts)')


def report(path):
    starts = collections.defaultdict(list)
    with open(path, encoding='utf-8') as file:
        for event in map(json.loads, file):
            starts[event['start']].append(event)
    print('smallest, middle, largest:')
    table(starts)
    begins = [next(event['chip_s'] for event in events if event['event'] == 'start') for number, events in sorted(starts.items()) if number]
    for number, events in sorted(starts.items()):
        if number and number + 1 in starts:
            print(one_start(number, events, starts[number + 1]))
    print('from start to start:', ', '.join(f'{after - before:.1f}' for before, after in zip(begins, begins[1:])), 's')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('out')
    parser.add_argument('place', choices=('task', 'pass'))
    parser.add_argument('--after-ms', default='0')
    parser.add_argument('--starts', default='9')
    parser.add_argument('--seconds', default='1500')
    parser.add_argument('--count', action='store_true')
    wanted = parser.parse_args()
    root = unit_start.project()
    skip_without(os.path.join(root, 'reference/firmware/3.0.0-stock.bin'))
    flash = unit_start.make_flash(root, 'original', None, False)
    flash[PLACES['nvs']] = original_storage(Pages(), SETTINGS)
    before = bytes(flash)
    with open(wanted.out + '.flash', 'wb') as file:
        file.write(flash)
    line = wanted.out + '.uart'
    if os.path.exists(line):
        os.remove(line)
    with subprocess.Popen([sys.executable, '-I', os.path.join(TESTS, 'emulator_boiler.py'), line, wanted.out + '.words'], stderr=subprocess.DEVNULL) as boiler:
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'unit_start.py'), 'original', wanted.out, '--keep', '--seconds', wanted.seconds,
                        '--gdb', os.path.join(HERE, 'unit_crash_script.py'), '--', '-serial', f'unix:{line},server=on,wait=off', *(('-icount', 'shift=2') if wanted.count else ())], check=False,
                       env={**os.environ, 'CRASH_AT': wanted.place, 'AFTER_MS': wanted.after_ms, 'STARTS': wanted.starts, 'DEVICE_TESTS': TESTS})
        boiler.terminate()
    with open(wanted.out + '.flash', 'rb') as file:
        after = file.read()
    print(f'original 3.0.0, crash at the first "{wanted.place}" after {wanted.after_ms} ms of every start')
    report(wanted.out + '.events')
    changed = collections.Counter(area_of(at) for at in range(0, len(before), 4096) if before[at:at + 4096] != after[at:at + 4096])
    print('sectors that differ at the end:', ', '.join(f'{name} {count}' for name, count in changed.items()) or 'none')


if __name__ == '__main__':
    main()
