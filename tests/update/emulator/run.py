"""The update in the emulator: real program, real bootloader, simulated flash in a file. Usage: run.py [kills N] [bits N] [row N] [conducts] [case names], or
with FROM-TO in place of N for a part of kills or bits, so that several can run beside each other. The number of a cut or a bit is the seed of its place.
row N: so many updates in a row, each installed by the one before. Or
run.py backup FILE: the first installation on a copy of a real unit's whole flash, 8 MB as `esptool read-flash` gives it.
With --keep, a case that passes keeps its folder in build/update_runs too; flash.bin in it is the whole flash at its end.
OT3_BOOTLOADER=FILE: with this bootloader instead of ours.
Build first (build.sh). Start it through tools/run/heavy.sh; it uses OT3_JOBS emulators at once. A case that fails keeps its folder in build/update_runs."""
import concurrent.futures
import os
import pathlib
import random
import shutil
import sys
import time

from unit import (BUILT, FLASH_BYTES, NEW, ON_TRIAL, OTADATA, OWN_AREA, OWN_AREA_BYTES, SLOTS, TOP, VALID, Unit, is_start_unwatched, program,
                  slot_that_starts, starts_in)

RUNS = TOP / 'build/update_runs'
KEEPS = '--keep' in sys.argv
CRASHES = []    # cases in which the emulator itself has crashed
CONFIRMED, RETURNED = '1', '2'
CRASH, STM32, WIFI, USER = '1', '2', '3', '7'
# Only limits for waiting: a busy computer needs many times the 3 s of a start. What is reached earlier goes on at once.
START_S = 120    # until the program has an address
TRIAL_S = 240    # 60 s of trial


def need(condition, text):
    if not condition:
        raise AssertionError(text)


def started(unit, version):
    need(unit.wait(lambda: unit.starts()[-1:] == [version] and unit.said()[-1] == 'CONNECTED', START_S),
         f'{version} did not start: {unit.said()}')


def installed(unit, version):
    unit.power_on()
    started(unit, '1.0.0')
    answer = unit.install(version)
    need(answer == f'ok {version}\n', f'upload: {answer!r}')


def ended(unit, outcome, reason, seconds):
    """Waits until the record of the update tells of its end."""
    end = f':{outcome}:{reason}'
    need(unit.wait(lambda: unit.state().get('last', '').endswith(end), seconds), f'expected {end}, got {unit.state()}')


def good_version(unit):
    installed(unit, '1.1.0')
    started(unit, '1.1.0')
    need(unit.state()['trial'] != '0', 'not on trial')
    need(unit.install('1.2.0').startswith('trial '), 'an upload during the trial')
    ended(unit, CONFIRMED, '0', TRIAL_S)
    unit.cut_power()
    unit.power_on()
    started(unit, '1.1.0')
    state = unit.state()
    need((state['trial'], state['previous']) == ('0', '1.0.0'), state)
    need(unit.ask('BACK') == 'ok 1.0.0\n', 'the way back')
    started(unit, '1.0.0')
    ended(unit, CONFIRMED, '0', TRIAL_S)


def returns(conduct, reason, seconds):
    def case(unit):
        installed(unit, '1.1.0' + conduct)
        need(unit.wait(lambda: unit.starts()[-2:] == ['1.1.0' + conduct, '1.0.0'], seconds), f'did not return: {unit.said()}')
        ended(unit, RETURNED, reason, START_S)
        need(unit.state()['previous'] == '', 'a version that failed is offered')
        need(unit.install('1.2.0') == 'ok 1.2.0\n', 'the next upload')
        started(unit, '1.2.0')
    return case


def watchdog(unit):
    """The same hang as in the case `hang`, where only the trial finds it, now with the watchdog of the chip."""
    unit.has_watchdog = True
    returns('-hang', CRASH, 300)(unit)


def restart_during_trial(unit):
    installed(unit, '1.1.0')
    started(unit, '1.1.0')
    unit.ask('RESTART')
    started(unit, '1.0.0')
    ended(unit, RETURNED, USER, START_S)


def power_cut_during_trial(unit):
    """A bootloader that knows trials goes back after the first cut; without one, the program does it after its third start."""
    installed(unit, '1.1.0')
    started(unit, '1.1.0')
    is_unwatched = is_start_unwatched(unit.flash())
    for _ in range(2 if is_unwatched else 0):
        unit.cut_power()
        unit.power_on()
        started(unit, '1.1.0')
        need(unit.state()['trial'] != '0', 'not on trial any more')
    unit.cut_power()
    unit.power_on()
    started(unit, '1.0.0')
    ended(unit, RETURNED, CRASH, START_S)
    return f'bootloader {"without" if is_unwatched else "with"} trials'


def refused_files(unit):
    unit.power_on()
    started(unit, '1.0.0')
    good = program('1.1.0')
    changed = bytearray(good)
    changed[len(good) // 2] ^= 1
    for file, code in ((changed, 'damaged '), (good[:-1], 'cut '), (b'PK\3\4' + good, 'packed ')):
        answer = unit.ask(f'PUT {len(file)}', bytes(file))
        need(answer.startswith(code) or answer == '', f'{code}: {answer!r}')    # '' if the connection was cut before the answer came
        need(unit.wait(lambda: unit.state()['progress'].endswith(':' + code.strip()), START_S), unit.state())
    need(unit.starts() == ['1.0.0'], 'a restart')


def wait_for_a_moment(number, chance, upload, unit, slowness):
    """A fifth of the cuts each: while the file comes, while the slot is written, from the restart until the new version is on trial, in the trial, around
    its end."""
    place = number % 5
    if place == 1:
        upload.result()
    elif place == 2:
        unit.wait(lambda: 'RESTART' in unit.said(), START_S)
    elif place > 2:
        unit.wait(lambda: unit.starts()[-1:] == ['1.1.0'], START_S)
        time.sleep(chance.uniform(*((0, 57) if place == 3 else (57, 65))))    # by the clock of the program, which confirms after 60 s
        return
    time.sleep(chance.uniform(0, (1.5, 4, 4)[place]) * slowness)


def is_confirmed(flash):
    return max(entry for entry in starts_in(flash) if entry)[1] == VALID


def killed(number):
    """The power fails at any moment of an update, from the first byte until the trial of the new version is over."""
    def case(unit):
        chance = random.Random(number)
        begin = time.monotonic()
        unit.power_on()
        started(unit, '1.0.0')
        slowness = max(1, (time.monotonic() - begin) / 2)    # an idle computer needs 2 s for it
        with concurrent.futures.ThreadPoolExecutor(1) as browser:
            upload = browser.submit(unit.install, '1.1.0')
            wait_for_a_moment(number, chance, upload, unit, slowness)
            seen = unit.starts()
            unit.cut_power()
            was_accepted = upload.result().startswith('ok')
        has_run = seen[-1] == '1.1.0'
        is_unwatched = has_run and is_start_unwatched(unit.flash())
        has_passed = has_run and is_confirmed(unit.flash())
        unit.power_on()
        need(unit.wait(lambda: bool(unit.starts()), START_S), 'nothing starts')
        first = unit.starts()[0]
        started(unit, first)
        # Without a bootloader that knows trials, the version goes on with its trial after a cut.
        if is_unwatched or has_passed:
            allowed = {'1.1.0'}
        else:
            allowed = {'1.0.0'} if has_run or not was_accepted else {'1.0.0', '1.1.0'}
        need(first in allowed, f'{first} runs, allowed: {allowed}')
        state = unit.state()
        is_on_trial = state['trial'] != '0'
        need(is_on_trial == (first == '1.1.0' and not has_passed), f'trial: {state}')
        if not is_on_trial:
            need(unit.install('1.2.0') == 'ok 1.2.0\n', 'the next upload')
            started(unit, '1.2.0')
        return f'{first} after {"the trial" if has_passed else "the new start" if has_run else "the check" if was_accepted else "the transfer"}'
    return case


def changed_bit(number):
    """With two good versions in the flash, one bit anywhere in the running one or in the list of starts turns over."""
    def case(unit):
        chance = random.Random(number)
        installed(unit, '1.1.0')
        started(unit, '1.1.0')
        ended(unit, CONFIRMED, '0', TRIAL_S)
        unit.cut_power()
        in_list = number % 2 == 0
        at = OTADATA + 4096 * chance.randrange(2) + chance.randrange(32) if in_list else SLOTS[1] + chance.randrange(len(program('1.1.0')))
        with unit.flash_file.open('r+b') as flash:
            flash.seek(at)
            byte = flash.read(1)[0]
            flash.seek(at)
            flash.write(bytes([byte ^ 1 << chance.randrange(8)]))
        unit.power_on()
        need(unit.wait(lambda: bool(unit.starts()), START_S), f'nothing starts after a change at {at:#x}')
        first = unit.starts()[0]
        started(unit, first)
        need(in_list or first == '1.0.0', f'{first} runs with a changed bit')
        return f'{first} after a bit in the {"list" if in_list else "program"}'
    return case


def next_update(unit, version):
    before = slot_that_starts(unit.flash())
    answer = unit.install(version)
    need(answer == f'ok {version}\n', f'upload of {version}: {answer!r}')
    started(unit, version)
    need(unit.wait(lambda: unit.state().get('last', '').endswith(f'>{version}:{CONFIRMED}:0'), TRIAL_S, pause=1), f'{version}: {unit.state()}')
    need(slot_that_starts(unit.flash()) != before, f'{version} lies in the slot of the one before')


def memory(unit):
    """Bytes of internal memory, free and in the largest block, and the used pages of the storage area for the record."""
    state, flash = unit.state(), unit.flash()
    pages = sum(flash[at:at + 4] != b'\xff' * 4 for at in range(OWN_AREA, OWN_AREA + OWN_AREA_BYTES, 4096))
    return int(state['free']), int(state['block']), pages


def updates_in_a_row(count):
    """Each version is installed by the one before it, so the slots take turns. Nothing may add up."""
    def case(unit):
        unit.power_on()
        started(unit, '1.0.0')
        found = [memory(unit)]
        for number in range(1, count + 1):
            while True:
                try:
                    next_update(unit, f'2.0.{number}')
                    break
                except AssertionError:
                    if not unit.emulator_has_crashed():
                        raise
                CRASHES.append(f'row at {number}')    # for the unit that is a cut of the power, and then the same update again
                unit.cut_power()
                unit.has_crashed = False
                unit.power_on()
                need(unit.wait(lambda: unit.said()[-1:] == ['CONNECTED'], START_S), 'nothing starts after a crash of the emulator')
            found.append(memory(unit))
            if number == 1 or number % 10 == 0:
                print(f'    {number} updates: free, largest block, pages: {found[-1]}', flush=True)
            need(all(now >= first - 1024 for now, first in zip(found[-1][:2], found[1][:2])), f'memory after 1 update {found[1]}, after {number} {found[-1]}')
        return f'free, largest block, pages before {found[0]}, after 1 {found[1]}, after {count} {found[-1]}'
    return case


def from_backup(conduct, backup):
    """Our program beside the one of a real unit, with the bootloader of that unit: what does it do with a trial, and does it go back?
    The vendor's program does not start in this emulator, so the choice of the bootloader is read from the flash."""
    def case(unit):
        before = slot_that_starts(backup)
        unit.power_on()
        started(unit, '1.0.0' + conduct)
        state = next(entry[1] for entry in starts_in(unit.flash()) if entry and (entry[0] - 1) % 2 != before)
        kind = {ON_TRIAL: 'knows trial starts', NEW: 'knows no trial starts, our counter has to do it'}.get(state, f'state {state}')
        if conduct:
            need(unit.wait(lambda: slot_that_starts(unit.flash()) == before, 900), 'the unit\'s own program is not chosen again')
            return f'bootloader {kind}; after {conduct[1:]} the unit\'s own program is chosen again'
        ended(unit, CONFIRMED, '0', TRIAL_S)
        unit.cut_power()
        unit.power_on()
        started(unit, '1.0.0')
        need(unit.state()['previous'] != '', 'the unit\'s own program is not offered')
        need(unit.ask('BACK').startswith('ok '), 'the way back')
        need(unit.wait(lambda: slot_that_starts(unit.flash()) == before, START_S), 'the unit\'s own program is not chosen')
        return f'bootloader {kind}; ours passes its trial and goes back on request'
    return case


def kinds_of_starts(unit):
    """For each start: 0 with everything, else the seconds until everything is tried again."""
    kinds = []
    for line in unit.said():
        if line.startswith('START '):
            kinds.append(0)
        elif line.startswith('REDUCED '):
            kinds[-1] = round(int(line.split()[1]) / 1000)
    return kinds


def reduced_start(unit):
    """Design decision 68: a part crashes in every start in which it runs, and there is no other version."""
    unit.power_on()
    need(unit.wait(lambda: len(unit.starts()) >= 8, TRIAL_S * 2), f'too few starts: {unit.said()}')
    started(unit, '1.0.0-radio')
    kinds = kinds_of_starts(unit)
    first, later = kinds[5], kinds[7]
    need(kinds == [0, 0, 0, 0, 0, first, 0, later] and 35 <= first <= 40 and 75 <= later <= 80, f'kinds of starts: {kinds}')
    need(unit.install('1.2.0') == 'ok 1.2.0\n', 'an upload in a reduced start')
    started(unit, '1.2.0')
    need(kinds_of_starts(unit)[-1] == 0 and unit.state()['trial'] != '0', 'the new version is reduced')


def run(name, case, version='1.0.0', backup=None):
    """Once more if the emulator itself has crashed; that is counted and printed."""
    for _ in range(3):
        *result, has_crashed = run_once(name, case, version, backup)
        if not has_crashed:
            break
        CRASHES.append(name)
    return result


def run_once(name, case, version, backup):
    folder = RUNS / name
    shutil.rmtree(folder, ignore_errors=True)
    unit = Unit(folder, version, backup)
    begin = time.monotonic()
    fault, note = None, None
    try:
        note = case(unit)
    except Exception as error:    # noqa: BLE001  every kind of failure is a result here
        fault = f'{type(error).__name__}: {error}'
    finally:
        has_crashed = unit.emulator_has_crashed()
        if unit.process and unit.process.poll() is None:
            unit.cut_power()
    if fault is None and not KEEPS:
        shutil.rmtree(folder)
    return name, fault, note, time.monotonic() - begin, has_crashed


CONDUCTS = {
    'good': good_version, 'stop': returns('-stop', CRASH, 120), 'crash': returns('-crash', CRASH, 240), 'hang': returns('-hang', CRASH, 300),
    'silent': returns('-silent', CRASH, 240), 'nostm': returns('-nostm', STM32, 300), 'nonet': returns('-nonet', WIFI, 900),
    'reduced': reduced_start,
    'watchdog': watchdog, 'restart': restart_during_trial, 'cut': power_cut_during_trial, 'refused': refused_files,
}


def play_backup(path):
    """The first installation on a copy of a real unit's flash. Prints no content of it."""
    backup = pathlib.Path(path).read_bytes()
    if len(backup) != FLASH_BYTES:
        sys.exit(f'not a whole flash: {len(backup)} bytes instead of {FLASH_BYTES}')
    results = [run(f'backup{conduct}', from_backup(conduct, backup), '1.0.0' + conduct, backup) for conduct in ('', '-nostm', '-crash')]
    for name, fault, note, seconds in results:
        print(f'{"FAILED" if fault else "ok"}  {name}  {seconds:.0f} s  {fault or note}', flush=True)
    sys.exit(any(fault for _, fault, _, _ in results))


def numbers_in(word):
    """"60" is 0 to 59, "60-200" is 60 to 199; nothing for another word."""
    parts = word.split('-')
    return range(*map(int, parts)) if len(parts) <= 2 and all(part.isdigit() for part in parts) else None


VERSIONS = {'reduced': '1.0.0-radio'}    # that runs at first, if it is not 1.0.0


def main():
    words = [word for word in sys.argv[1:] if word != '--keep'] or ['conducts']
    if words[0] == 'backup' and len(words) == 2:
        play_backup(words[1])
    cases = {}
    for place, word in enumerate(words):
        numbers = numbers_in(words[place + 1]) if place + 1 < len(words) else None
        if word == 'kills':
            cases.update({f'kill{number}': killed(number) for number in numbers or range(200)})
        elif word == 'bits':
            cases.update({f'bit{number}': changed_bit(number) for number in numbers or range(40)})
        elif word == 'row':
            cases['row'] = updates_in_a_row(len(numbers or range(100)))
        elif word == 'conducts':
            cases.update(CONDUCTS)
        elif word in CONDUCTS:
            cases[word] = CONDUCTS[word]
        elif numbers_in(word) is None:
            sys.exit(__doc__)
    if not (BUILT / 'open_thermostat3_emulator.bin').exists():
        sys.exit('build first: tests/update/emulator/build.sh')
    failed, notes = 0, {}
    with concurrent.futures.ThreadPoolExecutor(int(os.environ.get('OT3_JOBS', '1'))) as pool:
        for job in concurrent.futures.as_completed([pool.submit(run, name, case, VERSIONS.get(name, '1.0.0')) for name, case in cases.items()]):
            name, fault, note, seconds = job.result()
            failed += fault is not None
            notes[note] = notes.get(note, 0) + 1
            if fault or name in CONDUCTS:
                print(f'{"FAILED" if fault else "ok"}  {name}  {seconds:.0f} s  {fault or ""}', flush=True)
    print(f'{len(cases) - failed} of {len(cases)} passed', *(f'{count} x {note}' for note, count in notes.items() if note), sep='; ')
    if CRASHES:
        print(f'the emulator itself has crashed {len(CRASHES)} times, the case was repeated: {" ".join(CRASHES)}')
    sys.exit(1 if failed else 0)


main()
