"""The full backup: made, described, and loaded again before anything is written."""
import hashlib
import json
import os
import pathlib
import shutil
import time
from typing import NamedTuple

import firmware_file as ff
import flash_layout as fl
from words import Stop, address, megabytes

COPIES = ('full-backup-1.bin', 'full-backup-2.bin')
ORIGINAL = 'original-app.bin'
RECORD = 'backup.json'
TOOL = pathlib.Path(__file__).resolve().parent


class Running(NamedTuple):
    """The program that the boot loader starts."""
    slot: int
    report: ff.Report
    why_not: str    # why nothing can be installed beside it, or empty


def expected_by(unit):
    return ff.Thermostat(fl.SLOTS[0].size, unit.mac, unit.chip, unit.block)


def content_of(flash, part):
    return flash[part.at:part.at + part.size]


def running_program(flash, thermostat):
    """flash: the whole flash, or at least up to the end of the known partitions."""
    if len(flash) < fl.END_OF_TABLE or not fl.is_known_table(flash):
        return Running(0, ff.Report('notfw'), 'The flash of this thermostat is divided in a way that this tool does not know, so nothing can be '
                       'installed. The backup is complete all the same.')
    otadata = content_of(flash, fl.OTADATA)
    slot = fl.slot_that_starts(otadata)
    report = ff.check(content_of(flash, fl.SLOTS[slot]), thermostat)
    return Running(slot, report, _why_not(report, fl.state_in_force(otadata), thermostat.number))


OURS_RUNS = ('Open Thermostat runs on this thermostat already. New versions are installed on its page: System, Firmware update. '
             'Keep your first backup: only that one contains the original.')


def _why_not(report, state, number):
    if report.project == ff.OURS and state == fl.ON_TRIAL:
        return ('Open Thermostat was on trial in this thermostat. Connecting has ended the trial, so the original starts again now. '
                'Your first backup is still the right one. To install again, use it: install')
    if report.project == ff.OURS:
        return OURS_RUNS
    if state == fl.ON_TRIAL:
        return ('The program in this thermostat was still on trial itself after an update. Connecting has ended the trial, so the version before it '
                'starts again now. Make a new backup in another folder.')
    if state == fl.NEW:
        return ('The program in this thermostat has just been updated and was not started yet. Let the thermostat run for 10 minutes, '
                'then make a new backup in another folder.')
    if report.fault == 'unit':
        is_foreign = report.numbers and number not in report.numbers
        found = 'contains the number of another thermostat' if is_foreign else 'does not contain the number of this thermostat, or not in one place'
        return (f'The program in this thermostat was not made for it: it {found}. The only way back would be the full backup over USB, '
                'so nothing is installed. The two backups are complete: keep them.')
    if report.fault:
        return ('The program in this thermostat cannot be used as the way back, so nothing is installed. '
                f'{report.text} The two backups are complete: keep them.')
    return ''


def _description(flash, thermostat, running):
    """Lines for the user. Only what the files say; no content of the settings."""
    loader = fl.describe_boot_loader(flash)
    origin = f'built with ESP-IDF {loader.idf}, {loader.built}' if loader.idf else 'does not say with which ESP-IDF it was built (unknown)'
    yield f'Boot loader: {origin}. It stays as it is.'
    yield 'Can it start a version on trial? Unknown: its file does not say so.'
    report = running.report
    if report.project:
        yield (f'Runs: {report.project} {report.version}, built {report.built or "at an unknown time"} with ESP-IDF {report.idf or "unknown"}, '
               f'from slot {running.slot + 1} of {len(fl.SLOTS)}.')
    if report.is_vendors and report.fault in ('', 'unit'):
        has_own = not report.fault
        yield f'Number of this thermostat in it: {"present" if has_own else "missing" if thermostat.number not in report.numbers else "present, but not alone"}.'


def _new_folder(folder, room):
    folder = pathlib.Path(folder).resolve()
    if TOOL in (folder, *folder.parents):
        raise Stop(f'"{folder}" lies inside the folder of this tool, which a new version may replace, and the backup with it. '
                   'Choose another place, for example ~/thermostat-backup')
    try:
        if folder.exists() and (not folder.is_dir() or any(folder.iterdir())):
            raise Stop(f'"{folder}" exists already. A backup is never overwritten: choose another folder.')
        folder.mkdir(parents=True, exist_ok=True, mode=0o700)
        free = shutil.disk_usage(folder).free
    except OSError as error:
        raise Stop(f'"{folder}" cannot be used: {error.strerror}. Choose another folder.') from error
    if free < room:
        raise Stop(f'There is not enough room in "{folder}": {megabytes(room)} are needed.')
    return folder


def make(unit, folder, say):
    """Reads everything twice and keeps it only if both are equal. Returns True if ours can be installed with it."""
    folder = _new_folder(folder, 3 * unit.flash_bytes)
    say(f'ESP32-S3, revision {unit.chip.value // 100}.{unit.chip.value % 100}, flash {megabytes(unit.flash_bytes)}, address {address(unit.mac)}')
    copies = []
    for number, name in enumerate(COPIES, 1):
        say(f'Reading the whole flash, {number} of {len(COPIES)}')
        copies.append(unit.read(0, unit.flash_bytes))
        if copies[0] != copies[-1]:
            raise Stop('The two readings are not equal, so neither can be trusted and nothing was kept. Try another cable or another port, '
                       'and nothing else on the same USB hub.')
    flash = copies[0]
    thermostat = expected_by(unit)
    running = running_program(flash, thermostat)
    files = dict.fromkeys(COPIES, flash)
    if not running.why_not:
        files[ORIGINAL] = content_of(flash, fl.SLOTS[running.slot])[:running.report.size]
    files[RECORD] = _record(unit, flash, running).encode()
    for name, content in files.items():
        store(folder / name, content)
    for line in _description(flash, thermostat, running):
        say(line)
    say(f'Both readings are equal. SHA-256: {hashlib.sha256(flash).hexdigest()}')
    say(f'Kept in "{folder}": {", ".join(files)}. Keep the whole folder in a second place too. It contains your Wi-Fi password: give it to nobody.')
    say(running.why_not or f'{ORIGINAL} is the original program for the way back without a cable.')
    return not running.why_not


def _record(unit, flash, running):
    return json.dumps({
        'format': 1, 'made': time.strftime('%Y-%m-%d %H:%M'), 'address': address(unit.mac), 'flash_bytes': len(flash),
        'sha256': hashlib.sha256(flash).hexdigest(), 'runs': f'{running.report.project} {running.report.version}'.strip(), 'slot': running.slot + 1,
        'why_nothing_can_be_installed': running.why_not}, indent=2) + '\n'


def store(path, content):
    """Read again from the disk, because this copy may be the only way back."""
    try:
        with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, 'O_BINARY', 0), 0o600), 'wb') as file:
            file.write(content)
            file.flush()
            os.fsync(file.fileno())
        is_stored, reason = path.read_bytes() == content, 'it reads back differently'
    except OSError as error:
        is_stored, reason = False, error.strerror
    if not is_stored:
        raise Stop(f'"{path}" could not be stored on this computer: {reason}. This backup is not complete. Delete the folder and choose another disk.')


def load(unit, folder):
    """The whole flash from the backup, only if both copies are good and of this very thermostat."""
    folder = pathlib.Path(folder)
    try:
        record = json.loads((folder / RECORD).read_text())
        first, second = ((folder / name).read_bytes() for name in COPIES)
        belongs_to, size, digest = record['address'], record['flash_bytes'], record['sha256']
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise Stop(f'"{folder}" holds no complete backup of this tool ({type(error).__name__}). Make one first: backup') from error
    if first != second or len(first) != size or hashlib.sha256(first).hexdigest() != digest:
        raise Stop('The two copies in the backup are no longer equal, or not what was read then. Nothing was changed. '
                   'Take the folder from the second place where you keep it.')
    if belongs_to != address(unit.mac):
        raise Stop(f'This backup belongs to another thermostat ({belongs_to}); connected is {address(unit.mac)}. Nothing was changed.')
    if size != unit.flash_bytes:
        raise Stop(f'The backup has {megabytes(size)}, the flash of this thermostat {megabytes(unit.flash_bytes)}. Nothing was changed.')
    return first


def described(flash, thermostat, folder):
    """(is it ours, one sentence): what `restore` would bring back. Only what the backup itself says."""
    made = json.loads((pathlib.Path(folder) / RECORD).read_text()).get('made', 'an unknown day')
    report = running_program(flash, thermostat).report
    name = {ff.OURS: 'Open Thermostat', ff.VENDORS: 'the original program'}.get(report.project, 'a program that this tool does not know')
    return report.project == ff.OURS, f'This backup of {made} contains {name} {report.version}'.rstrip() + '.'


def original_app(folder):
    try:
        return (pathlib.Path(folder) / ORIGINAL).read_bytes()
    except OSError as error:
        raise Stop(f'{ORIGINAL} is missing in "{folder}". It is the way back without a cable, so nothing is installed without it. '
                   'Make a new backup in another folder.') from error
