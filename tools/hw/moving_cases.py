#!/usr/bin/env python3
"""F11, single cases on the storage of both programs: our own area `nvs1`, missing keys, bad values, power cuts, resets.

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/hw/moving_cases.py PROGRAM FOLDER [CASE ...]

CASE: a name in CASES, without one all of them. PROGRAM is our device_moving, FOLDER is for its files. The storage library is that of the original in the CPU emulator (ESP-IDF 5.5.5, as ours), on bytes
in memory; the original's settings and web page are its own code, without its tasks. Ours is the device application on the PC. Made-up values only.
Ends with 1 if there is a difference; says "skipped" and ends with 77 without the original's program, which is not part of the project.
"""
import collections
import hashlib
import os
import random
import re
import struct
import subprocess
import sys
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import moving
from moving_brim import Brim
from moving import FULL, OWN, OWN_AREA, OWN_SPACES, SPACES, apply, content_of, readable, run_ours, start_own_area
from moving_original import NVS_SIZE, Library, Original, Pages
from nvs_area import read_area
from nvsreal import Cut

CASES = 'first', 'resets', 'nobody', 'login', 'limits', 'flow_limits_pid', 'flow_limits_curve', 'flow_limits_constant', 'hold_limits', 'too_high', 'clock', 'missing', 'bad_1', 'bad_2', 'bad_3', 'cuts', 'cuts_house', 'brim_0', 'brim_1', 'brim_3', 'brim_6', 'brim_old', 'brim_radio', 'brim_long', 'brim_reset', 'brim_login'
BAD_PARTS = 3  # `bad` takes three quarters of an hour; its parts can run side by side
SETTINGS = 'ot-thermostat'
BLANK = b'\xff' * NVS_SIZE
OWN_VALUES = {key: content_of(*value) for key, value in OWN.items()}
FLOW_SETPOINT = 1  # OpenTherm message
FLASH_ERROR = 0x6001  # ESP_ERR_FLASH_OP_FAIL
NEARLY_K = 2  # the first pass of the original still counts with a room of 0 degrees (B03), its integral keeps a little of that; a wrong limit gives 10 or more
HIGHEST_FLOW_C = 70  # of the simulated boiler
HIGHEST_ROOM_C = 30  # a stored target above it is damaged and the default counts (decision 59)
OUTSIDE, FIVE_DEGREES = 27, 0x0500  # OpenTherm message
ONE_O_CLOCK = 1798714800  # 31 December 2026, 13:00 in the zone of the storage. Its points: 12:12 with 21 degrees, 13:13 with 18.5, 14:14 with 21
MINUTE = 60
BY_HAND = content_of('float', 22.5)
SETPOINT = SETTINGS, 'roomSp'
HOLD = 'ot-hold'
OUR_ENTRIES = os.path.join(moving.HERE, '../../core/include/ot3/our_entries.h')
STAYS = {'burnerTold', 'capChLimit'}  # B79: the boiler still has the CH max; F05: the entities of burner protection are known to Home Assistant and have to be withdrawn one day; no reset may erase this
SCHEDULE = {'roomSp': 'a point of the schedule has come'}
HOLD_ENDS = {key: 'the hold has ended' for key in ('mode', 'until', 'start', 'pend')}


def entries_in(area, prefix=''):
    return {(prefix + entry.space, entry.key): (entry.kind, entry.content) for entry in read_area(area)[0]}


def original_storage(page, *uploads):
    """The bytes of `nvs` after the original has taken over these settings."""
    page.load_from(BLANK)
    for settings in uploads:
        page.http('POST', '/upload-config', settings)
        page.save()
    return bytes(page.flash)


def in_hex(call, value):
    """The content of a write as storage_cuts wants it. Texts are stored with their end."""
    if call == 'nvs_erase_key':
        return '-'
    if call == 'nvs_set_blob':
        return value
    if call == 'nvs_set_str':
        return value.encode('latin1').hex() + '00'
    size = {'nvs_set_u8': 1, 'nvs_set_i32': 4, 'nvs_set_u32': 4, 'nvs_set_i64': 8}[call]
    return (value & 0xFFFFFFFFFFFFFFFF).to_bytes(8, 'little')[:size].hex()


class Cases(Brim):
    def __init__(self, program, folder):
        self.program, self.folder, self.defaults, self.reasons = program, folder, {}, collections.Counter()  # reasons: why ours used something else
        self.report, self.library, self.page = moving.Report(), Library(), Pages()
        self.full = original_storage(self.page, FULL, {'learnFad': 47.5})

    def ours(self, entries, seconds=0, changes=None, title='', allowed=None, **how):
        run = run_ours(self.program, self.folder, entries, seconds, changes, **how)
        for time, what in run.restarts:
            self.report.finding(f'{title}ours: {what} at {time} ms')
        self.wrote = moving.check_watch(self.report, run, title, allowed)
        return run

    def theirs(self, area):
        self.page.load_from(area)
        return self.page.raw()

    # Our own area at its first use

    def first(self):
        rubbish = self.rubbish()
        nvs = entries_in(self.full)
        expected = self.ours(nvs, 30)
        for name, area in rubbish.items():
            self.library.boot(area, 'ot3')
            error = start_own_area(self.library, area)
            begun = bytes(self.library.flash)
            _, _, use = read_area(begun)
            found = {key: value for key, value in entries_in(begun, OWN_AREA).items() if key[0] in OWN_SPACES}
            run = self.ours({**nvs, **found}, 30, OWN_VALUES)
            same = run.words == expected.words and run.use == expected.use
            stored, errors = apply(self.library, begun, run.writes, OWN_SPACES)
            again = self.ours({**nvs, **entries_in(stored, OWN_AREA)}) if not errors else None
            kept = again and all(again.use[key] == value for key, value in OWN_VALUES.items())
            others = [write for write in run.writes if write[0] not in OWN_SPACES and write not in expected.writes]
            self.report.say(f'  {name}: start {"works" if not error else hex(error)}, {len(found)} old entries of ours, {use["free"]} of 630 places free, '
                            f'{"same" if same else "OTHER"} settings and words, ours {"saved and back after a restart" if kept else "NOT kept"}')
            if error or found or not same or not kept or others or errors:
                self.report.finding(f'{name}: {error=:#x} {errors} writes to nvs: {others}')

        hooks = self.library.s.hooks
        readers = {address: hooks[address] for address in (0x4209C184, 0x4209C048)}
        for title, limit in (('cannot be read at all', 0), ('cannot be read from the second page on', 4096)):
            hooks.update({address: lambda s, a, limit=limit, read=read: read(s, a) if a[1] < limit else FLASH_ERROR for address, read in readers.items()})
            error = start_own_area(self.library, self.full)
            self.report.say(f'  {title}: start {"works" if not error else "fails with " + hex(error)}, erased pages: {len(self.library.erased)}')
            if not error or self.library.erased:
                self.report.finding(f'{title}: {error=:#x}, erased {self.library.erased}')
        hooks.update(readers)

        run = self.ours({**nvs, **entries_in(self.own_area(OWN_VALUES), OWN_AREA)}, 180, own_area_works=False)
        others = [write for write in run.writes if write not in expected.writes]
        unlike = [key for key, value in expected.use.items() if run.use[key] != value]
        long = self.ours(nvs, 180)
        self.report.say(f'  our own area cannot be started, 180 s: {len(run.use) - len(unlike)} of {len(run.use)} settings as without our own values, '
                        f'{len(run.words)} words to the boiler, {"the same" if run.words == long.words else "OTHERS"} as with a working area')
        if unlike or run.words != long.words or others or not run.words:
            self.report.finding(f'own area cannot be started: settings {unlike}, writes {others}, {len(run.words)} words')

    def rubbish(self):
        rnd = random.Random(1)
        library = self.library
        library.boot(b'\xff' * 0x10000, 'other')
        for i in range(700):
            library.put(f'k{i % 400}', f'value {i} ' * 3)
        larger = bytes(library.flash[:NVS_SIZE])
        newer = bytearray(self.full)
        for page in range(0, NVS_SIZE, 4096):
            if newer[page:page + 4] != b'\xff' * 4:
                newer[page + 8] = 0xFD
                newer[page + 28:page + 32] = zlib.crc32(bytes(newer[page + 4:page + 28]), 0xFFFFFFFF).to_bytes(4, 'little')
        return {'blank': BLANK, 'zeros': bytes(NVS_SIZE), 'one byte repeated': b'\xa5' * NVS_SIZE, 'text': (b'I (1234) main: started\n' * 1000)[:NVS_SIZE],
                **{f'random {i}': rnd.randbytes(NVS_SIZE) for i in range(1, 6)}, 'random, first page blank': b'\xff' * 4096 + rnd.randbytes(NVS_SIZE - 4096),
                'a copy of the original\'s settings': self.full, 'start of a larger storage of another program': larger,
                'storage of a newer format': bytes(newer), 'cut off in the middle': self.full[:6000] + rnd.randbytes(NVS_SIZE - 6000)}

    # Nobody has asked: no write, no erase and no new page in the original's storage

    def nobody(self):
        typical, fresh = original_storage(self.page, moving.TYPICAL), original_storage(self.page)
        full = entries_in(self.full)
        number = {name: ('blob', content_of('float', value)) for name, value in (('target', 21.0), ('outside', 35.0), ('hot', 80.0))}
        odd = {'limits 25 and 18, target 21': {'RoomSpMin': ('u8', bytes([25])), 'RoomSpMax': ('u8', bytes([18])), 'roomSp': number['target']},
               'target 35, limits 7 and 28': {'roomSp': number['outside']}, 'manual flow target 80, CH max 56.5': {'manualSetpoint': number['hot']},
               'outside source 3': {'OutTempSrc': ('u8', bytes([3]))}}
        for values in odd.values():  # a value of another type is not read at all, and the case would prove nothing
            for key, (kind, _) in values.items():
                if full[SETTINGS, key][0] != kind:
                    sys.exit(f'{key} is stored as {full[SETTINGS, key][0]}')
        storages = {'blank': {}, 'fresh': entries_in(fresh), 'typical': entries_in(typical), 'full': full}
        storages.update({title: {**full, **{(SETTINGS, key): value for key, value in values.items()}} for title, values in odd.items()})
        for title, entries in storages.items():
            for clock in (None, ONE_O_CLOCK):
                shown = f'{title}, {"clock" if clock else "no clock"}, '
                first = self.ours(entries, 60, title=shown + 'first start: ', clock=clock)
                wrote = self.wrote
                self.ours(first.entries, 60, title=shown + 'second start: ', clock=clock and clock + 2 * MINUTE)
                self.report.say(f'  {shown}two starts: {wrote}; {self.wrote}')
                self.nothing_changed(shown, entries, first, but=moving.START_VALUES if first.never_heated else ())
        for title in ('blank', 'typical', 'full'):
            for clock in (None, ONE_O_CLOCK):
                shown = f'{title}, {"clock" if clock else "no clock"}, 3700 s: '
                run = self.ours(storages[title], 3700, title=shown, allowed=SCHEDULE if clock else None, clock=clock)
                self.report.say(f'  {shown}{self.wrote}')
                points = [(seen.ms // 1000, seen.new) for seen in run.watch if seen.key == 'roomSp']
                wanted = clock and title == 'full'  # the point of 13:13; the typical storage has none in this hour
                if len(points) != (1 if wanted else 0) or (wanted and (points[0][0] - 13 * MINUTE not in range(21) or points[0][1] != 'x' + content_of('float', 18.5).hex())):
                    self.report.finding(f'{shown}points of the schedule: {points}')
        for title, area in (('fresh', fresh), ('typical', typical), ('full', self.full)):
            self.library.boot(area, SETTINGS)
            if bytes(self.library.flash) != area or self.library.erased:
                self.report.finding(f'{title}: opening the storage alone changes it')

    def nothing_changed(self, title, before, run, but=()):
        """The entries themselves, in case a write goes past the watch. `but`: keys that may change in this time."""
        for name in before.keys() | {name for name in run.entries if not name[0].startswith(OWN_AREA)}:
            if before.get(name) != run.entries.get(name) and name[1] not in ('mqttIdTopics', *but):
                self.report.finding(f'{title}{name[1]}: {before.get(name)} has become {run.entries.get(name)}')

    # The weekly schedule and a hold at a change-over (design-decisions.md, no. 66)

    def clock(self):
        area = bytes(apply(self.library, self.full, [(SETTINGS, 'nvs_set_blob', 'roomSp', BY_HAND.hex())], SPACES)[0])
        nvs, before_point = entries_in(area), ONE_O_CLOCK + 12 * MINUTE

        theirs = [self.original_at(area, before_point, seconds) for seconds in (50, 90)]
        run = self.ours(nvs, 90, title='first start: ', allowed=SCHEDULE, clock=before_point)
        early = self.ours(nvs, 50, title='first start, before the point: ', clock=before_point)
        self.targets('point 13:13 passes while running', [22.5, 18.5], theirs, [early, run])

        missed = self.ours(early.entries, 60, title='second start: ', allowed=SCHEDULE, clock=before_point + 8 * MINUTE)
        self.targets('no power from 13:12:50 to 13:20: ours makes up for the point', [18.5], None, [missed])

        old = {**run.entries, SETPOINT: ('blob', BY_HAND)}
        came_back = {**old, (OWN_AREA + 'ot3-update', 'visit'): ('u8', b'\1')}
        tomorrow = ONE_O_CLOCK + 24 * 60 * MINUTE
        known = self.ours(came_back, 60, title='back from the original: ', clock=tomorrow, installed=True)
        self.targets('back from the original a day later, with the mark for it', [22.5], None, [known])
        unknown = self.ours(old, 60, title='back unnoticed: ', allowed=SCHEDULE, clock=tomorrow)
        self.targets('the same without the mark: the point in force is applied once', [21.0], None, [unknown])

        closed = [self.ours(nvs, 60, title='own area closed: ', clock=ONE_O_CLOCK + minutes * MINUTE, own_area_works=False) for minutes in (0, 5)]
        self.targets('own area closed, two starts', [22.5, 22.5], None, closed)

        for title, start, minutes, begin, wanted in (('hold 12:20 to 13:05, no point after its start', -40, 45, 3, 22.5), ('hold 13:05 to 13:15, point 13:13 after its start', 5, 10, 11, 18.5)):
            held = self.with_hold(area, ONE_O_CLOCK + start * MINUTE, minutes)
            clock = ONE_O_CLOCK + begin * MINUTE
            seconds = (start + minutes - begin) * MINUTE + 45
            run = self.ours(entries_in(held), seconds, title=title + ': ', allowed={**SCHEDULE, **HOLD_ENDS}, clock=clock)
            during = self.ours(entries_in(held), 60, title=title + ', during it: ', clock=clock)
            if during.entries != {**entries_in(held), **{name: value for name, value in during.entries.items() if name[0].startswith(OWN_AREA)}}:
                self.report.finding(f'{title}: the stored hold has changed while it runs')
            flash = bytearray(held)
            self.targets(title, [wanted], [self.original_at(flash, clock, seconds)], [run])
            left = [{name[1]: value for name, value in entries.items() if name[0] == HOLD} for entries in (entries_in(bytes(flash)), run.entries)]
            if left[0] != left[1]:
                self.report.finding(f'{title}: the original leaves {left[0]}, ours {left[1]}')

    def hold_limits(self):
        """A boost to 25 degrees is running in the storage of the original, and the highest room setpoint was lowered to 20 during it. Ours keeps the target within its limits
        in use only. Its own page never leaves this behind, it moves the setpoint to 20 and so ends the hold; the limit is put in here with its storage library. Nothing in the storage of the original may change, so that it finds its hold again. If hold and setpoint do not fit together, both sides end the hold."""
        begin = ONE_O_CLOCK + 3 * MINUTE
        flash = bytearray(original_storage(self.page, {**moving.TYPICAL, 'roomSp': 19.0, 'scheduleEn': False}))
        unit = Original(flash, wifi=True)
        unit.temperature, unit.unix = moving.ROOM, ONE_O_CLOCK - 10
        unit.run(10000)
        unit.request('/hold', 'POST', b'{"mode":"boost","temp":25,"minutes":60}')
        unit.run(8000)
        unit.close()
        area, errors = apply(self.library, bytes(flash), [(SETTINGS, 'nvs_set_u8', 'RoomSpMax', 20)], SPACES)
        stored = {name[1]: value[1] for name, value in entries_in(area).items() if name[0] == HOLD or name == SETPOINT}
        self.report.say('  stored: ' + ', '.join(f'{key} {value.hex()}' for key, value in sorted(stored.items())))
        if errors or entries_in(area).get((SETTINGS, 'RoomSpMax')) != ('u8', b'\x14') or stored.get('mode') != b'\1' or not stored.get('temp') == stored.get('roomSp') == content_of('float', 25.0):
            self.report.finding(f'no running boost with 25 and 25 in the storage, errors {errors}: this case shows nothing')
            return
        again = bytearray(area)
        theirs = self.original_at(again, begin, 30)
        run = self.ours(entries_in(area), 30, title='hold above the new limit: ', clock=begin)
        self.nothing_changed('hold above the new limit: ', entries_in(area), run)
        old, new = entries_in(area), entries_in(bytes(again))
        changed = [f'{name[1]} {old[name][1].hex() if name in old else "-"} to {new[name][1].hex() if name in new else "-"}' for name in sorted(old.keys() | new.keys()) if old.get(name) != new.get(name)]
        self.report.say(f'  setpoint in use after 30 s: original {readable("float", theirs)}, ours {readable("float", run.use["roomSp"])}; the original has changed {", ".join(changed) or "nothing"}')
        if run.use['roomSp'] != content_of('float', 20.0):
            self.report.finding(f'hold above the new limit: ours uses {readable("float", run.use["roomSp"])}, 20 expected')

        other, errors = apply(self.library, area, [(SETTINGS, 'nvs_set_blob', 'roomSp', content_of('float', 18.0).hex())], SPACES)
        again = bytearray(other)
        self.original_at(again, begin, 30)
        run = self.ours(entries_in(other), 30, title='hold and setpoint do not fit: ', allowed=HOLD_ENDS, clock=begin)
        left = [{name[1]: value for name, value in entries.items() if name[0] == HOLD or name == SETPOINT} for entries in (entries_in(bytes(again)), run.entries)]
        self.report.say(f'  hold 25 and setpoint 18: mode afterwards {[side["mode"][1].hex() for side in left]}, setpoint {[readable("float", side["roomSp"][1]) for side in left]} (original, ours)')
        if errors or left[0] != left[1]:
            self.report.finding(f'hold and setpoint do not fit: the original leaves {left[0]}, ours {left[1]}, errors {errors}')

    def too_high(self):
        """A restore in the original can leave a highest room setpoint of 35 and a setpoint of 33. Ours counts 30 and 21 on purpose and names both in the log (decision 59), but stores neither: the
        original finds its 35 and 33 again. Only what a person has saved in ours is different there."""
        highest, target = (SETTINGS, 'RoomSpMax'), SETPOINT
        area = original_storage(self.page, {**moving.TYPICAL, 'scheduleEn': False, 'RoomSpMax': 35, 'roomSp': 33.0})
        stored, before = entries_in(area), self.theirs(area)
        if stored.get(highest) != ('u8', bytes([35])) or stored.get(target) != ('blob', content_of('float', 33.0)):
            self.report.finding(f'the original has stored {stored.get(highest)} and {stored.get(target)}, not 35 and 33: this case shows nothing')
            return
        for title, seconds, changes in (('nobody saves anything, 3700 s', 3700, None), ('pidKp 15 saved in ours', 30, {'pidKp': content_of('float', 15.0)}),
                                        ('target 20 set in ours', 30, {'roomSp': content_of('float', 20.0)})):
            run = self.ours(stored, seconds, changes, title=f'35 and 33, {title}: ')
            use = [readable(kind, run.use[key]) for kind, key in (('u8', 'RoomSpMax'), ('float', 'roomSp'))]  # at the start, before anybody saves
            back, errors = apply(self.library, area, run.writes, moving.SPACES)
            after = self.theirs(back)
            unlike = [key for key, value in before.items() if key not in moving.LEARNED and after[key][1] != (changes or {}).get(key, value[1])]
            self.report.say(f'  35 and 33, {title}: ours uses {use[0]} and {use[1]}, in the log {", ".join(run.bad) or "nothing"}; the original afterwards {after["RoomSpMax"][1][0]} and '
                            f'{readable(*after["roomSp"])}, {len(before) - len(unlike)} of {len(before)} settings as before or as saved')
            if use != ['30', '21'] or not {'RoomSpMax', 'roomSp'} <= set(run.bad) or unlike or errors:
                self.report.finding(f'35 and 33, {title}: ours {use}, 30 and 21 expected, both named in the log; in the original other than expected: {unlike}, errors {errors}')
            if not changes:
                self.nothing_changed(f'35 and 33, {title}: ', stored, run, but=moving.LEARNED)
                found, _ = self.heats_to(back, 60)
                self.report.say(f'  the original runs 60 s on it: setpoint in use {found}')
                if found != 33.0:
                    self.report.finding(f'the original uses {found} after the way back, 33 expected')

    # A page with a password

    def login(self):
        """The original makes the stored form of a password itself. Ours has to use the same switch and text; it accepts the password if SHA-256 of salt and password is the second part."""
        without = original_storage(self.page, moving.TYPICAL)
        for password in 'a password', 'Pässwörter 32 bytes long or more: ' + 'x' * 30:
            self.page.load_from(without)  # afterwards the page wants the password
            answer = self.page.http('POST', '/save-config', {'webAuthEn': True, 'webAuthPass': password})
            self.page.save()
            area = bytes(self.page.flash)
            theirs = self.theirs(area)
            text = theirs['webAuthHash'][1].decode()
            fits = len(text) == 96 and hashlib.sha256(bytes.fromhex(text[:32]) + password.encode()).hexdigest() == text[32:]
            run = self.ours(entries_in(area), 60, title='password: ')
            flash, errors = apply(self.library, area, run.writes, moving.SPACES)
            again = self.theirs(flash)
            same = all(run.use[key] == theirs[key][1] == again[key][1] for key in ('webAuthEn', 'webAuthHash'))
            self.report.say(f'  password of {len(password.encode())} bytes: {answer!r:.60}, stored text {len(text)} characters, {"fits" if fits else "DOES NOT FIT"}; '
                            f'login {"on" if run.use["webAuthEn"] == bytes([1]) else "OFF"} in ours, {"the same" if same else "OTHER"} in the original afterwards')
            self.nothing_changed('password: ', entries_in(area), run)
            if not fits or not same or run.use['webAuthEn'] != bytes([1]) or errors or run.bad:
                self.report.finding(f'password of {len(password.encode())} bytes: {text[:8]}..., errors {errors}, not usable {run.bad}')

    # Limits that contradict each other (B86, decision 59)

    def limits(self):
        """The original takes a lowest setpoint above the highest. Both sides keep the setpoint in use as it is. A setpoint of 18.5: moved to either limit it would ask for another flow.
        The filter of the room value is switched off: that of the original starts at 0 degrees (B03) and would ask for the highest flow for minutes."""
        seconds = 60
        self.page.load_from(original_storage(self.page, {**moving.TYPICAL, 'roomSp': 18.5, 'scheduleEn': False, 'roomTempFilter': 1.0}))
        answer = self.page.http('POST', '/save-config', {'roomSpMin': 25, 'roomSpMax': 18})
        self.page.save()
        now = self.page.raw()
        self.report.say(f'  the original asked for 25 and 18 by the page\'s own request: {answer[0]}, {answer[2]!r:.60}; then {readable(*now["RoomSpMin"])} and {readable(*now["RoomSpMax"])}')
        area = bytes(self.page.flash)
        before, words = self.heats_to(area, seconds)
        run = self.ours(entries_in(area), seconds, title='limits 25 and 18: ')
        flash, errors = apply(self.library, area, run.writes, moving.SPACES)
        after, _ = self.heats_to(flash, seconds)
        flows = [self.asked(sent)[1][-1] for sent in (words, run.words)]
        self.report.say(f'  setpoint and last flow setpoint in {seconds} s: original {before} and {flows[0]}, ours {readable("float", run.use["roomSp"])} and {flows[1]}, setpoint of the original again {after}')
        others = [[(time, word) for time, word in sent if time < seconds * 1000 and word >> 16 & 0xFF != FLOW_SETPOINT] for sent in (words, run.words)]
        self.report.compare_words(*others, moving.room_value(run.use))
        self.nothing_changed('limits 25 and 18: ', entries_in(area), run)
        if before != after or before != 18.5 or run.use['roomSp'] != content_of('float', 18.5) or errors:
            self.report.finding(f'limits 25 and 18: setpoint 18.5 expected everywhere, errors {errors}')
        if abs(flows[0] - flows[1]) > NEARLY_K or not all(37 < flow < 56 for flow in flows):
            self.report.finding(f'limits 25 and 18: last flow setpoint {flows}, nearly the same on both sides expected, and between CH min and CH max')

    def flow_limits_pid(self):
        self.flow_limits(0, 'PID')

    def flow_limits_curve(self):
        self.flow_limits(1, 'curve')

    def flow_limits_constant(self):
        self.flow_limits(2, 'constant')

    def flow_limits(self, mode, name):
        """CH min above CH max, and both the same, in one mode, in a room that is too cold: what the boiler is asked for in the first 200 s."""
        seconds, boiler = 200, {OUTSIDE: FIVE_DEGREES}
        for lowest, highest in ((60, 45), (45, 45)):
            self.page.load_from(original_storage(self.page, {**moving.TYPICAL, 'scheduleEn': False, 'chLimit': 0.0, 'HeatingAlgo': mode, 'OutTempSrc': 1, 'manualSetpoint': 50.0}))
            answers = [self.page.http('POST', '/save-config', change)[0] for change in ({'chMin': lowest}, {'chMax': highest})]  # in this order the original takes 60 and 45
            self.page.save()
            now, area = self.page.raw(), bytes(self.page.flash)
            title = f'{name}, CH min {readable(*now["chMin"])}, CH max {readable(*now["chLimit"])}'
            unit = Original(bytearray(area))
            unit.temperature, unit.BOILER = moving.ROOM, {**unit.BOILER, **boiler}
            unit.run(seconds * 1000)
            theirs = self.asked(unit.words())
            unit.close()
            run = self.ours(entries_in(area), seconds, title=title + ': ', boiler=boiler)
            ours = self.asked(run.words)
            self.report.say(f'  {title} (page of the original: {answers})')
            for side, (heating, flows) in (('original', theirs), ('ours', ours)):
                self.report.say(f'    {side}: heating {heating}; flow {min(flows)} to {max(flows)}, last {flows[-1]}')
            if [theirs[0][-1][0], min(theirs[1]), max(theirs[1]), theirs[1][-1]] != [ours[0][-1][0], min(ours[1]), max(ours[1]), ours[1][-1]]:
                self.report.finding(f'{title}: not the same')

    @staticmethod
    def asked(words):
        """Each change of "heating on" as (on or off, ms), and all flow setpoints in the order they were sent."""
        heating, flows = [], []
        for time, word in words:
            number = word >> 16 & 0xFF
            if number == moving.STATUS:
                now = 'on' if word >> 8 & 1 else 'off'
                if not heating or heating[-1][0] != now:
                    heating.append((now, time))
            elif number == FLOW_SETPOINT:
                flows.append((word & 0xFFFF) / 256)
        return heating or [('never asked', 0)], flows or [0.0]

    def heats_to(self, area, seconds):
        """Setpoint in use of the original, and what it sends in this time."""
        unit = Original(bytearray(area))
        unit.temperature = moving.ROOM
        unit.run(seconds * 1000)
        found = struct.unpack('<f', unit.raw()['roomSp'][1])[0], unit.words()
        unit.close()
        return found

    def original_at(self, area, unix, seconds):
        """The target in use of the original after this time. What it writes goes into `area` if that is a bytearray."""
        unit = Original(area if isinstance(area, bytearray) else bytearray(area), wifi=True)
        unit.temperature, unit.unix = moving.ROOM, unix
        unit.run(seconds * 1000)
        target = unit.raw()['roomSp'][1]
        unit.close()
        return target

    def with_hold(self, area, unix, minutes):
        """The storage of the original after a boost has begun at this time."""
        flash = bytearray(area)
        unit = Original(flash, wifi=True)
        unit.temperature, unit.unix = moving.ROOM, unix - 10
        unit.run(10000)
        unit.request('/hold', 'POST', f'{{"mode":"boost","minutes":{minutes}}}'.encode())
        unit.run(8000)  # the original stores the target of the hold 5 s later; a hold with another target than its own ends in ours at the start (spec 03b, 4.5)
        unit.close()
        self.report.say(f'  the original begins a hold of {minutes} min: ' + ', '.join(f'{key} {value[1].hex()}' for (space, key), value in entries_in(bytes(flash)).items() if space == HOLD))
        return bytes(flash)

    def targets(self, title, wanted, theirs, runs):
        """The setpoint that is stored at the end of each run."""
        found = [run.entries[SETPOINT][1] for run in runs]
        shown = ', '.join(readable('float', value) for value in found)
        self.report.say(f'  setpoint 22.5 by hand; {title}: ours {shown}' + (f', original {", ".join(readable("float", value) for value in theirs)}' if theirs else ''))
        if found != [content_of('float', value) for value in wanted] or (theirs and theirs != found):
            self.report.finding(f'{title}: {wanted} expected')

    # Resets on both sides

    def resets(self):
        with open(OUR_ENTRIES, encoding='utf-8') as file:
            others = re.findall(r'string_view k\w+ = "(\w+)"', file.read())
        nvs, (own, errors) = self.full, apply(self.library, self.own_area(OWN_VALUES), [(OWN_AREA + 'ot3', 'nvs_set_u8', key, 1) for key in others], OWN_SPACES)
        if errors or not others:
            self.report.finding(f'our other entries {others} cannot be stored: {errors}')
        defaults = self.theirs(BLANK)
        run = self.ours({**entries_in(nvs), **entries_in(own, OWN_AREA)}, 8, {'*': b''})
        areas = [apply(self.library, area, run.writes, spaces) for area, spaces in ((nvs, SPACES), (own, OWN_SPACES))]
        for _, errors in areas:
            for error in errors:
                self.report.finding(f'reset in ours: {error}')
        reset_nvs = areas[0][0]
        theirs, ours = self.theirs(reset_nvs), self.ours({**entries_in(reset_nvs), **{key: value for key, value in run.entries.items() if key[0] in OWN_SPACES}})
        fresh = self.ours({}).use
        self.compare('reset in ours, then the original', theirs, {key: value[1] for key, value in moving.with_start_values(defaults).items()})
        self.compare('reset in ours, then ours', {key: ('blob', value) for key, value in fresh.items()}, ours.use)
        left = {key for space, key in run.entries if space in OWN_SPACES} - OWN_VALUES.keys()  # those are settings, compared above
        self.report.say(f'  of our other entries {", ".join(others)} the reset leaves: {", ".join(sorted(left)) or "nothing"}')
        if left != STAYS & set(others):
            self.report.finding(f'reset in ours: {sorted(left)} left in our own area, {sorted(STAYS & set(others))} expected')

        self.page.load_from(nvs)
        status, _, answer = self.page.http('POST', '/reset-config', {})
        self.page.save()
        reset_nvs = bytes(self.page.flash)
        self.report.say(f'  the original resets its settings: {status} {answer}')
        theirs, ours = self.theirs(reset_nvs), self.ours({**entries_in(reset_nvs), **entries_in(own, OWN_AREA)}, 30)
        self.compare('reset in the original, then ours', theirs, ours.use)
        for key, value in OWN_VALUES.items():
            if ours.use[key] != value:
                self.report.finding(f'reset in the original: {key} of ours is not there any more')
        self.report.say('  our own settings after the reset in the original: ' + ', '.join(f'{key} {ours.use[key].hex()}' for key in OWN))

    def own_area(self, values):
        """The bytes of `nvs1` after ours has saved these."""
        start_own_area(self.library, BLANK)
        area, errors = apply(self.library, bytes(self.library.flash), self.ours({}, 0, values).writes, OWN_SPACES)
        if errors:
            self.report.finding(f'our own area: {errors}')
        return area

    def compare(self, title, theirs, ours):
        differing = {key: (value, ours.get(key)) for key, value in theirs.items() if ours.get(key) != value[1]}
        self.report.say(f'  {title}: {len(theirs) - len(differing)} of {len(theirs)} settings as expected')
        for key, ((kind, wanted), found) in differing.items():
            self.report.finding(f'{title}, {key}: {readable(kind, wanted)} expected, {readable(kind, found)} found')

    # Storage of an older version: keys are missing

    def missing(self):
        nvs = entries_in(self.full)
        both = 0
        for name in nvs:
            space, key = name
            self.library.boot(self.full, space)
            if self.library.set_entry(key, 'nvs_erase_key', None):
                self.report.finding(f'{key} cannot be removed')
            theirs = self.theirs(bytes(self.library.flash))
            ours = self.ours({other: value for other, value in nvs.items() if other != name})
            differing = [other for other, value in theirs.items() if ours.use[other] != value[1]]
            both += not differing and not ours.bad
            for other in differing:
                self.report.finding(f'without {key}, {other}: original {readable(*theirs[other])}, ours {readable(theirs[other][0], ours.use[other])}')
            if ours.bad:
                self.report.finding(f'without {key}: ours does not take {ours.bad}')
        self.report.say(f'  each of {len(nvs)} keys missing once: {both} times all 100 settings in use are the same')
        self.compare('all missing', moving.with_start_values(self.theirs(BLANK)), self.ours({}).use)

    # Bad values

    def bad_1(self):
        self.bad(1)

    def bad_2(self):
        self.bad(2)

    def bad_3(self):
        self.bad(3)

    def bad(self, part):
        settings = self.theirs(self.full)
        chosen = sorted(set(settings) - {'OtaMark'})[part - 1::BAD_PARTS]  # a text in OtaMark starts a download
        stored = entries_in(self.full)
        number = {'bool': [2, 255], 'u8': [0, 100, 128, 255], 'i32': [0, -1, 7, 256, 65536, 2 ** 31 - 1, -2 ** 31]}
        floats = [0.0, -1.0, 1000.0, 1e39, float('-inf'), float('nan'), -1000.0, 1e-30]
        texts = [b'', b'?', b'\xff\xfe\x01', b'x' * 300, b'{"mo":[', b'null']
        tried = 0
        for key in chosen:
            kind = settings[key][0]
            kind_stored = {'bool': 'u8', 'float': 'blob'}.get(kind, kind)
            if kind == 'float':
                values = [struct.pack('<f', value) if abs(value) < 1e38 or value != value or value < 0 else b'\0\0\x80\x7f' for value in floats]
                values += [b'\0\0', bytes(8)]
            elif kind == 'str':
                values = texts
            else:
                values = [value.to_bytes(4 if kind == 'i32' else 1, 'little', signed=kind == 'i32') for value in number[kind]]
            cases = [(kind_stored, value) for value in values]
            cases += [('u8', b'\1') if kind_stored != 'u8' else ('str', b'1'), ('str', b'12') if kind_stored != 'str' else ('blob', b'12')]
            replaced = []
            for case in cases:
                tried += 1
                self.bad_value(key, kind, case, stored, replaced)
            if replaced:
                self.report.say(f'  {key}: the original uses, ours replaces: {"; ".join(replaced)}')
        self.report.say(f'  part {part} of {BAD_PARTS}, {len(chosen)} of {len(settings) - 1} settings: {tried} bad values tried; ours uses something else for {self.reasons.total()} of them: '
                        + '; '.join(f'{count} x {reason}' for reason, count in self.reasons.items()))

    def bad_value(self, key, kind, case, stored, replaced):
        """Ours has to use the value as the original does, or its default, and then name the key in the log. It must go on, and stay within the limits."""
        stored_kind, content = case
        self.library.boot(self.full, SETTINGS)
        self.library.set_entry(key, 'nvs_erase_key', None)
        error = self.set_raw(key, stored_kind, content)
        if error:
            self.report.finding(f'{key} = {content[:12]!r}: the test cannot store it, error {error:#x}')
            return
        theirs = self.theirs(bytes(self.library.flash))
        ours = self.ours({**stored, (SETTINGS, key): (stored_kind, content + b'\0' if stored_kind == 'str' else content)}, 20)  # the storage counts the end of a text
        shown = f'{stored_kind} {content[:12].hex() or "empty"}'
        for other, (other_kind, value) in theirs.items():
            if ours.use[other] == value:
                continue
            text = f'{shown} (original {readable(other_kind, value)}, ours {readable(other_kind, ours.use[other])}{"" if key in ours.bad else ", NOT in the log"})'
            if other != key:
                self.report.finding(f'{key} = {text} changes {other}')
            elif reason := self.may_replace(key, value, ours):
                replaced.append(text)
                self.reasons[reason] += 1
            else:
                self.report.finding(f'{key} = {text}: neither the value of the original nor our default with the key in the log')
        if len(ours.words) < 38:
            self.report.finding(f'{key} = {shown}: only {len(ours.words)} words in 20 s')
        for time, word in ours.words:
            if word >> 16 & 0xFF == FLOW_SETPOINT and (word & 0xFFFF) / 256 > HIGHEST_FLOW_C:
                self.report.finding(f'{key} = {shown}: flow setpoint {(word & 0xFFFF) / 256} at {time} ms')

    def may_replace(self, key, theirs, ours):
        """The reason if ours may use something else than the original. None: it may not."""
        if key == 'roomSp' and key in ours.bad:
            value, used = (struct.unpack('<f', content)[0] for content in (theirs, ours.use[key]))
            lowest, highest = ours.use['RoomSpMin'][0], ours.use['RoomSpMax'][0]  # whole degrees in one byte
            if value <= HIGHEST_ROOM_C and used == min(max(value, lowest), highest):
                return 'roomSp: the nearer limit, key in the log, the entry stays (decision 59)'
        if key not in ours.bad:
            return None
        if key == 'dhwMode':
            return 'dhwMode unknown: off, key in the log (decision 59)' if ours.use[key] == b'off' else None
        if not self.defaults:
            somebody_heated = {(SETTINGS, 'chMin'): ('blob', content_of('float', 0.0))}  # without it the PID gets its start values
            self.defaults = run_ours(self.program, self.folder, somebody_heated, 0).use
        return 'our default, key in the log (decision 59)' if ours.use[key] == self.defaults[key] else None

    def set_raw(self, key, kind, content):
        if kind == 'str':
            cpu = self.library.s
            cpu.wb(self.library.buf, content + b'\0')
            return cpu.call(0x420A2C28, self.library.h, self.library.cs(key), self.library.buf)
        if kind == 'blob':
            return self.library.set_entry(key, 'nvs_set_blob', content.hex())
        return self.library.set_entry(key, {'u8': 'nvs_set_u8', 'i32': 'nvs_set_i32'}[kind], int.from_bytes(content, 'little'))

    # Power cuts

    def cuts(self):
        for title, nvs, own, run in self.savings():
            self.cut_everywhere(title, nvs, own, run)

    def cuts_house(self):
        """The same writes and cuts with the storage library of the build for the house: here no value may be lost (B166)."""
        program = os.path.normpath(os.path.join(os.path.dirname(self.program), '../update/storage_cuts'))
        if not os.path.exists(program):
            self.report.finding(f'{program} is not built')
            return
        moving.name_program(program)
        for title, nvs, own, run in self.savings():
            writes = self.with_erases(run, {**entries_in(nvs), **entries_in(own, OWN_AREA)})
            cuts = [self.cut_in_house_library(program, title, area, [write for write in writes if write[0] in spaces], spaces) for area, spaces in ((nvs, SPACES), (own, OWN_SPACES))]
            self.demand_cuts(title, writes, sum(cuts))

    def cut_in_house_library(self, program, title, area, writes, spaces):
        files = [os.path.join(self.folder, name) for name in ('cuts-area.bin', 'cuts-writes.txt', 'cuts-result.bin')]
        with open(files[0], 'wb') as file:
            file.write(area)
        with open(files[1], 'w', encoding='ascii') as file:
            file.writelines(f'{spaces[space]} {call} {key} {in_hex(call, value)}\n' for space, call, key, value in writes)
        subprocess.run([program, *files], check=True)
        with open(files[2], 'rb') as file:
            results = file.read()
        prefix, old, new, cuts = OWN_AREA if spaces is OWN_SPACES else '', None, entries_in(area, OWN_AREA if spaces is OWN_SPACES else ''), 0
        for at in range(0, len(results), 16 + NVS_SIZE):
            number, step, way, error = struct.unpack_from('<4i', results, at)
            found = entries_in(results[at + 16:at + 16 + NVS_SIZE], prefix)
            if step == 0:
                old, new = new, found
            cuts += step > 0
            if error or found not in (old, new):
                self.report.finding(f'{title}, {writes[number][2]}, step {step}, way {way}: {error=:#x}, neither old nor new')
        self.report.say(f'  {title}: {len(writes)} entries written into {"nvs1" if spaces is OWN_SPACES else "nvs"}, {cuts} power cuts')
        return cuts

    def demand_cuts(self, title, writes, cuts):
        if cuts < len(writes) or not writes:
            self.report.finding(f'{title}: {len(writes)} writes and only {cuts} power cuts, nothing was checked')

    def savings(self):
        """What is saved at once: title, both areas before it, the run of ours with its writes."""
        nvs, own = self.full, self.own_area(OWN_VALUES)
        before = {**entries_in(nvs), **entries_in(own, OWN_AREA)}
        changed = {key: moving.other_value(key, kind, content) for key, (kind, content) in self.theirs(nvs).items() if key != 'OtaMark'}
        floor_as_chosen = {'pidFloor': content_of('float', 41.0), 'chMin': content_of('float', 0.0)}
        for title, changes in (('"Use as PID floor"', floor_as_chosen), ('every setting changed', {**changed, 'pidFloor': content_of('float', 41.0)}), ('reset', {'*': b''})):
            run = self.ours(before, 0, changes)
            yield title, nvs, own, run
        leaving = [(OWN_AREA + 'ot3-update', 'nvs_set_u8', 'visit', 1), (OWN_AREA + 'ot3-update', 'nvs_set_blob', 'last', '5a' * 88)]
        yield '"Go back" is noted', nvs, own, run._replace(writes=leaving, entries=None)

    def cut_everywhere(self, title, nvs, own, run):
        """The power goes at every write and erase of the flash, in three ways. Then both areas have to open, and every entry is the old or the new one.

        One exception is ESP-IDF's own (nvs_page.cpp, "check that last item is not duplicate"), so it is the same in the original: if the old blob lies on the same page and
        the power goes after the data of the new one and before its index, both are gone at the next start, and the setting has its default. All numbers with a fraction are blobs.
        Here both sides run the original's library; our house build has Espressif's correction of it (firmware/patches/nvs_interrupted_update.patch)."""
        areas, spaces = {'nvs': nvs, 'nvs1': own}, {'nvs': SPACES, 'nvs1': OWN_SPACES}
        writes = self.with_erases(run, {**entries_in(nvs), **entries_in(own, OWN_AREA)})
        states, cuts, gone, order = set(), 0, collections.Counter(), [space for space, *_ in writes]
        if any(a not in OWN_SPACES and b in OWN_SPACES for a, b in zip(order, order[1:])):
            self.report.say(f'  {title}: ours does not write all of `nvs1` first')
        for number, write in enumerate(writes):
            place = 'nvs1' if write[0] in OWN_SPACES else 'nvs'
            now = areas[place]
            old = entries_in(now)
            done, errors = self.one(now, write, spaces[place])
            if errors:
                self.report.finding(f'{title}: {errors}')
            new, steps = entries_in(done), self.library.ops
            for step in range(1, steps + 1):
                for mode in ('before', 'half', 'garbage'):
                    cuts += 1
                    self.one(now, write, spaces[place], step, mode)
                    broken = bytes(self.library.flash)
                    error = start_own_area(self.library, broken) if place == 'nvs1' else self.library.boot(broken)[0]
                    found = entries_in(bytes(self.library.flash))
                    if not error and write[1] == 'nvs_set_blob' and found == {name: value for name, value in old.items() if name != (spaces[place][write[0]], write[2])}:
                        gone[write[2]] += 1
                    elif error or found not in (old, new):
                        self.report.finding(f'{title}, {write[2]}, cut {mode} step {step} of {steps}: {error=:#x}, neither old nor new')
                    states.add((number, found == new and new != old))
            areas[place] = done
        self.demand_cuts(title, writes, cuts)
        self.report.say(f'  {title}: {len(writes)} entries written, {cuts} power cuts, {len(states)} different states after them, each one "the first entries new, the rest old"'
                        + (f', but after {sum(gone.values())} cuts the entry being written was gone: {", ".join(sorted(gone)[:8])}' if gone else ''))
        self.report.say('  Both areas with the storage library of the original: this shows the order in which ours writes, not our build with Espressif\'s correction (B166)')

    def one(self, area, write, spaces, step=None, mode=None):
        space, call, key, value = write
        self.library.boot(area, spaces[space])
        self.library.ops, self.library.cut, self.library.mode = 0, step, mode
        try:
            error = self.library.set_entry(key, call, value)
        except Cut:
            return None, None
        return bytes(self.library.flash), [f'{key}: {error:#x}'] if error else []

    @staticmethod
    def with_erases(run, before):
        """nvs_erase_all is not in the trace: what is gone at the end was erased."""
        writes = list(run.writes)
        if run.entries is not None:
            named = {(space, key) for space, _, key, _ in writes}
            writes += [(space, 'nvs_erase_key', key, None) for space, key in before.keys() - run.entries.keys() - named if space in SPACES or space in OWN_SPACES]
        return writes


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    program, folder = sys.argv[1:3]
    moving.skip_without(program)
    moving.name_program(program)
    os.makedirs(folder, exist_ok=True)
    cases = Cases(program, folder)
    for name in sys.argv[3:] or CASES:
        cases.report.say(f'{name}:')
        getattr(cases, name)()
    sys.exit(cases.report.end())


if __name__ == '__main__':
    main()
