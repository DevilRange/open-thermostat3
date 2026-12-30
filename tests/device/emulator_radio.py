#!/usr/bin/env python3
"""Plays the Bluetooth radio for the real image in the emulator (firmware/build.sh bluetooth): answers NimBLE's commands and sends what real thermometers send.

Usage: emulator_radio.py SOCKET LOG CASE [option=value ...]. SOCKET is the first serial line of the emulator (UART 0 of the chip), CASE an id from
tests/data/ble/thermometers.json, or "nobody" for a radio that hears nothing. The time of the case starts with the first scan. Options, times in seconds:
  silent=FROM:TO   the radio answers no command and sends nothing in this time; silent=0:0 never answers at all
  late=FROM:TO     it answers nothing in this time and everything at its end, one answer in a millisecond
  twice=FROM:TO    every answer to a command comes a second time, a millisecond later
  again=SECONDS    these three times come again and again, so long after their last beginning
  mute=FROM:TO     it answers, but nothing is on the air
  flood=NUMBER     so many packets of other devices in a second in addition, half of them damaged
  repeat=SECONDS   the packets of the case start again after this time
  meeting=SECONDS  an answer over the connection comes so long after the request; 0 is faster than a real link
LOG gets a line for every command, connection and change; packets are only counted. Ends with the emulator."""
import json
import pathlib
import select
import socket
import struct
import sys
import time

LIST = pathlib.Path(__file__).resolve().parent.parent / 'data/ble/thermometers.json'
COMMAND, ACL, EVENT = 1, 2, 4
RESET, SCAN_ENABLE, CONNECT, CONNECT_CANCEL, DISCONNECT, READ_RSSI = 0x0C03, 0x200C, 0x200D, 0x200E, 0x0406, 0x1405
REMOTE_FEATURES, REMOTE_VERSION, DATA_LENGTH = 0x2016, 0x041D, 0x2022
FLOW_CONTROL, HOST_BUFFERS, COMPLETED = 0x0C31, 0x0C33, 0x0C35  # the host tells how many of its blocks for data are free
OWN_ADDRESS = bytes([1, 2, 3, 4, 5, 0xC0])
MEETING_S = 0.05  # between two meetings of both sides: NimBLE asks for 30 to 50 ms (BLE_GAP_INITIAL_CONN_ITVL_..., ble_gap.h); finish_connection() grants 50
HANDLE, SERVICE_FIRST, SERVICE_LAST, VALUE_HANDLE = 0x40, 0x21, 0x40, 0x36
ANSWERS = {  # what follows the status byte; every other command gets the status only
    0x1001: struct.pack('<BHBHH', 9, 0, 9, 0x02E5, 0), 0x1002: b'\xff' * 64, 0x1003: bytes([0, 0, 0, 0, 0x60, 0, 0, 0]),
    0x1005: struct.pack('<HBHH', 251, 0, 8, 0), 0x1009: OWN_ADDRESS, 0x2002: struct.pack('<HB', 251, 8), 0x2060: struct.pack('<HBHB', 251, 8, 0, 0),
    0x2003: bytes(8), 0x200F: bytes([8]), 0x201C: b'\xff' * 8, 0x2017: bytes(16), 0x2018: bytes(range(8)), 0x2023: struct.pack('<HH', 27, 328),
    0x202A: bytes([8]), 0x202F: struct.pack('<HHHH', 251, 2120, 251, 2120),
}


def address_bytes(text):
    return bytes.fromhex(text.replace(':', ''))[::-1]


def span(options, name):
    if name not in options:
        return None
    start, end = map(float, options[name].split(':'))
    return (start, end) if end > start else (start, float('inf'))


class Thermometer:
    """The one that can be connected to: gives its values or failures one after the other, the last one stays."""

    def __init__(self, description):
        connection = description.get('connection', {})
        self.address = address_bytes(description['address'])
        self.steps = [f'value {read["value"]}' for read in connection.get('reads', [])] or connection.get('attempts', [])
        self.uuids = [bytes.fromhex(connection[name].replace('-', ''))[::-1] for name in ('service', 'characteristic')] if connection else [b'', b'']
        self.attempt = -1

    @property
    def step(self):
        return self.steps[min(self.attempt, len(self.steps) - 1)] if self.steps else 'no answer to the connection request'


class Radio:
    def __init__(self, line, log, case, options):
        self.line, self.log = line, log
        self.silent, self.late, self.twice, self.mute = (span(options, name) for name in ('silent', 'late', 'twice', 'mute'))
        self.again_s = float(options.get('again', 'inf'))
        self.flood = int(options.get('flood', 0))
        self.thermometer = Thermometer(case['thermometers'][0]) if case else None
        self.plan = self.packets_of(case, float(options.get('repeat', 0))) if case else iter(())
        self.next_packet = next(self.plan, None)
        self.powered = time.monotonic()
        self.started = None  # with the first scan
        self.scanning = self.connected = False
        self.sent = self.foreign = self.dropped = 0
        self.received = b''
        self.credits = None  # free blocks of the host, as far as it has told us; None: it does not say
        self.host_blocks = self.least_credits = 0
        self.waiting = []  # (from when on, data): the next meeting of both sides has not come, or the host has no block
        self.meeting_s = float(options.get('meeting', MEETING_S))

    @staticmethod
    def packets_of(case, repeat_s):
        """(time in s, body of the report) of all packets, sorted by time."""
        packets = []
        for sender in case['thermometers']:
            if sender['phy'] != '1M':
                continue  # an ordinary radio does not hear it
            for packet in sender['advertising']:
                data = bytes.fromhex(packet['data'])
                body = bytes([2, 1, 0, 0]) + address_bytes(sender['address']) + bytes([len(data)]) + data + struct.pack('b', sender['rssi'])
                packets += [((packet['from_ms'] + number * packet.get('every_ms', 0)) / 1000, body) for number in range(packet.get('count', 1))]
        packets.sort(key=lambda entry: entry[0])
        turn = 0
        while True:
            yield from ((at + turn * repeat_s, body) for at, body in packets)
            turn += 1
            if not repeat_s:
                return

    def now(self):
        return time.monotonic() - self.started if self.started else 0.0

    def note(self, *words):
        self.log.write(f'{time.monotonic() - self.powered:9.2f} {self.now():9.2f} ' + ' '.join(map(str, words)) + '\n')
        self.log.flush()

    def is_in(self, times):
        return times is not None and times[0] <= self.now() and (self.now() - times[0]) % self.again_s < times[1] - times[0]

    def event(self, code, body):
        self.line.sendall(bytes([EVENT, code, len(body)]) + body)

    def le_event(self, body):
        self.event(0x3E, body)

    def answer(self, code, body):
        if self.late:
            time.sleep(0.001)
        self.event(code, body)
        if self.is_in(self.twice):
            time.sleep(0.001)
            self.event(code, body)

    def complete(self, opcode, body=b'', status=0):
        self.answer(0x0E, bytes([1]) + struct.pack('<HB', opcode, status) + body)

    def accept(self, opcode):
        self.answer(0x0F, struct.pack('<BBH', 0, 1, opcode))

    def finish_connection(self, status):
        body = struct.pack('<BBHBB', 1, status, HANDLE, 0, 0) + self.thermometer.address + struct.pack('<HHHB', 40, 0, 256, 0)
        self.connected = status == 0
        self.le_event(body)

    def disconnect(self, reason):
        if self.connected:
            self.connected = False
            self.waiting.clear()
            self.credits = None if self.credits is None else self.host_blocks  # the host has its blocks back, says the standard
            self.note('connection closed, reason', hex(reason))
            self.event(0x05, struct.pack('<BHB', 0, HANDLE, reason))

    def take_command(self, opcode, values):
        if opcode == SCAN_ENABLE:
            self.scanning = values[0] == 1
            if self.scanning and not self.started:
                self.started = time.monotonic()
            self.note('scan', 'on' if self.scanning else 'off', f'({self.sent} packets sent, {self.foreign} of others)')
            self.complete(opcode)
        elif opcode == CONNECT:
            self.thermometer.attempt += 1
            self.note('connect to', values[6:12][::-1].hex(':'), '->', self.thermometer.step)
            self.accept(opcode)
            if self.thermometer.step != 'no answer to the connection request':
                self.finish_connection(0)
        elif opcode == CONNECT_CANCEL:
            self.note('attempt given up')
            self.complete(opcode)
            self.finish_connection(0x02)
        elif opcode == DISCONNECT:
            self.accept(opcode)
            self.disconnect(0x16)
        elif opcode == HOST_BUFFERS:
            self.host_blocks = self.least_credits = struct.unpack_from('<H', values, 3)[0]
            self.credits = None if self.credits is None else self.host_blocks
            self.note('the host has', self.host_blocks, 'blocks for data')
            self.complete(opcode)
        elif opcode == FLOW_CONTROL:
            self.credits = self.host_blocks if values[0] & 1 else None  # NimBLE tells the number only afterwards
            self.note('flow control', 'off' if self.credits is None else 'on')
            self.complete(opcode)
        elif opcode == COMPLETED:  # the only command without an answer
            if self.credits is not None and self.connected:
                self.credits = min(self.credits + struct.unpack_from('<H', values, 3)[0], self.host_blocks)
            self.send_data()
        elif opcode == READ_RSSI:
            self.complete(opcode, struct.pack('<Hb', HANDLE, -70))
        elif opcode == DATA_LENGTH:
            self.complete(opcode, struct.pack('<H', HANDLE))
        elif opcode == REMOTE_FEATURES:
            self.accept(opcode)
            self.le_event(struct.pack('<BBH', 4, 0, HANDLE) + bytes(8))
        elif opcode == REMOTE_VERSION:  # NimBLE reports a connection only after this answer
            self.accept(opcode)
            self.event(0x0C, struct.pack('<BHBHH', 0, HANDLE, 8, 0x000F, 0))
        else:
            if opcode == RESET:
                self.scanning = self.connected = False
            self.note(f'command {opcode:04x} {values.hex()}' + ('' if opcode in ANSWERS else ' (status only)'))
            self.complete(opcode, ANSWERS.get(opcode, b''))

    def answer_att(self, request):
        """What the thermometer replies over the connection, or None."""
        service, characteristic = self.thermometer.uuids
        step, code = self.thermometer.step, request[0]
        not_found = bytes([0x01, code]) + request[1:3] + b'\x0a'
        if code == 0x06:  # find the service
            if step == 'connection lost before the service is found':
                return self.disconnect(0x08)
            first = struct.unpack_from('<H', request, 1)[0]
            wanted = request[7:] == service and first <= SERVICE_FIRST and step != 'service missing'
            return struct.pack('<BHH', 0x07, SERVICE_FIRST, SERVICE_LAST) if wanted else not_found
        if code == 0x08:  # list the characteristics
            first = struct.unpack_from('<H', request, 1)[0]
            wanted = first < VALUE_HANDLE and step != 'characteristic missing'
            return struct.pack('<BBHBH', 0x09, 21, VALUE_HANDLE - 1, 0x12, VALUE_HANDLE) + characteristic if wanted else not_found
        if code == 0x0A:  # read
            if step == 'connection lost during the read':
                return self.disconnect(0x08)
            return b'\x0b' + bytes.fromhex(step.split(' ', 1)[1]) if step.startswith('value') else None
        if code == 0x02:
            return struct.pack('<BH', 0x03, 23)
        return bytes([0x01, code, 0, 0, 0x06])

    def take_acl(self, body):
        self.event(0x13, struct.pack('<BHH', 1, HANDLE, 1))
        size, channel = struct.unpack_from('<HH', body)
        request = body[4:4 + size]
        if channel != 4 or not self.connected:
            return
        reply = self.answer_att(request)
        self.note('request', request.hex(), '->', reply.hex() if reply else 'nothing')
        if reply:
            self.waiting.append((time.monotonic() + self.meeting_s, struct.pack('<HH', len(reply), 4) + reply))
            self.send_data()

    def send_data(self):
        """As a controller does it: nothing goes to the host while it has no free block, and an answer comes when both sides meet again."""
        while self.waiting and self.credits != 0 and self.waiting[0][0] <= time.monotonic():
            _, frame = self.waiting.pop(0)
            self.line.sendall(struct.pack('<BHH', ACL, HANDLE | 0x2000, len(frame)) + frame)
            if self.credits is not None:
                self.credits -= 1
                self.least_credits = min(self.least_credits, self.credits)

    def take(self, piece):
        """Commands and data of the host. The ROM and the bootloader write text first."""
        self.received += piece
        if self.is_in(self.silent):
            self.received = b''
            return
        if self.is_in(self.late):
            return
        while len(self.received) >= 5 or self.received[:1] == bytes([COMMAND]) and len(self.received) == 4:
            kind = self.received[0]
            if kind == COMMAND:
                opcode, size = struct.unpack_from('<HB', self.received, 1)
                end = 4 + size
            elif kind == ACL and self.started:
                size = struct.unpack_from('<H', self.received, 3)[0]
                end = 5 + size
            else:
                self.received = self.received[1:]
                continue
            if not self.started and kind == COMMAND and opcode >> 10 not in (1, 3, 4, 8):
                self.received = self.received[1:]
                continue
            if len(self.received) < end:
                return
            body, self.received = self.received[end - size:end], self.received[end:]
            if kind == COMMAND:
                self.take_command(opcode, body)
            else:
                self.take_acl(body)

    def report(self, body):
        """A packet that was heard. As in a real radio it is lost while the unit takes nothing more."""
        if select.select([], [self.line], [], 0)[1]:
            self.le_event(body)
        else:
            self.dropped += 1

    def send_packets(self):
        """What is on the air now. Without a scan, or connected, nobody hears it."""
        is_heard = self.scanning and not any(map(self.is_in, (self.silent, self.late, self.mute)))
        while self.next_packet and self.started and self.next_packet[0] <= self.now():
            if is_heard:
                self.report(self.next_packet[1])
                self.sent += 1
            self.next_packet = next(self.plan, None)
        while is_heard and self.foreign < self.now() * self.flood:
            number = self.foreign
            data = bytes((number * step) & 255 for step in range(number % 32))
            address = (address_bytes('a4:c1:38:ff:ff:00') if number % 2 else bytes([0, 1, 2, 3, 4, 0x55]))
            self.report(bytes([2, 1, 0, 0]) + bytes([number & 255]) + address[1:] + bytes([len(data)]) + data + b'\xb0')
            self.foreign += 1

    def play(self):
        self.line.settimeout(0.01)
        while True:
            try:
                piece = self.line.recv(4096)
                if not piece:
                    break
                self.take(piece)
            except socket.timeout:
                self.take(b'')   # what has waited
            self.send_data()
            self.send_packets()


def connect(path):
    for _ in range(300):
        line = socket.socket(socket.AF_UNIX)
        try:
            line.connect(path)
            return line
        except OSError:
            line.close()
            time.sleep(0.1)
    sys.exit(f'no emulator at {path}')


def main():
    path, log, name = sys.argv[1:4]
    options = dict(option.split('=', 1) for option in sys.argv[4:])
    cases = {case['id']: case for case in json.loads(LIST.read_text(encoding='utf-8'))['cases']}
    with open(log, 'w', encoding='utf-8') as file:
        radio = Radio(connect(path), file, None if name == 'nobody' else cases[name], options)
        try:
            radio.play()
        except (BrokenPipeError, ConnectionResetError):
            pass
        if radio.credits is not None:
            radio.note(f'at least {radio.least_credits} of {radio.host_blocks} blocks for data were free, {len(radio.waiting)} data packets wait')
        radio.note(f'end: {radio.sent} packets sent, {radio.foreign} of other devices, {radio.dropped} of both lost on the way')


if __name__ == '__main__':
    main()
