#!/usr/bin/env python3
"""Runs the real image with NimBLE in the emulator against the played radio and the played boiler, and checks what reaches the boiler.

Usage: bluetooth_in_emulator.py FOLDER [name ...]; without names all runs of RUNS. Build first: firmware/build.sh bluetooth. FOLDER takes the logs.
The image has no console here, because the radio needs the line. What the thermostat knows is seen where it counts: ID 24 (room temperature) and ID 0
(heating asked for) on the way to the boiler. A run without any room temperature must go on talking to the boiler, too. Start it through tools/run/heavy.sh.
The debugger skips one wait that the emulator cannot end (a calibration of the radio) and leaves, so after a restart the unit stands still."""
import json
import os
import pathlib
import re
import signal
import socket
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'network/emulated'))
import web_check  # noqa: E402

FIRMWARE = HERE.parent.parent / 'firmware'
ROOM_TEMPERATURE, STATUS, HEATING_BIT = 24, 0, 0x0100
LONGEST_START_S = 300  # on a busy computer; the time of a run counts from the first word to the boiler
STILL_TALKING_S = 5  # the last word may be so long before the end of the emulator
LONGEST_GAP_S = 3  # between two words to the boiler


class Run:
    def __init__(self, case, seconds, room, *, options=(), min_scans=0, connections=None, browsers=0, resets=None):
        self.case, self.seconds, self.room, self.options = case, seconds, room, options
        self.min_scans, self.connections, self.browsers, self.resets = min_scans, connections, browsers, resets


# resets: how often NimBLE starts the radio anew, with the first start. room: the first room temperature that must arrive at the boiler, or a choice of them; None: none may arrive.
RUNS = {
    'normal': Run('custom-normal', 45, 20.91, min_scans=3),
    'below-zero': Run('custom-below-zero', 45, -6.7),
    'neighbours': Run('two-thermometers', 40, 21.0, min_scans=2),
    'flood': Run('custom-normal', 60, 20.91, options=['flood=400'], min_scans=3),
    'damaged': Run('damaged', 40, 21.5, min_scans=2),
    'nothing-on-the-air': Run('nobody', 60, None, min_scans=4),
    'radio-never-answers': Run('custom-normal', 60, None, options=['silent=0:0']),
    'radio-stops-and-returns': Run('custom-normal', 90, 20.91, options=['silent=20:40', 'repeat=60'], min_scans=3),
    # NimBLE has given up a command and starts anew, then the answer comes; or every answer comes twice. Without AnswerGate it starts anew again and again and crashes.
    'radio-late': Run('custom-normal', 60, 20.91, options=['late=20:22.5', 'repeat=60'], min_scans=5, resets=2),
    'radio-twice': Run('custom-normal', 60, 20.91, options=['twice=20:50', 'repeat=60'], min_scans=5, resets=1),
    'bthome': Run('bthome-new', 40, None, min_scans=2),
    'connection': Run('stock-new', 60, 23.93, connections=1),
    'connection-at-once': Run('stock-new', 60, (23.93, 23.58), options=['meeting=0'], connections=1),   # an answer may come before NimBLE waits for it
    'connection-fails': Run('stock-connection-fails', 100, 23.93, connections=7),   # six kinds of failure, then the value
    'browsers': Run('custom-normal', 90, 20.91, options=['flood=100', 'repeat=60'], min_scans=6, browsers=7),   # with the memory at the end
}


def settings_file(folder, address):
    path = folder / 'settings.csv'
    path.write_text('key,type,encoding,value\not-thermostat,namespace,,\ntempSource,data,i32,2\nchMode,data,string,heat\n'
                    f'bleSensorAddr,data,string,{address}\n', encoding='utf-8')
    return path


def address_of(case):
    cases = json.loads((HERE.parent / 'data/ble/thermometers.json').read_text(encoding='utf-8'))['cases']
    return next((entry for entry in cases if entry['id'] == case), cases[0])['configured_address']


def free_port():
    with socket.socket() as place:
        place.bind(('127.0.0.1', 0))
        return place.getsockname()[1]


def skip_the_wait(port, log):
    """Lets the stopped program go on, and past the wait for the LCD unit."""
    toolchain = subprocess.run(['git', '-C', HERE, 'rev-parse', '--path-format=absolute', '--git-common-dir'], check=True, capture_output=True, text=True).stdout
    gdb = next(pathlib.Path(toolchain.strip()).parent.glob('.toolchain/esp/tools/tools/xtensa-esp-elf-gdb/*/xtensa-esp-elf-gdb/bin/xtensa-esp32s3-elf-gdb'))
    commands = ['set pagination off', 'set tcp connect-timeout 60', f'target remote 127.0.0.1:{port}',
                f"python import sys; sys.path.insert(0, '{HERE}'); from emulator_gdb import skip_endless_waits; skip_endless_waits(then_stop=True)", 'continue', 'detach']
    return subprocess.Popen([gdb, '-nx', '-batch', *(part for command in commands for part in ('-ex', command)), FIRMWARE / 'build/bluetooth/open_thermostat3_emulator.elf'],
                            stdout=log, stderr=log, stdin=subprocess.DEVNULL)


def watch_memory(browsers, until):
    """Loads every page, then keeps so many live connections open and reads them. Returns the unit's own figures of the internal memory."""
    for page in web_check.PAGES:
        web_check.ask('GET', page)
    live = [web_check.Browser() for _ in range(browsers - 1)]  # the last place is for the question below
    least = {}
    while time.time() < until - 5:
        for browser in live:
            browser.state()
        now = web_check.state('/system-status')
        for name, value in now.items():
            if name.startswith('mem'):
                least[name] = min(least.get(name, value), value)
    for browser in live:
        browser.close()
    return f'internal memory with {browsers} connections, the least of each: {least}'


def play(folder, run):
    folder.mkdir(parents=True, exist_ok=True)
    radio, boiler = folder / 'radio.sock', folder / 'boiler.sock'
    for path in (radio, boiler, folder / 'boiler.log'):
        path.unlink(missing_ok=True)
    web_check.PORT = free_port()
    environment = os.environ | {'OT3_SETTINGS': str(settings_file(folder, address_of(run.case))),
                                'OT3_FIRST_SERIAL': f'unix:{radio},server=on,wait=off',
                                'OT3_WEB_PORT': str(web_check.PORT)}  # without its network card the image for the emulator does not start
    port = free_port()
    players = [
        subprocess.Popen([sys.executable, HERE / 'emulator_radio.py', radio, folder / 'radio.log', run.case, *run.options]),
        subprocess.Popen([sys.executable, HERE / 'emulator_boiler.py', boiler, folder / 'boiler.log']),
    ]
    try:
        with open(folder / 'emulator.log', 'w', encoding='utf-8') as log, open(folder / 'debugger.log', 'w', encoding='utf-8') as debugger_log:
            unit = subprocess.Popen([FIRMWARE / 'emulate.sh', 'bluetooth', str(LONGEST_START_S + run.seconds), '-serial', f'unix:{boiler},server=on,wait=off',
                                     '-gdb', f'tcp:127.0.0.1:{port}', '-S'], env=environment, stdout=log, stderr=log, start_new_session=True)
            while unit.poll() is None and 'Adding SPI flash' not in (folder / 'emulator.log').read_text(encoding='utf-8'):
                time.sleep(0.2)
            players.append(skip_the_wait(port, debugger_log))
            words = folder / 'boiler.log'
            while unit.poll() is None and not (words.exists() and words.stat().st_size):
                time.sleep(0.2)
            open_until = time.time() + run.seconds
            memory = watch_memory(run.browsers, open_until) if run.browsers else ''
            try:
                unit.wait(max(open_until - time.time(), 0))
                return [f'no word to the boiler, or the emulator has ended by itself, see {folder / "emulator.log"}']
            except subprocess.TimeoutExpired:
                ended = time.time()
                os.killpg(unit.pid, signal.SIGTERM)
                unit.wait()
    finally:
        for player in players:
            try:
                player.wait(5)
            except subprocess.TimeoutExpired:
                player.kill()
    if memory:
        print(f'   {memory}')
    return faults(run, folder, ended)


def faults(run, folder, ended):
    words = [(int(at) / 1000, int(word, 16)) for at, word, _ in (line.split() for line in (folder / 'boiler.log').read_text().splitlines())]
    rooms = [(word & 0xFFFF) / 256 for _, word in words if word >> 16 & 255 == ROOM_TEMPERATURE]
    rooms = [room - 256 if room >= 128 else room for room in rooms]
    radio = (folder / 'radio.log').read_text(encoding='utf-8')
    found = []
    silent_s = ended - (folder / 'boiler.log').stat().st_mtime  # every word is written at once
    if not words or silent_s > STILL_TALKING_S:
        found.append(f'the boiler heard {len(words)} words, the last one {silent_s:.0f} s before the end')
    gaps = [later - earlier for (earlier, _), (later, _) in zip(words, words[1:])]
    if max(gaps, default=0) > LONGEST_GAP_S:
        found.append(f'no word for {max(gaps):.1f} s')
    if run.room is None and rooms:
        found.append(f'a room temperature of {rooms[0]:.2f} came from nowhere')
    wanted = run.room if isinstance(run.room, tuple) else (run.room,)   # one of these
    if run.room is not None and not (rooms and any(abs(rooms[0] - room) < 0.02 for room in wanted)):
        found.append(f'the first room temperature is {rooms[0] if rooms else None}, not {run.room}')
    scans, connections = len(re.findall(r'scan on', radio)), len(re.findall(r'connect to', radio))
    if scans < run.min_scans:
        found.append(f'only {scans} scans')
    if run.connections is not None and (connections < run.connections or 'scan on' in radio.split('connect to', 1)[-1]):
        found.append(f'{connections} connections, or a scan after the first one')
    resets = radio.count('command 0c03')
    if run.resets is not None and resets != run.resets:
        found.append(f'{resets} resets of the radio, not {run.resets}')
    heating = any(word >> 16 & 255 == STATUS and word & HEATING_BIT for _, word in words)
    print(f'   {len(words)} words, longest gap {max(gaps, default=0):.2f} s, rooms {[round(room, 2) for room in rooms][:8]}, heating asked for: {heating}, '
          f'{scans} scans, {connections} connections; {radio.splitlines()[-1].split(maxsplit=2)[2] if radio else "no radio log"}')
    return found


def main():
    folder = pathlib.Path(sys.argv[1]).resolve()
    names = sys.argv[2:] or list(RUNS)
    bad = 0
    for name in names:
        found = play(folder / name, RUNS[name])
        bad += bool(found)
        print(f'{"FAILED" if found else "ok    "}  {name}' + ''.join(f'\n        {fault}' for fault in found), flush=True)
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
