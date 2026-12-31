"""F11, cases of moving_cases.py: the original's storage area is full to the last place, or nearly. Ours starts on it, saves, and the original comes back.

Here the storage library of the house build works on the real bytes of both areas (tests/device/real_area.h), so ours is refused what it would be refused on the unit. The original's side is its own library.
A place is an entry of 32 bytes; 504 of 630 can be used, because the library keeps one page free. The storages are made with the original's library; what fills them up are numbers in a name space of a stranger."""
import os

import moving
from moving import FULL, OWN_AREA, OWN_SPACES, content_of, readable, with_start_values
from moving_original import NVS_SIZE, Original
from nvs_area import read_area

BLANK = b'\xff' * NVS_SIZE
PLACES, FULL_ERROR = 504, 0x1105
STRANGER = 'stranger'
NETWORK = {'sta.ssid': (8).to_bytes(4, 'little') + b'made-up.'.ljust(32, b'\0'), 'sta.pswd': b'not-a-secret'.ljust(65, b'\0')}  # as in unit_moving.py
RADIO_OF_A_START = 'opmode', 'ap.sndchan'  # what the Wi-Fi library of the original writes at its first start; and it opens the name space `misc`. Without that name the original restarts for ever on a full storage.
# `wifi-recover` is opened by the original itself. So a unit that has run has all of this, and a start needs no new place.
HOLD_OF_A_START = (('mode', 'nvs_set_u8', 0), ('temp', 'nvs_set_blob', '0000b841'), ('revert', 'nvs_set_blob', '0000a841'), ('until', 'nvs_set_i64', 0), ('start', 'nvs_set_i64', 0), ('pend', 'nvs_set_u32', 0))
SAVED = {'pidKp': content_of('float', 15.0), 'DispActBright': bytes([99]), 'mqttIp': b'192.0.2.99', 'chMin': content_of('float', 0.0), 'HaStatePeriod': bytes([30])}
SECONDS = 60


def entries_of(area, prefix=''):
    return {(prefix + entry.space, entry.key): (entry.kind, entry.content) for entry in read_area(area)[0]}


class Brim:
    """Needs of Cases: report, library, page, ours(), theirs(), nothing_changed()."""

    def filled(self, area, left, hold=True):
        """`area` with what the Wi-Fi library stores and, if wanted, the entries of the hold; then filled up until only `left` places are free."""
        self.library.boot(area)
        errors = [self.library.open('nvs.net80211'), *(self.library.set_entry(key, 'nvs_set_blob', content.hex()) for key, content in NETWORK.items()),
                  *(self.library.set_entry(key, 'nvs_set_u8', 1) for key in RADIO_OF_A_START), self.library.open('misc'), self.library.open('wifi-recover')]
        if hold:
            errors += [self.library.open('ot-hold'), *(self.library.set_entry(key, call, value) for key, call, value in HOLD_OF_A_START)]
        errors.append(self.library.open(STRANGER))
        number = 0
        while (error := self.library.set_entry(f'n{number}', 'nvs_set_u8', number & 0xFF)) == 0:
            number += 1
        errors += [self.library.set_entry(f'n{i}', 'nvs_erase_key', None) for i in range(left)]
        filled = bytes(self.library.flash)
        used = read_area(filled)[2]['used']
        if any(errors) or error != FULL_ERROR or used != PLACES - left:
            self.report.finding(f'the storage cannot be filled: {errors}, last error {error:#x}, {used} places used: this case shows nothing')
        return filled

    def brim_0(self):
        """The usual household, and not one free place. The storage is left for unit_moving.py, which starts the whole images on it."""
        area = self.filled(self.typical_storage(), 0)
        with open(os.path.join(self.folder, 'brim-0.bin'), 'wb') as file:
            file.write(area + BLANK)
        self.on_full('no place free', area)

    def brim_1(self):
        """One place: a small number can be saved, a number with a fraction (three places) cannot."""
        self.on_full('1 place free', self.filled(self.typical_storage(), 1))

    def brim_3(self):
        self.on_full('3 places free', self.filled(self.typical_storage(), 3))

    def brim_6(self):
        self.on_full('6 places free', self.filled(self.typical_storage(), 6))

    def brim_old(self):
        """Filled up before the original of today, which has a hold, was ever there: even the name space of the hold has no room."""
        self.on_full('no hold and no place for one', self.filled(self.typical_storage(), 0, hold=False))

    def brim_radio(self):
        """What the original itself leaves with every setting used and all 84 entries of the Wi-Fi library (`overcrowded`), and the same with only those that a network needs (`crowded`)."""
        for title, every_entry in (('every setting and every entry of the radio', True), ('every setting, 455 places', False)):
            self.library.boot(BLANK)
            self.library.set_entry('mqttIdTopics', 'nvs_set_u8', 1)
            self.library.open('ot-hold')
            for entry in HOLD_OF_A_START:
                self.library.set_entry(*entry)
            self.library.add_radio(every_entry)
            self.page.load_from(bytes(self.library.flash))
            self.page.http('POST', '/upload-config', FULL)
            self.page.save()
            self.on_full(title, bytes(self.page.flash))

    def brim_long(self):
        """The full storage for more than an hour: the learned values are due then."""
        area = self.filled(self.typical_storage(), 0)
        run = self.ours({}, 3700, title='3700 s: ', areas={'nvs': area, 'nvs1': BLANK})
        self.same_entries('3700 s: ', entries_of(area), run)
        self.report.say(f'  3700 s: {len(run.words)} words, {sum(change.area == "nvs" for change in run.flash)} changes of the original\'s area; asked for and refused or without a change: {self.wrote}')
        if run.areas['nvs'] != area:
            self.report.finding('3700 s: the bytes of the original\'s area are not the same')

    def brim_reset(self):
        """A reset of the settings on the full storage. The original writes defaults over the old values, and that needs a free place; ours erases them (B191)."""
        area = self.filled(self.typical_storage(), 0)
        defaults = {key: content for key, (_, content) in self.theirs(BLANK).items()}
        old = {key for key, (_, content) in self.theirs(area).items() if content != defaults[key]}
        self.page.load_from(area)
        answer = self.page.http('POST', '/reset-config', {})
        self.page.save()
        kept = self.not_default(bytes(self.page.flash), defaults)
        self.report.say(f'  the original resets: {answer[0]} {answer[2]}, after a restart {len(kept)} of {len(old)} changed settings still have their old value')
        areas = {'nvs': area, 'nvs1': self.own_area({key: content_of(*value) for key, value in moving.OWN.items()})}
        run = self.ours({}, 0, {'*': b''}, title='reset: ', areas=areas)
        again = self.ours({}, 0, title='reset, next start: ', areas=run.areas)
        fresh = self.ours({}).use
        ours = {key for key, content in fresh.items() if again.use[key] != content}
        back = self.not_default(again.areas['nvs'], {key: content for key, (_, content) in with_start_values(self.theirs(BLANK)).items()})
        self.report.say(f'  ours resets: {len(run.refused)} settings refused, {sum(change.area == "nvs" for change in run.flash)} changes of the original\'s area; after a restart {len(ours)} still have their old value, back in the original {len(back)}')
        if ours or back or run.refused:
            self.report.finding(f'reset: old in ours {ours}, old in the original after it {back}, refused {run.refused}')
        lost = {name for name in entries_of(area).keys() - entries_of(again.areas['nvs']).keys() if name[0] != 'ot-thermostat'}
        if lost:
            self.report.finding(f'reset: gone, but no setting: {lost}')
        self.cut_flash('reset: ', run, areas, old)

    def not_default(self, area, defaults):
        return {key for key, (_, content) in self.theirs(area).items() if content != defaults[key]}

    def brim_login(self):
        """The first password, saved with 0 to 6 free places: the switch needs one, the text five. A switch without its text locks everybody out of the page of the original (B23, B190)."""
        typical = self.typical_storage()
        text = b'0123456789abcdef' * 6  # nobody has to know the password here
        for left in 0, 1, 4, 5, 6:
            area = self.filled(typical, left)
            areas = {'nvs': area, 'nvs1': BLANK}
            run = self.ours({}, 0, {'webAuthEn': b'\1', 'webAuthHash': text}, title='login: ', areas=areas)
            self.page.load_from(area)
            self.page.http('POST', '/upload-config', {'webAuthEn': True, 'webAuthHash': text.decode()})
            self.page.save()
            after_ours, without_us = (self.is_locked(area) for area in (run.areas['nvs'], bytes(self.page.flash)))
            self.report.say(f'  first password with {left} places free: ours refuses and names {", ".join(run.refused) or "nothing"}; back in the original its page is {"LOCKED FOR EVERYBODY" if after_ours else "usable"}, '
                            f'without us {"LOCKED FOR EVERYBODY" if without_us else "usable"}')
            if after_ours or (left < 6) != ('webAuthEn' in run.refused):
                self.report.finding(f'login, {left} places free: back in the original its page is {"locked" if after_ours else "usable"}; refused {run.refused}')
            self.cut_flash(f'login, {left} places free: ', run, areas, {'webAuthEn', 'webAuthHash'})

    def is_locked(self, area):
        settings = self.theirs(area)
        answer = self.page.http('POST', '/save-config', {})
        return str(answer[0]).startswith('401') and len(settings['webAuthHash'][1]) != 96

    def typical_storage(self):
        self.page.load_from(BLANK)
        self.page.http('POST', '/upload-config', {**moving.TYPICAL, 'scheduleEn': False})
        self.page.save()
        return bytes(self.page.flash)

    # One storage

    def original_on(self, area):
        """60 s of the original: settings in use, words, its storage afterwards."""
        flash = bytearray(area)
        unit = Original(flash, wifi=True)
        unit.temperature = moving.ROOM
        unit.run(SECONDS * 1000)
        if unit.ended:
            self.report.finding(f'the original: {unit.ended} at {unit.now()} ms')
        found = unit.raw(), [word for word in unit.words() if word[0] < SECONDS * 1000], bytes(flash)
        unit.close()
        return found

    def original_saves(self, area):
        """The same settings saved by the original on this storage: which of them has it after a restart?"""
        kinds = self.page.load_from(area) and self.page.raw()
        self.page.http('POST', '/upload-config', {key: moving.as_json(kinds[key][0], content) for key, content in SAVED.items()})
        self.page.save()
        after = self.theirs(bytes(self.page.flash))
        return {key for key, content in SAVED.items() if after[key][1] == content}

    def on_full(self, title, area):
        use = read_area(area)[2]
        self.report.say(f'  {title}: {use["used"]} of {PLACES} places used, {use["erased"]} to be cleaned')
        title += ': '
        theirs, their_words, their_area = self.original_on(area)
        before = entries_of(area)

        # 1. The first start of ours
        first = self.ours({}, SECONDS, title=title, areas={'nvs': area, 'nvs1': BLANK})
        if any(first.errors.values()):
            self.report.finding(f'{title}start of the areas: {first.errors}')
        self.report.compare_use(theirs, first.use)
        self.report.compare_words(their_words, [word for word in first.words if word[0] < SECONDS * 1000], moving.room_value(first.use))
        self.same_entries(title, before, first)
        touched = [change for change in first.flash if change.area == 'nvs']
        self.report.say(f'    first start of ours: {len(touched)} changes of the original\'s area, bytes {"the same" if first.areas["nvs"] == area else "NOT the same"}; the original in the same time: '
                        f'bytes {"the same" if their_area == area else "not the same"}; key not usable: {", ".join(first.bad) or "none"}')

        # 2. The power goes at every change of the flash in this start
        self.cut_flash(title + 'first start, ', first, {'nvs': area, 'nvs1': BLANK}, set())

        # 3. A person saves, ours starts again
        own = moving.OWN and {key: content_of(*value) for key, value in moving.OWN.items()}
        run = self.ours({}, 0, {**SAVED, **own}, title=title, areas=first.areas)
        by_original = self.original_saves(area)
        saved = {key for key in SAVED if key not in run.refused}
        self.report.say(f'    saved in ours: {", ".join(sorted(saved)) or "nothing"} of {len(SAVED)}, refused and named: {", ".join(run.refused) or "nothing"}; the original by itself saves {", ".join(sorted(by_original)) or "nothing"}')
        if refused_own := set(run.refused) & own.keys():
            self.report.finding(f'{title}settings of our own are refused: {refused_own}')
        again = self.ours({}, SECONDS, title=title, areas=run.areas)
        for key, content in {**{key: first.use[key] for key in first.use}, **{key: SAVED[key] for key in saved}, **own}.items():
            if again.use[key] != content:
                self.report.finding(f'{title}after a restart of ours, {key}: {content.hex()[:40]} expected, {again.use[key].hex()[:40]} found, {"refused" if key in run.refused else "NOT named as refused"}')
        self.cut_flash(title + 'saving, ', run, first.areas, set(SAVED))

        # 4. The original comes back
        expected = {key: SAVED[key] if key in saved else content for key, (_, content) in theirs.items()}
        back, words, _ = self.original_on(again.areas['nvs'])
        unlike = [key for key, content in expected.items() if back[key][1] != content]
        same_words = [word for _, word in words] == [word for _, word in their_words]
        saves_now = self.original_saves(again.areas['nvs'])
        self.report.say(f'    back: {len(expected) - len(unlike)} of {len(expected)} settings as they were or as saved in ours, words {"the same as without us" if same_words else "others"}, bytes '
                        f'{"the same as before ours" if again.areas["nvs"] == area else "not the same"}; it saves {", ".join(sorted(saves_now)) or "nothing"}')
        if unlike or not saved and not same_words:
            self.report.finding(f'{title}back: {[(key, readable(*back[key])) for key in unlike]}, same words: {same_words}')
        if by_original - saves_now:
            self.report.finding(f'{title}back: the original cannot save {by_original - saves_now} any more, before ours it could')
        lost = [name for name in before if name not in entries_of(again.areas['nvs']) and name != ('ot-thermostat', 'chMin')]  # saved as 0, its default: without a place its entry goes (B191)
        if lost:
            self.report.finding(f'{title}gone from the original\'s area: {lost}')

    def same_entries(self, title, before, run):
        after = entries_of(run.areas['nvs'])
        for name in sorted(before.keys() | after.keys()):
            if before.get(name) != after.get(name) and name[1] != 'mqttIdTopics':
                self.report.finding(f'{title}{name[0]}/{name[1]}: {before.get(name)} has become {after.get(name)}')

    def cut_flash(self, title, run, areas, changing):
        """The flash as every possible power cut leaves it: before a change, after its first half, or with some bits. Both sides have to open it and find each entry old or new."""
        states = {name: bytearray(content) for name, content in areas.items()}
        old = {**entries_of(areas['nvs']), **entries_of(areas['nvs1'], OWN_AREA)}
        new = {**entries_of(run.areas['nvs']), **entries_of(run.areas['nvs1'], OWN_AREA)}
        cuts, gone, seen = 0, set(), set()
        order = sorted(run.flash)
        chosen = self.worth_a_cut(order)
        for number, change in enumerate(order):
            for way in ('before', 'half', 'bits') if number in chosen else ():
                broken = {name: bytearray(content) for name, content in states.items()}
                self.change(broken[change.area], change, way)
                cut = {name: bytes(content) for name, content in broken.items()}
                cuts += 1
                if tuple(cut.values()) in seen:
                    continue
                seen.add(tuple(cut.values()))
                where = f'{title}cut {way} change {change.number} in {change.area}: '
                after = self.ours({}, 0, title=where, areas=cut)
                if any(after.errors.values()):
                    self.report.finding(f'{where}{after.errors}')
                self.old_or_new(where + 'ours, ', old, new, {**entries_of(after.areas['nvs']), **entries_of(after.areas['nvs1'], OWN_AREA)}, changing, None)
                error = self.library.boot(cut['nvs'])
                if any(error):
                    self.report.finding(f'{where}the original cannot open its area: {error}')
                theirs = entries_of(bytes(self.library.flash))
                self.old_or_new(where + 'original, ', old, new, theirs, changing, gone)
                if theirs.get(('ot-thermostat', 'webAuthEn'), (0, b''))[1] == b'\1' and ('ot-thermostat', 'webAuthHash') not in theirs:
                    self.report.finding(f'{where}the page of the original is locked for everybody')
            self.change(states[change.area], change, 'all')
        if {name: bytes(content) for name, content in states.items()} != run.areas:
            self.report.finding(f'{title}the changes of the flash do not lead to its end: the cuts show nothing')
        self.report.say(f'    {title.split(": ")[-1]}power cuts: {cuts} at {len(chosen)} of the changes, {sum(change.area == "nvs" for change in run.flash)} of {len(run.flash)} changes in the original\'s area'
                        + (f'; gone in the original\'s library only (B166): {", ".join(sorted(gone))}' if gone else ''))

    @staticmethod
    def worth_a_cut(changes):
        """Numbers of the changes at which the power goes. When the library moves a page it copies up to 125 entries in the same way: of those every tenth is enough. All others, and the neighbours of each erase and
        of each state of a page (its first 32 bytes), are taken."""
        marks = [number for number, change in enumerate(changes) if not change.content or change.at % 4096 < 32]
        near = {number + step for number in marks for step in range(-6, 7)}
        return {number for number in range(len(changes)) if len(changes) <= 40 or number in near or number % 10 == 0 or number >= len(changes) - 12}

    @staticmethod
    def change(flash, change, way):
        done = {'before': 0, 'half': change.size // 2, 'bits': change.size // 2, 'all': change.size}[way]
        if change.content:
            flash[change.at:change.at + done] = bytes(a & b for a, b in zip(flash[change.at:change.at + done], change.content))
        elif way == 'bits':
            flash[change.at:change.at + change.size] = bytes(byte | 0xA5 for byte in flash[change.at:change.at + change.size])
        else:
            flash[change.at:change.at + done] = b'\xff' * done

    def old_or_new(self, where, old, new, found, changing, gone):
        """`gone`: takes the settings that the original's library loses at a cut (B166); None: none may be lost."""
        ours_too = any(name[0] in OWN_SPACES for name in found)
        for name in {*old, *new, *found}:
            if name[0].startswith(OWN_AREA) and not ours_too or found.get(name) in (old.get(name), new.get(name)):
                continue
            if gone is not None and name[1] in changing and name not in found:
                gone.add(name[1])
                continue
            self.report.finding(f'{where}{name[0]}/{name[1]}: {found.get(name)}, neither old {old.get(name)} nor new {new.get(name)}')
