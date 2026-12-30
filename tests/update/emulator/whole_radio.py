#!/usr/bin/env python3
"""The played Bluetooth radio (tests/device/emulator_radio.py) for whole_updates.sh: whole_radio.py SOCKET LOG FLAG.

A thermometer sends all the time, and while the file FLAG exists, 50 packets of other devices in a second come in addition. It also hears what the chip's own ROM
writes at every start: from then on nothing is received until the new start switches the scan on, as with a real chip, whose radio restarts too.
LOG gets besides the radio's own notes: "rst TIME REASON" for every start, and "air TIME PACKETS" every second, the packets that the unit has taken so far."""
import json
import pathlib
import re
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'device'))
import emulator_radio  # noqa: E402

CASE = 'custom-normal'      # 20.91 degrees at first; the room sensor of whole_restarts.py says 19
REPEAT_S = 60
FLOOD = 50                  # packets of other devices in a second; a real house has fewer, and the emulator is slower than the chip


class Radio(emulator_radio.Radio):
    def __init__(self, line, log, case, flag):
        super().__init__(line, log, case, {'repeat': REPEAT_S})
        self.flag, self.skipped, self.told, self.text = flag, 0, 0.0, b''

    def take(self, piece):
        self.text = (self.text + piece)[-400:]
        if match := re.search(rb'rst:(0x[0-9a-f]+ \(\w+\))', self.text):
            self.text = self.received = b''
            self.scanning = self.connected = False
            self.log.write(f'rst {time.monotonic():.2f} {match[1].decode()}\n')
            return
        super().take(piece)

    def send_packets(self):
        self.flood = FLOOD if self.flag.exists() else 0
        due = int(self.now() * self.flood)
        if self.flood and (due - self.foreign > FLOOD or not self.scanning):   # begins now, or nobody has listened: nothing is sent afterwards
            self.skipped += due - self.foreign
            self.foreign = due
        super().send_packets()
        if time.monotonic() - self.told > 1:
            self.told = time.monotonic()
            self.log.write(f'air {self.told:.2f} {self.sent + self.foreign - self.skipped - self.dropped}\n')
            self.log.flush()


def main():
    path, log, flag = sys.argv[1:4]
    cases = {case['id']: case for case in json.loads(emulator_radio.LIST.read_text(encoding='utf-8'))['cases']}
    with open(log, 'w', encoding='utf-8') as file:
        radio = Radio(emulator_radio.connect(path), file, cases[CASE], pathlib.Path(flag))
        try:
            radio.play()
        except (BrokenPipeError, ConnectionResetError):
            pass
        radio.note(f'end: {radio.dropped} packets lost on the way')


if __name__ == '__main__':
    main()
