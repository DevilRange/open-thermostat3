"""What is written, in which order, and what the thermostat does if power or cable fail at each point.

The order is the safety: the thermostat starts the program that "otadata" names, so that entry comes after the program it names."""
import hashlib
import pathlib
from typing import NamedTuple

import firmware_file as ff
import flash_layout as fl
import saved_flash
from words import Lost, Stop, megabytes

STARTS = 'The program of the backup starts. '
AGAIN = 'Connect it again and repeat the same command.'
TRIAL_AT_MOST_MIN = 11    # core/include/ot3/update/trial.h: the control may take 1 minute to start, then there are 10 for the Wi-Fi and the page
TRIAL_ENDED = 'Connecting has ended the trial of Open Thermostat: when this command is finished, the original starts'


KEEP_CONNECTED = ('Leave the cable plugged in, do not use this tool, and keep the computer awake, until the page of the thermostat no longer says "on trial" '
                  f'(1 to {TRIAL_AT_MOST_MIN} minutes; it has to reach your Wi-Fi). If the power is gone before, or the tool connects again, the trial is over '
                  'and the original comes back.')
WAIT_FIRST = ('What to do now: if the tool says that it could not restart the thermostat, take its power away once. After that do not pull out the cable: that would '
              f'end the trial. Wait {TRIAL_AT_MOST_MIN + 1} minutes, then look at the screen and at the page of the thermostat. '
              f'Only if the screen shows nothing or the original runs: {AGAIN}')
DARK = ('If the screen stays dark for more than a minute, nothing is broken: the part of the chip that this tool talks to cannot be overwritten. '
        'Pull the plug once, wait ten seconds and plug it in again. Only if the screen is still dark a minute later, use: restore')


class Step(NamedTuple):
    what: str
    at: int
    content: bytes
    if_cut: str    # what the thermostat does if the power fails, or the cable is pulled out, during this step
    may_be_done: bool = False    # after a broken connection ours may be running on trial, which a pulled cable would end


class Plan(NamedTuple):
    steps: tuple
    untouched: tuple    # (at, size, MD5) of what must still be the same before the last step
    done: str
    notes: tuple = ()    # what the user has to know before the first step


def _in_whole_sectors(content):
    return content + b'\xff' * (-len(content) % fl.SECTOR)


def our_program(path, thermostat):
    """The file, checked by the rules of our own update page. No number is asked for: only a program of the vendor has one."""
    try:
        file = pathlib.Path(path).read_bytes()
    except OSError as error:
        raise Stop(f'The file "{path}" cannot be read: {error.strerror}.') from error
    report = ff.check(file, thermostat)
    if report.is_vendors:
        raise Stop("This is a program of the vendor, not Open Thermostat. The way back is the page of Open Thermostat, or this tool's command: restore")
    if report.fault:
        raise Stop(f'{report.text} Nothing was changed.')
    if report.version.endswith('-dirty') or report.version in ('', '1'):    # "1": ESP-IDF did not find out what it was building
        raise Stop(f'The version of this file is "{report.version}": nobody can tell which program that is. Take a file built from a clean working copy. Nothing was changed.')
    return file[:report.size], report


def _check_way_back(flash, folder, thermostat):
    running = saved_flash.running_program(flash, thermostat)
    if running.why_not:
        raise Stop(running.why_not)
    original = saved_flash.original_app(folder)
    if ff.check(original, thermostat).fault or not saved_flash.content_of(flash, fl.SLOTS[running.slot]).startswith(original):
        raise Stop(f'{saved_flash.ORIGINAL} is not the program that runs on this thermostat. Nothing was changed. Make a new backup in another folder.')
    return running.slot


def _check_same_as_backup(unit, flash, in_use):
    """A fresh look directly before writing: the thermostat may have been updated since, or have written its list of starts anew.

    Returns the list of starts without a trial that the connection has ended, and whether there was one."""
    start = unit.read(0, fl.START_AREA_BYTES)
    otadata = unit.read(fl.OTADATA.at, fl.OTADATA.size)
    before = saved_flash.content_of(flash, fl.OTADATA)
    if start != flash[:fl.START_AREA_BYTES]:
        raise Stop('The boot loader or the partition table is not the one in the backup. Nothing was changed. Make a new backup in another folder.')
    otadata, was_on_trial = _without_trial(unit, otadata)
    place = fl.place_in_force(otadata)
    # Only the entry in force counts. The other one may be what an attempt left behind that was cut off, or a trial that failed.
    is_same_entry = place == fl.place_in_force(before) and (place is None or _sector(otadata, place) == _sector(before, place))
    if not is_same_entry:
        if ff.project_in(unit.read(fl.SLOTS[fl.slot_that_starts(otadata)].at, ff.BEGINNING_BYTES)) == ff.OURS:
            raise Stop(f'{saved_flash.OURS_RUNS} Nothing was changed.')
        raise Stop('The thermostat was updated since the backup. Nothing was changed. Make a new backup in another folder.')
    slot = fl.SLOTS[in_use]
    if unit.digest(slot.at, slot.size) != hashlib.md5(saved_flash.content_of(flash, slot)).digest():
        raise Stop('The original program in the thermostat is not the one in the backup. Nothing was changed. Make a new backup in another folder.')
    return otadata, was_on_trial


def _trial_of_ours(unit, otadata):
    """NEW or ON_TRIAL if the thermostat would start Open Thermostat as a trial, else None."""
    state = fl.state_in_force(otadata)
    beginning = unit.read(fl.SLOTS[fl.slot_that_starts(otadata)].at, ff.BEGINNING_BYTES)
    return state if state in (fl.NEW, fl.ON_TRIAL) and ff.project_in(beginning) == ff.OURS else None


def _without_trial(unit, otadata):
    """The chip was restarted by the connection. For the boot loader a trial that ends without a confirmation has failed: it goes back to the entry before."""
    trial = _trial_of_ours(unit, otadata)
    if trial is None:
        return otadata, False
    if trial == fl.NEW:
        raise Stop(f'Open Thermostat is installed already and has not started yet. It starts now, on trial. Nothing was changed. {KEEP_CONNECTED} {DARK}')
    at = fl.place_in_force(otadata) * fl.SECTOR
    return otadata[:at] + b'\xff' * fl.SECTOR + otadata[at + fl.SECTOR:], True


def _sector(otadata, place):
    return otadata[place * fl.SECTOR:(place + 1) * fl.SECTOR]


def _untouched(unit, steps):
    """Everything that no step writes."""
    ranges, end = [], 0
    for at, size in sorted((step.at, len(step.content)) for step in steps) + [(unit.flash_bytes, 0)]:
        if at > end:
            ranges.append((end, at - end, unit.digest(end, at - end)))
        end = at + size
    return tuple(ranges)


def plan_install(unit, folder, path):
    """Ours into the slot that is not in use, then its entry as "new". Nothing else."""
    thermostat = saved_flash.expected_by(unit)
    program, report = our_program(path, thermostat)
    flash = saved_flash.load(unit, folder)
    in_use = _check_way_back(flash, folder, thermostat)
    otadata, was_on_trial = _check_same_as_backup(unit, flash, in_use)
    slot = fl.SLOTS[1 - in_use]
    place, entry = fl.trial_entry(otadata)
    steps = (
        Step(f'Open Thermostat {report.version} into slot {2 - in_use}, which is not in use', slot.at, _in_whole_sectors(program),
             f'The original starts as before, because nothing names the new program yet. {AGAIN}'),
        Step('Its entry in the list of starts, as a trial', fl.OTADATA.at + place * fl.SECTOR, entry,
             f'If the entry is complete, Open Thermostat starts on trial. If not, the original starts as before. {WAIT_FIRST}', may_be_done=True),
    )
    return Plan(steps, _untouched(unit, steps),
                f'Open Thermostat is installed and starts now, on trial. {KEEP_CONNECTED} If the boot loader cannot go back, Open Thermostat counts its own '
                f'starts and gives up after the third. {DARK}',
                ((f'{TRIAL_ENDED}. With --write it is installed again.',) if was_on_trial else ()) + (f'After the last step: {KEEP_CONNECTED}',))


def plan_restore(unit, folder):
    """The whole backup. First the original program, then the entry that names it, then the rest, so that something can start for as long as possible."""
    flash = saved_flash.load(unit, folder)
    otadata_before = saved_flash.content_of(flash, fl.OTADATA)
    start = Step('Boot loader and partition table', 0, flash[:fl.START_AREA_BYTES],
                 f'The thermostat may not start until the backup is written completely. {AGAIN} That works even if it does not start: '
                 'the part of the chip that this tool talks to cannot be overwritten.')
    if not fl.is_known_table(flash):
        steps = [start._replace(what='The whole flash', content=flash)]
    else:
        in_use = fl.slot_that_starts(otadata_before)
        steps = [_restored(flash, *part) for part in (
            (fl.SLOTS[in_use], 'The program of the backup', 'The program in the other slot starts if there is a good one, else nothing. '),
            (fl.OTADATA, 'The list of starts', 'One of the two programs starts. '),
            (fl.SLOTS[1 - in_use], 'The other slot', STARTS),
            (fl.BY_NAME['nvs'], 'The settings', 'The program of the backup starts, but its settings may be incomplete. '),
            (fl.BY_NAME['nvs1'], 'The second area for settings', STARTS),
            (fl.BY_NAME['coredump'], 'The place for crash reports', STARTS))]
        if len(flash) > fl.END_OF_TABLE:
            steps.append(Step('The rest of the flash', fl.END_OF_TABLE, flash[fl.END_OF_TABLE:], STARTS + AGAIN))
        if unit.digest(start.at, len(start.content)) != hashlib.md5(start.content).digest():
            steps.insert(0, start)
    return Plan(tuple(steps), (), 'The backup is back in the thermostat, with the settings of that day. Keep the folder.', _about(unit, flash, folder))


def _about(unit, flash, folder):
    is_ours, sentence = saved_flash.described(flash, saved_flash.expected_by(unit), folder)
    notes = [sentence]
    if fl.state_in_force(saved_flash.content_of(flash, fl.OTADATA)) == fl.ON_TRIAL:
        notes.append('It was made during a trial. For the thermostat that trial has ended, so the version before it starts, if there is one.')
    if is_ours:
        notes.append('This is not the way back to the original. That is your first backup, made before Open Thermostat was installed.')
    if _trial_of_ours(unit, unit.read(fl.OTADATA.at, fl.OTADATA.size)) == fl.ON_TRIAL:
        notes.append(f'{TRIAL_ENDED}, even without --write.')
    return tuple(notes)


def _restored(flash, part, what, if_cut):
    return Step(what, part.at, saved_flash.content_of(flash, part), if_cut + AGAIN)


def show(plan, say):
    for note in plan.notes:
        say(note)
    for number, step in enumerate(plan.steps, 1):
        say(f'{number}. {step.what}: {megabytes(len(step.content)) if len(step.content) >= 0x100000 else f"{len(step.content) // 1024} KB"} at {step.at:#x}')
        say(f'   If the power fails or the cable is pulled out meanwhile: {step.if_cut}')


def carry_out(unit, plan, say):
    for number, step in enumerate(plan.steps, 1):
        try:
            say(f'{number} of {len(plan.steps)}: {step.what}')
            unit.write(step.at, step.content)
            if unit.read(step.at, len(step.content)) != step.content:
                raise Stop('What was read back is not what was written.')
            if number == len(plan.steps) - 1:
                _check_untouched(unit, plan)
        except (Stop, KeyboardInterrupt) as error:
            kind = Lost if isinstance(error, Lost) and not step.may_be_done else Stop    # Lost brings the advice to pull out the cable
            raise kind(f'{str(error) or "Stopped."}\nNot finished. What the thermostat does now: {step.if_cut}') from error
    say(plan.done)


def _check_untouched(unit, plan):
    for at, size, digest in plan.untouched:
        if unit.digest(at, size) != digest:
            raise Stop(f'Something has changed at {at:#x} that this tool does not write. The entry for the start is not written.')
