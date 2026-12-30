#!/usr/bin/env python3
"""Checks that the unit asks for its last address again after a restart (LWIP_DHCP_RESTORE_LAST_IP), and that lwIP's task "tiT", which stores it, has stack
enough for that. Needs three starts, because the emulator cannot restart the unit by itself, each with OT3_FRAMES=1 and
OT3_GDB_SCRIPT=tests/network/emulated/flash_writers.py; the second and the third with OT3_KEEP_FLASH=1:
  run_unit.sh python3 -I dhcp_check.py PORT first     a new unit asks for any address and stores what it gets
  run_unit.sh python3 -I dhcp_check.py PORT again     it asks for this one at once
  python3 -I dhcp_check.py - full                     without a unit: the address is gone and no page of the storage has room
  run_unit.sh python3 -I dhcp_check.py PORT moved     to store it again, the storage has to clear a page"""
import ipaddress
import json
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nvs_image  # noqa: E402
import web_check  # noqa: E402
from ipv6_check import recorded  # noqa: E402
from web_check import Failure, expect, save, state  # noqa: E402

TASK, NAMESPACE = 'tiT', 'dhcp_state'
LEAST_STACK = 768   # a quarter of its 3,072 bytes (docs/resource-budget.md)
DISCOVER, REQUEST = 1, 3
LONGEST_S = 90
WRITERS = nvs_image.FIRMWARE / 'build/flash-writers.json'


def messages():
    """Kind and wanted address of every DHCP message from the unit since the start."""
    for frame in recorded():
        if frame[12:14] != b'\x08\x00' or frame[23] != 17 or frame[34:38] != struct.pack('!HH', 68, 67):
            continue
        options, at = {}, 282
        while at < len(frame) and frame[at] != 255:
            options[frame[at]] = frame[at + 2:at + 2 + frame[at + 1]] if frame[at] else b''
            at += 2 + frame[at + 1] if frame[at] else 1
        yield options[53][0], str(ipaddress.IPv4Address(options[50])) if 50 in options else None


def stored():
    """The address in the flash file, None if there is none."""
    found = nvs_image.Storage().find(NAMESPACE)
    return str(ipaddress.IPv4Address(found[2][:4])) if found else None


def writes():
    """What the debugger has seen of lwIP's task. A setting is saved first: the stack is looked at whenever some task writes."""
    before = json.loads(WRITERS.read_text())['calls'].get('main', 0) if WRITERS.exists() else 0
    save(chMax=48 if state('/config-state')['chMax'] == 47 else 47)   # a value that is stored already is not written again
    begun, seen = time.monotonic(), {'calls': {}}
    while seen['calls'].get('main', 0) <= before and time.monotonic() - begun < LONGEST_S:   # with the debugger the unit is many times slower than the clock here
        time.sleep(0.5)
        seen = json.loads(WRITERS.read_text()) if WRITERS.exists() else seen
    expect(seen['calls'].get('main', 0) > before, f'the debugger has seen no setting being saved: {seen}')
    own = [name for task, name in seen['order'] if task == TASK]
    if own:
        expect(seen['stack left'][TASK] >= LEAST_STACK, f'{TASK} has only {seen["stack left"][TASK]} bytes of stack left')
    return own, seen['stack left']


def first():
    asked = list(messages())
    expect(asked and asked[0][0] == DISCOVER, f'DHCP: {asked}')
    own, left = writes()
    expect(own, 'nothing was stored')
    return f'{asked}; {TASK}: {own}; stack left {left}'


def again():
    address, asked = stored(), list(messages())
    expect(address, 'the first start has stored nothing')
    expect(asked and asked[0] == (REQUEST, address) and all(kind != DISCOVER for kind, _ in asked), f'{address} is stored, DHCP: {asked}')
    own, left = writes()
    expect(not own, f'the same address was written again: {own}')
    return f'{address} is stored, {asked}; stack left {left}'


def full():
    storage = nvs_image.Storage()
    page, index, _ = storage.find(NAMESPACE)
    nvs_image.set_state(page, index, 0)
    used = [page for page in storage.pages if page[0:4] != b'\xff' * 4]
    expect(len(used) == 1, f'{len(used)} pages in use, this script is made for one')
    kept = used[0]
    for index in range(nvs_image.ENTRIES):
        if nvs_image.state(kept, index) == nvs_image.EMPTY:
            nvs_image.set_state(kept, index, 0)
    count = len(storage.pages)
    kept[0:32] = nvs_image.header(nvs_image.ACTIVE, count)
    storage.pages = [nvs_image.page_to_clear(number) for number in range(1, count - 1)] + [kept, bytearray(b'\xff' * nvs_image.PAGE)]
    storage.save()
    return f'{count - 1} of {count} pages in use, none has room'


def moved():
    asked = list(messages())
    expect(asked and asked[0][0] == DISCOVER, f'DHCP: {asked}')
    own, left = writes()
    expect('esp_flash_erase_region' in own, f'{TASK} did not have to clear a page: {own}')
    return f'{asked}; {TASK}: {own}; stack left {left}'


def main(port, name):
    if port != '-':
        web_check.PORT = int(port)
    try:
        result, code = {'first': first, 'again': again, 'full': full, 'moved': moved}[name](), 0
    except (Failure, OSError, KeyError, ValueError) as error:
        result, code = f'WRONG: {type(error).__name__} {error}', 1
    print(f'{name}: {result}', flush=True)
    return code


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
