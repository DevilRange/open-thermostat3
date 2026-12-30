"""Update from a file (docs/features/F08-update-from-file.md): requests of section 9, checks of section 3, and files to try them with.

The rules are those of the document, word for word, because the firmware part is written from the same text.
"""

import hashlib
import ipaddress
import json
import re
import struct
from datetime import datetime
from urllib.parse import parse_qs, urlsplit

SLOT_BYTES = 3997696
IMAGE_MARK, HEADER_BYTES, SEGMENT_HEADER_BYTES, SUM_BYTES = 0xE9, 24, 8, 32
ESP32_S3 = 9
CHIP_AT, HAS_SUM_AT = 12, 23
DESCRIPTION_AT, DESCRIPTION_BYTES, DESCRIPTION_MARK = 32, 256, 0xABCD5432
TABLE_AT, TABLE_MARK = 0x8000, b'\xaa\x50'
UNIT = bytes.fromhex('a0b1c2d3e4f5')  # number of the simulated thermostat
OURS, VENDORS = 'open_thermostat3', 'ot-thermostat-ard-idf'
NOTHING_CHANGED = ' Nothing was changed.'
REFUSALS = {
    'size': (413, 'File exceeds 3.8 MB.'),
    'stm32': (400, 'This file is for the STM32 co-processor. It belongs in the section “STM32 co-processor” below.'),
    'packed': (400, 'This file is compressed. Unpack it first.'),
    'full': (400, 'This is the full image for the USB cable. Take the file whose name ends in -update.bin.'),
    'notfw': (400, 'This is not a firmware file.'),
    'chip': (400, 'This file is for a different chip.'),
    'project': (400, 'This file is for another device ({}).'),
    'nosum': (400, 'This file has no checksum and cannot be verified.'),
    'cut': (400, 'The file is incomplete. Download it again.'),
    'damaged': (400, 'The file is damaged. Download it again.'),
    'unit': (400, 'This vendor file was not made for this thermostat; heating would not start with it.'),
}


class Refused(Exception):
    """A file or request that is not taken: code of the document, HTTP status, text for a person."""

    def __init__(self, code, status, text):
        super().__init__(text)
        self.code, self.status, self.text = code, status, text


def refuse(code, *values):
    status, text = REFUSALS[code]
    raise Refused(code, status, text.format(*values) + NOTHING_CHANGED)


def is_for_stm32(data):
    if len(data) < 8:
        return False
    stack, start = struct.unpack_from('<II', data)
    return 0x20000000 <= stack <= 0x2003FFFF and 0x08000000 <= start <= 0x0801FFFF and start % 2 == 1


def length_of_image(data):
    """What the header says: segments, then up to the next multiple of 16 with the sum byte last, then the SHA-256. None: it leads out of the file."""
    end = HEADER_BYTES
    for _ in range(data[1]):
        if end + SEGMENT_HEADER_BYTES > len(data):
            return None
        end += SEGMENT_HEADER_BYTES + struct.unpack_from('<I', data, end + 4)[0]
    return end // 16 * 16 + 16 + SUM_BYTES


def field(data, start, length):
    return data[DESCRIPTION_AT + start:DESCRIPTION_AT + start + length].split(b'\0')[0].decode(errors='replace')


def built_of(data):
    """'Dec  9 2026' and '18:20:05' become '2026-12-09 18:20'."""
    return datetime.strptime(f'{field(data, 96, 16)} {field(data, 80, 16)}', '%b %d %Y %H:%M:%S').strftime('%Y-%m-%d %H:%M')


def is_made_for(data, unit):
    """Section 7: the number stands exactly once between two marks."""
    return re.findall(rb'\x23\x40\x29(.{6})\x67\x3f\x24', data, re.DOTALL) == [unit]


def check(data, slot=SLOT_BYTES, unit=UNIT):
    """The checks of section 3 in their order. Returns { version, built, build, vendor }."""
    described = len(data) >= DESCRIPTION_AT + DESCRIPTION_BYTES and struct.unpack_from('<I', data, DESCRIPTION_AT)[0] == DESCRIPTION_MARK
    is_image = data[:1] == bytes([IMAGE_MARK])
    if len(data) > slot:
        refuse('size')
    if is_for_stm32(data):
        refuse('stm32')
    if data[:2] in (b'\x1f\x8b', b'PK'):
        refuse('packed')
    if is_image and not described and data[TABLE_AT:TABLE_AT + 2] == TABLE_MARK:
        refuse('full')
    if not is_image or not described:
        refuse('notfw')
    if struct.unpack_from('<H', data, CHIP_AT)[0] != ESP32_S3:
        refuse('chip')
    project = field(data, 48, 32)
    if project not in (OURS, VENDORS):
        refuse('project', project)
    if data[HAS_SUM_AT] != 1:
        refuse('nosum')
    length = length_of_image(data)
    if length is None or length > len(data):
        refuse('cut')
    if hashlib.sha256(data[:length - SUM_BYTES]).digest() != data[length - SUM_BYTES:length]:
        refuse('damaged')
    if project == VENDORS and not is_made_for(data[:length], unit):
        refuse('unit')
    build = data[DESCRIPTION_AT + 144:DESCRIPTION_AT + 176].hex()
    return {'version': field(data, 16, 32), 'built': built_of(data), 'build': build, 'vendor': project == VENDORS}


# ---- Requests (sections 4, 8 and 9) ----
HOME_NAMES = ('.local', '.lan', '.home', '.internal', '.home.arpa')
OCTETS = 'application/octet-stream'
TRIAL_S = 600
PROGRESS = ('run:50:{0}', 'run:65:{0}', 'run:80:{0}', 'done:100:{0}')  # after the file was accepted, one step for each question of the page
FOREIGN = 'Open this page by the thermostat’s address in your own network.'


def is_home_host(host):
    name = urlsplit(f'//{host}').hostname or ''
    try:
        ipaddress.ip_address(name)
        return True
    except ValueError:
        return '.' not in name or name.endswith(HOME_NAMES)


def guard(handler, wanted_type, may_lack_type=False):
    """Section 8 after the password, before the first byte is taken."""
    headers, sender = handler.headers, ipaddress.ip_address(handler.client_address[0])
    host, origin = headers.get('Host', ''), headers.get('Origin')
    if not (sender.is_private or sender.is_link_local) or not is_home_host(host) or (origin and urlsplit(origin).netloc != host):
        raise Refused('foreign', 403, FOREIGN)
    kind = headers.get('Content-Type', '').split(';')[0].strip().lower()
    if kind != wanted_type and not (may_lack_type and not kind):
        raise Refused('type', 415, f'Send this with Content-Type: {wanted_type}.')
    if handler.state['setup']['active']:
        raise Refused('setup', 403, 'No update while the thermostat is set up.')


TOO_SLOW = ('The connection is too slow or was interrupted. Go closer to the Wi-Fi router, or use a computer connected by cable. '
            'Nothing was changed.')


def take_lock(state, during_trial=False):
    """Section 4, 1. Everything but a new file is allowed during a trial."""
    update = state['update']
    if update['busy'] or state['ota'].startswith('run:'):
        raise Refused('busy', 409, 'Another update is running.')
    if update['trial'] and not during_trial:
        raise Refused('trial', 409, f'The installed version is still on trial. Try again in {-(-update["trial"] // 60)} minutes.')


def upload(handler, body):
    """POST /fw-upload. Refused files leave their code in /ota-progress, for a browser that sees only a cut connection."""
    state = handler.state
    try:
        guard(handler, OCTETS)
        if handler.headers.get('Content-Length') is None:
            raise Refused('length', 411, 'The length of the file is missing.')
        take_lock(state)
        if state['update']['no_memory']:
            raise Refused('memory', 503, 'Not enough memory for an update.')
        if state['update']['too_slow']:
            raise Refused('timeout', 408, TOO_SLOW)
        found = check(body, state['update']['slot'], UNIT)
    except Refused as error:
        if not state['ota'].startswith('run:'):  # the first upload goes on
            state.change({'ota': f'fail:0:-:{error.code}'})
        handler.hang_up() if state['update']['cuts_connection'] else handler.answer_json({'error': error.code, 'text': error.text}, error.status)
        return
    name = found['version'].replace(':', '-')
    steps = [step.format(name) for step in PROGRESS]
    if state['update']['bad_flash']:
        steps[-1] = f'fail:0:{name}:flash'
        state['update']['previous'] = None  # half overwritten
    wants_removal = parse_qs(urlsplit(handler.path).query).get('removeExtras') == ['1']
    state['update'].update(steps=steps, found=found, removes_extras=found['vendor'] and wants_removal)
    state.change({'ota': f'run:50:{name}'})
    handler.answer_json({'ok': True, 'id': name})


def progress(state):
    """GET /ota-progress. After "done" the thermostat has restarted with the new version on trial."""
    update = state['update']
    if update['steps']:
        state.change({'ota': update['steps'].pop(0)})
        if state['ota'].startswith('done:'):
            if update['removes_extras']:  # not before: if the update fails, all settings are still there
                state.remove_extras()
            start(state, update['found'])
            return 'done:100:' + update['found']['version']
    return state['ota']


def installed(state):
    update = state['update']
    return {'version': state['status']['fwVersion'], 'built': update['built'], 'build': update['build'], 'vendor': False}


def start(state, version):
    """The other slot is started: what ran becomes the previous version."""
    before = installed(state)
    state.change({'ota': 'idle:', 'status': {'fwVersion': version['version']}})
    state['update'].update(built=version['built'], build=version['build'], previous=before, trial=TRIAL_S, last=None)


def leave_trial(state):
    """Section 5, 6: back to the previous version, which is confirmed already. The one on trial is marked as not working."""
    left, back = installed(state), state['update']['previous']
    start(state, back)
    state['update'].update(previous=None, trial=0, last={'from': back['version'], 'to': left['version'], 'build': left['build'],
                                                         'result': 'returned', 'reason': 'user', 'seen': False})


def go_back(handler, body):
    """POST /ota-back. No body counts as {}."""
    state = handler.state
    guard(handler, 'application/json')
    wants_removal = json.loads(body or b'{}').get('removeExtras') is True
    take_lock(state, during_trial=True)
    if not state['update']['previous']:
        raise Refused('none', 404, 'There is no previous version.')
    if wants_removal and state['update']['previous']['vendor']:
        state.remove_extras()
    leave_trial(state) if state['update']['trial'] else start(state, state['update']['previous'])
    handler.answer(200, 'OK')


def close_notice(handler, body):
    """POST /ota-seen: the notice about a returned version."""
    guard(handler, 'application/json')
    if handler.state['update']['last']:
        handler.state['update']['last']['seen'] = True
    handler.answer(200, 'OK')


def upload_to_stm32(handler, body):
    """POST /fw-upload-stm: the original's request with the checks of section 8. Its answers stay plain text."""
    guard(handler, OCTETS, may_lack_type=True)
    take_lock(handler.state)
    handler.answer(200, 'File uploaded successfully')


# ---- Files to try them with ----
def image(version='1.3.0', project=OURS, date='Dec 29 2026', time='18:20:05', build=b'\x11' * 32, chip=ESP32_S3, with_sum=1, contents=b'\x5a' * 40000):
    """A small file with everything a good one has; not a program."""
    description = struct.pack('<IIII32s32s16s16s32s32s', DESCRIPTION_MARK, 0, 0, 0, version.encode(), project.encode(),
                              time.encode(), date.encode(), b'v5.5.6', build).ljust(DESCRIPTION_BYTES, b'\0')
    header = bytearray(struct.pack('<BBBBI', IMAGE_MARK, 2, 2, 0x3F, 0x40370000).ljust(HEADER_BYTES, b'\0'))
    struct.pack_into('<H', header, CHIP_AT, chip)
    header[HAS_SUM_AT] = with_sum
    segments = b''.join(struct.pack('<II', address, len(data)) + data for address, data in ((0x3C000020, description), (0x42000020, contents)))
    body = bytes(header) + segments
    body = body.ljust(len(body) // 16 * 16 + 16, b'\0')
    return body + hashlib.sha256(body).digest()


def example_files():
    """One file for each refusal, by code, and 'good', 'padded' (a slot read out by USB) and 'vendor' made for UNIT."""
    good = image()
    damaged = bytearray(good)
    damaged[20000] ^= 1
    full = bytearray(b'\xff' * 0x20000)
    full[0] = IMAGE_MARK
    full[TABLE_AT:TABLE_AT + 2] = TABLE_MARK
    full[0x10000:0x10000 + len(good)] = good
    return {
        'good': good, 'padded': good + b'\xff' * 5000, 'vendor': image('3.0.0', VENDORS, contents=vendors_mark(UNIT)),
        'size': good.ljust(SLOT_BYTES + 1, b'\xff'), 'stm32': stm32_file(), 'packed': b'PK\x03\x04' + bytes(500), 'full': bytes(full),
        'notfw': b'<!DOCTYPE html>' + bytes(500), 'chip': image(chip=0), 'project': image(project='smart-lamp'), 'nosum': image(with_sum=0),
        'cut': good[:-1000], 'damaged': bytes(damaged), 'unit': image('3.0.0', VENDORS, contents=vendors_mark(bytes(6))),
    }


def vendors_mark(unit):
    return (b'\0' * 101 + b'\x23\x40\x29' + unit + b'\x67\x3f\x24').ljust(4000, b'\0')


def stm32_file(size=20000):
    return struct.pack('<II', 0x20005000, 0x08000101).ljust(size, b'\x42')
