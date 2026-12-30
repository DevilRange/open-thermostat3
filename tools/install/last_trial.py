"""How the last trial of Open Thermostat ended, from what it noted in its own storage area. Reads only.

The note is the record of core/src/update/update_record.cpp, layout 1. The area is ESP-IDF's NVS, format 2 (its manual, "Structure of ... page, entry")."""
import hashlib
import struct
import time
import zlib
from typing import NamedTuple

import firmware_file as ff
import flash_layout as fl
import saved_flash
from words import Stop

AREA_BYTES = 0x5000    # so much of the partition is used: firmware/components/app/src/own_area.cpp
PAGE, FIRST, ENTRY, ENTRIES = 0x1000, 64, 32, 126
IN_USE = (0xFFFFFFFE, 0xFFFFFFFC, 0xFFFFFFF8)    # a page that is being filled, full, or being emptied
FORMAT, WRITTEN = 0xFE, 2
NUMBER, PIECE, INDEX = 0x01, 0x42, 0x48
SPACE, KEY = b'ot3-update', b'last'

LAYOUT, FEWEST_BYTES = 1, 102
PENDING, CONFIRMED, RETURNED, KEPT = range(4)
CRASH, RESTARTS = 1, 6
MOST_STARTS = 3    # the count stops there
WHY = (    # in the order of ReturnReason, in the words of our update page (firmware/web/js/texts-update.js)
    'no reason was noted', 'it crashed or lost power during the trial', 'no contact with the STM32', 'no Wi-Fi', 'its web page did not answer',
    'its settings could not be read', 'it restarted again and again', 'somebody ended the trial: went back, or restarted the thermostat',
)


class Note(NamedTuple):
    before: str    # the version before
    version: str
    build: bytes
    outcome: int
    reason: int
    starts: int    # so many without a confirmation


def _sum_of(content):
    return zlib.crc32(content, 0xFFFFFFFF) & 0xFFFFFFFF


class Entry(NamedTuple):
    space: int
    kind: int
    piece: int
    key: bytes
    value: bytes
    after: bytes    # what follows in the page: the content, if it does not fit into the entry


def _entries(area):
    """From the oldest page to the newest; None in place of one that is damaged."""
    pages = []
    for at in range(0, len(area) - PAGE + 1, PAGE):
        page = area[at:at + PAGE]
        state, number, form, checksum = struct.unpack_from('<IIB19xI', page)
        if state in IN_USE and form == FORMAT and checksum == _sum_of(page[4:28]):
            pages.append((number, page))
        elif page.strip(b'\xff'):
            yield None
    for _, page in sorted(pages):
        marks, number = int.from_bytes(page[32:64], 'little'), 0
        while number < ENTRIES:
            raw, span = page[FIRST + number * ENTRY:][:ENTRY], 1
            if marks >> 2 * number & 3 == WRITTEN:
                space, kind, length, piece, checksum, key, value = struct.unpack('<BBBBI16s8s', raw)
                if checksum == _sum_of(raw[:4] + raw[8:]):
                    span = max(length, 1)
                    yield Entry(space, kind, piece, key.split(b'\0')[0], value, page[FIRST + (number + 1) * ENTRY:])
                else:
                    yield None
            number += span


def stored(area):
    """(content of the note or None, whether something is damaged)"""
    found = list(_entries(area))
    entries = [entry for entry in found if entry]
    spaces = {entry.value[0] for entry in entries if entry.space == 0 and entry.kind == NUMBER and entry.key == SPACE}
    ours = [entry for entry in entries if entry.space in spaces and entry.key == KEY]
    pieces, content = {}, None
    for entry in ours:
        size, checksum = struct.unpack('<H2xI', entry.value)
        if entry.kind == PIECE and _sum_of(entry.after[:size]) == checksum:
            pieces[entry.piece] = entry.after[:size]
    for entry in ours:
        size, count, first = struct.unpack('<IBB2x', entry.value)
        if entry.kind == INDEX and count and all(first + number in pieces for number in range(count)):
            whole = b''.join(pieces[first + number] for number in range(count))
            content = whole if len(whole) == size else content    # the newest one counts, if a cut of the power has left two
    return content, len(entries) < len(found) or bool(ours) and content is None


def _text(field):
    text = field.split(b'\0')[0]
    return text.decode('ascii') if all(32 <= byte < 127 for byte in text) else None


def _note(content):
    """None if it has another form than this tool knows. Later versions may only add to the end."""
    if len(content) < FEWEST_BYTES or content[0] != LAYOUT:
        return None
    before, version = _text(content[1:33]), _text(content[33:65])
    outcome, reason, _, starts = content[98:102]
    is_known = before is not None and version is not None and outcome <= KEPT and reason < len(WHY)
    return Note(before, version, content[65:97], outcome, reason, starts) if is_known else None


def _times(count):
    return 'once' if count == 1 else f'at least {count} times' if count == MOST_STARTS else f'{count} times'


def _sentence(note, way_back, is_given_up):
    """way_back: the program that was chosen is the vendor's."""
    version, why = f'Version {note.version}', WHY[note.reason]
    if note.outcome == CONFIRMED:
        return f'{version} passed its trial' + (', but the power was gone before the boot loader knew it, so the version before came back.' if is_given_up else '.')
    if note.outcome == KEPT:
        failed = why.removeprefix('it ') if note.reason == RESTARTS else f'did not pass its trial: {why}'    # it had passed the trial before
        return f'{version} {failed}. It stayed, because no other version is known to work.'
    if note.outcome == RETURNED:
        return f'{version} did not stay: {why}.' + (f' It had started {_times(note.starts)}.' if note.starts and note.reason != RESTARTS else '')
    if note.starts:
        return f'{version} started {_times(note.starts)} and was never confirmed: {WHY[CRASH]}. Connecting this tool during the trial has the same effect.'
    chosen = f'{version} was chosen after {note.before or "an unknown one"}'
    return f'{chosen}: the way back to the original.' if way_back else f'{chosen}, but noted no start: it has not started yet, or stopped at its very beginning.'


class Program(NamedTuple):
    project: str
    version: str
    build: bytes
    state: int    # of its newest entry in the list of starts, or None. New and on trial count only for the program that starts


def _programs(unit, otadata):
    """What lies in the two slots."""
    states = {}
    for sequence, state in sorted(struct.unpack_from('<I20xI', otadata, at) for at in (0, fl.SECTOR)):
        if sequence != fl.ERASED:
            states[(sequence - 1) % len(fl.SLOTS)] = state
    other = 1 - fl.slot_that_starts(otadata)
    if states.get(other) in (fl.NEW, fl.ON_TRIAL):
        del states[other]
    for slot, part in enumerate(fl.SLOTS):
        beginning = unit.read(part.at, ff.BEGINNING_BYTES)
        yield Program(ff.project_in(beginning), ff.version_in(beginning), ff.build_in(beginning), states.get(slot))


def _story(content, is_damaged, programs):
    """What to say, or nothing. The note may be about an earlier trial: a version that crashes at its very beginning leaves the old one as it is."""
    tried = next((program for program in programs if program.project == ff.OURS and program.state in (fl.NEW, fl.ON_TRIAL, fl.INVALID, fl.ABORTED)), None)
    if tried and tried.state == fl.NEW:
        return f'the one of version {tried.version} is not over yet.'
    was_running = tried is not None and tried.state == fl.ON_TRIAL
    note = _note(content) if content else None
    if not note and (content or is_damaged):
        return 'its note cannot be read. The place for it is damaged, or it comes from a version that this tool does not know.'
    is_same = note is not None and tried is not None and tried.build == note.build
    if was_running and (not is_same or note.outcome == PENDING):
        now = f'Version {tried.version} was on trial until now{"" if is_same else ", but has noted nothing yet"}. Connecting this tool has ended the trial.'
    elif tried and not is_same:
        now = f'Version {tried.version} seems to have started and not stayed, but noted nothing: it stopped at its very beginning, or its installation was not finished.'
    else:
        now = ''
    if not note or now and is_same:
        return now
    way_back = any(program.project == ff.VENDORS and program.build == note.build for program in programs)
    noted = _sentence(note, way_back, is_same and not was_running) + (' Part of its storage is damaged, so this may be an older note.' if is_damaged else '')
    return f'{now} The change of version before: {noted}' if now else noted


def _keep(folder, name, content, say):
    """Beside the backup, once. Trouble with the disk must not keep anybody from going on."""
    path = folder / name
    if not folder.is_dir() or path.exists():
        return
    try:
        saved_flash.store(path, content)
        say(f'Kept in "{path}".')
    except Stop:
        say(f'It could not be kept in "{folder}".')


def tell(unit, folder, say):
    """Says it in plain words and keeps it in the folder, together with the crash report. Before anything is written, because the next trial overwrites both."""
    if not fl.is_known_table(unit.read(0, fl.START_AREA_BYTES)):
        return say('Trials of Open Thermostat: not looked for, because the flash of this thermostat is divided in another way.')
    content, is_damaged = stored(unit.read(fl.BY_NAME['nvs1'].at, AREA_BYTES))
    programs = tuple(_programs(unit, unit.read(fl.OTADATA.at, fl.OTADATA.size)))
    text = _story(content, is_damaged, programs)
    say(f'Last trial of Open Thermostat: {text or "none is noted in this thermostat."}')
    if not text and all(program.project != ff.OURS for program in programs):
        return None
    if text:
        mark = hashlib.sha256(text.encode() + (content or b'')).hexdigest()[:8]
        record = f'Read {time.strftime("%Y-%m-%d %H:%M")}\n{text}\n{(content or b"").hex()}\n'
        _keep(folder, f'last-trial-{mark}.txt', record.encode(), say)
    report = unit.read(fl.BY_NAME['coredump'].at, fl.BY_NAME['coredump'].size)
    if report.strip(b'\xff'):
        say('The thermostat also holds a report of a crash, perhaps an older one of the original. It can contain passwords, because pieces of memory are in it: '
            'never send it to anybody, not with a bug report either. This tool sends nothing.')
        _keep(folder, f'crash-report-{hashlib.sha256(report).hexdigest()[:8]}.bin', report, say)
    return None
