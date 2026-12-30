"""Boiler, STM32 and wired sensor for the unit in the emulator, for whole_unit.py. Unlike tests/device/emulator_boiler.py it lives: it takes the
unit's orders, burns or not, and its values can be changed. Its numbers are the truth that Home Assistant's are compared with, so nothing here
comes from the firmware: frames and message IDs are those of specs/02-stm32-and-opentherm.md, 4.2 and 4.9."""
import socket
import struct
import threading
import time

START, STOP = 0xA0, 0x60
VERSION_QUESTION, VERSION, SENSORS, WORD, ANSWER = 1, 2, 3, 4, 5
SUCCESS, TIMEOUT = 1, 3
READ, WRITE, READ_ACK, WRITE_ACK, UNKNOWN_ID = 0, 1, 4, 5, 7
ANSWER_AFTER_S = 0.05
SENSORS_EVERY_S = 5
# Bits of message 0: orders in the high byte, what the boiler does in the low byte.
HEAT, HOT_WATER, COOL = 1, 2, 4
FAULT, HEATS, TAPS, BURNS, COOLS, DIAGNOSTIC = 1, 2, 4, 8, 16, 64
DEGREES = {'flow': 25, 'hot_water': 26, 'outside': 27, 'back': 28, 'hot_water_2': 32, 'pressure': 18, 'modulation': 17}


def frame(kind, payload):
    halves = [half for byte in (kind, *payload, 0, 0) for half in (byte >> 4, byte & 15)]
    return bytes([START, *halves, STOP])


def fixed(value):
    """Signed number with 8 bits behind the point."""
    return round(value * 256) & 0xFFFF


class LivingBoiler:
    def __init__(self, path):
        self.path = path
        # Every number is another one, so that two that were mixed up are noticed. All fit into 8 bits behind the point.
        self.now = {'flow': 41.3125, 'hot_water': 48.5, 'outside': 3.75, 'back': 35.5, 'hot_water_2': 46.25, 'pressure': 1.4375, 'modulation': 37.0,
                    'exhaust': 81, 'fault_flags': 0, 'fault_code': 0, 'heating_limit': 75, 'heating_max': 70, 'wired': 18.5, 'light': 123}
        self.fault = self.diagnostic = self.taps = False
        self.is_silent = False  # the boiler, not the STM32
        self.wired_is_silent = False
        self.flow_order = self.hot_water_order = self.orders = None  # what the unit wants; `orders`: the high byte of message 0
        self.words = []  # (time, word)
        self.flames = []  # (time, whether it burns), told in every answer to message 0
        self.line = None
        self.lock = threading.Lock()

    def start(self):
        """Also after a new start of the unit. What it wanted before does not count any more."""
        self.flow_order = self.hot_water_order = self.orders = None
        for _ in range(600):
            line = socket.socket(socket.AF_UNIX)
            try:
                line.connect(str(self.path))
                self.line = line
                break
            except OSError:
                line.close()
                time.sleep(0.1)
        else:
            raise RuntimeError(f'no emulator at {self.path}')
        threading.Thread(target=self._listen, args=(line,), daemon=True).start()
        threading.Thread(target=self._tell_sensors, args=(line,), daemon=True).start()

    # What it does, as Home Assistant should show it.

    @property
    def heats(self):
        return bool((self.orders or 0) & HEAT)

    @property
    def burns(self):
        return self.taps or (self.heats and (self.flow_order or 0) > self.now['flow'])

    def order(self, bit):
        """Whether the unit wants it, told by the last message 0."""
        return bool((self.orders or 0) & bit)

    def _doing(self):
        return (FAULT * self.fault | HEATS * self.heats | TAPS * self.taps | BURNS * self.burns | DIAGNOSTIC * self.diagnostic)

    def _note(self, name, value):
        """Every change of what the unit wants, in a file beside the socket."""
        if value != getattr(self, name):
            with open(f'{self.path}.log', 'a', encoding='utf-8') as file:
                print(f'{time.strftime("%H:%M:%S")} {name} {getattr(self, name)} -> {value}', file=file)

    def _data(self, number, data):
        """The answer to a question or an order, or None for what this boiler does not know."""
        now = self.now
        if number == 0:
            self._note('orders', data >> 8)
            self.orders = data >> 8
            self.flames.append((time.monotonic(), self.burns))
            return data & 0xFF00 | self._doing()
        if number == 1:
            self._note('flow_order', data / 256)
            self.flow_order = data / 256
            return data
        if number == 56:
            self.hot_water_order = data / 256
            return data
        for name, its_number in DEGREES.items():
            if number == its_number:
                return fixed(now[name])
        return {3: 0x0101, 5: now['fault_flags'] << 8 | now['fault_code'], 6: 0x0303, 14: data, 15: 24 << 8 | 15, 33: now['exhaust'] & 0xFFFF,
                48: 60 << 8 | 35, 49: now['heating_limit'] << 8 | 20, 57: now['heating_max'] << 8}.get(number)

    def _answer(self, word):
        number, kind = word >> 16 & 0xFF, word >> 28 & 7
        data = self._data(number, word & 0xFFFF)
        if data is None:
            answer = UNKNOWN_ID << 28 | word & 0xFFFFFF
        else:
            answer = (WRITE_ACK if kind == WRITE else READ_ACK) << 28 | number << 16 | data
        return answer | (answer.bit_count() & 1) << 31

    def _send(self, kind, payload):
        with self.lock:
            try:
                self.line.sendall(frame(kind, payload))
            except OSError:
                pass  # the unit has no power

    @staticmethod
    def _read(line):
        try:
            return line.recv(256)
        except OSError:
            return b''

    def _tell_sensors(self, line):
        while line is self.line:
            if not self.wired_is_silent:
                self._send(SENSORS, struct.pack('<IfH', 0, self.now['wired'], self.now['light']))
            time.sleep(SENSORS_EVERY_S)

    def _listen(self, line):
        received = b''
        while block := self._read(line):
            received += block
            while STOP in received:
                one, received = received[:received.index(STOP)], received[received.index(STOP) + 1:]
                halves = one[one.rfind(START) + 1:]
                content = bytes(high << 4 | low for high, low in zip(halves[::2], halves[1::2]))[:-2]
                if content[:1] == bytes([VERSION_QUESTION]):
                    self._send(VERSION, bytes([2, 1, 1, 0, 0, 0, 0]))
                elif content[:1] == bytes([WORD]) and len(content) == 5:
                    self._take(struct.unpack('<I', content[1:])[0])

    def _take(self, word):
        self.words.append((time.monotonic(), word))
        if self.is_silent:
            self._send(ANSWER, struct.pack('<IB', 0, TIMEOUT))
            return
        time.sleep(ANSWER_AFTER_S)
        self._send(ANSWER, struct.pack('<IB', self._answer(word), SUCCESS))
