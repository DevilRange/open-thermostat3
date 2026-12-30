#!/usr/bin/env python3
"""The original 3.0.0 in the emulator with its own NVS library on a flash area in memory (F11). Used by moving.py.

Original: the complete image. Library: only the storage library, to put entries into an area; with the entries of the radio."""
import os
import re
import sys
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../re'))
import hwenv
import ifenv
from hwenv import Board, M
from nvsreal import Nvs

NVS_SIZE = 0x5000
LIBRARY = (0x420A2800, 0x420A5E00)  # the original's NVS library
hwenv.APP_CODE += (LIBRARY,)


class Original(Board):
    """`flash` holds the 20 KB of the area `nvs` and is changed in place."""
    items, layout, read, values, value = ifenv.If.items, ifenv.If.layout, ifenv.If.read, ifenv.If.vals, ifenv.If.val

    def __init__(self, flash, **hardware):
        self.flash = flash
        self.called_by_library = set()
        self.areas = set()  # type, subtype and name of the flash areas that it asks for
        super().__init__(nvs={}, **hardware)

    def _drivers(self):
        super()._drivers()
        cpu, hooks = self.s, self.s.hooks
        for address in [a for a in hooks if LIBRARY[0] <= a < LIBRARY[1]]:
            del hooks[address]
        area = self.alloc(48)
        cpu.wb(area, bytes(48))
        for offset, value in ((4, 1), (8, 2), (12, 0x9000), (16, NVS_SIZE), (20, 4096)):
            cpu.wr(area + offset, value)
        cpu.wb(area + 24, b'nvs\0')

        def read(_, a):
            cpu.wb(a[2], bytes(self.flash[a[1]:a[1] + a[3]]))
            return 0

        def write(_, a):
            new, at = cpu.rb(a[2], a[3]), a[1]
            self.flash[at:at + len(new)] = bytes(x & y for x, y in zip(self.flash[at:at + len(new)], new))
            return 0

        def erase(_, a):
            self.flash[a[1]:a[1] + a[2]] = b'\xff' * a[2]
            return 0

        def find(_, a):
            self.areas.add((a[0], a[1], cpu.cstr(a[2]) if a[2] else None))
            return area if a[2] and cpu.cstr(a[2]) == 'nvs' else 0

        hooks.update({0x4209C184: read, 0x4209C048: read, 0x4209BFE4: write, 0x4209C088: write, 0x4209C0D0: erase,
                      0x4209BDC0: find, 0x421269A4: 0, 0x42126688: 4096, 0x40001C38: 0})
        hooks[0x421123F0] = lambda _, a: self.release(a[0]) or 0
        for lock in (0x4037715C, 0x4037719C):
            hooks.setdefault(lock, 0)
        hooks[0x40001C98] = lambda _, a: zlib.crc32(cpu.rb(a[1], a[2]), a[0] & M) & M

    def check(self, address, caller):
        if LIBRARY[0] <= (caller & 0x3FFFFFFF | 0x40000000) < LIBRARY[1]:
            self.called_by_library.add(address)
            return
        super().check(address, caller)

    def raw(self):
        """Every setting as it is in memory: {key: (type, bytes)}."""
        kinds = {'bool': 1, 'u8': 1, 'i32': 4, 'float': 4}
        if not hasattr(self, 'lay'):
            self.lay = self.layout()
        found = {}
        for key, (kind, at) in self.lay.items():
            if kind == 'str':
                found[key] = (kind, self.s.rb(self.s.rd(at), self.s.rd(at + 4)))
            else:
                found[key] = (kind, self.s.rb(at, kinds[kind]))
        return found

    def words(self):
        """Every OpenTherm word sent to the STM32: [time in ms, word]."""
        sent = []
        for event in self.trace:
            data = event.get('data')
            if event['call'] == 'uart_write_bytes' and isinstance(data, str) and data.startswith('a00004'):
                frame = bytes.fromhex(data)
                sent.append((event['t'], int.from_bytes(bytes(frame[i] << 4 | frame[i + 1] for i in range(3, 11, 2)), 'little')))
        return sent


class Library(Nvs):
    """boot(area) and open(name space), then set_entry(). The area is in `flash`."""
    PSRAM_DATA = range(0x3C229200, 0x3C240000)  # variables of the Wi-Fi library
    CALIBRATION = (('cal_version', 'nvs_set_u32', 1), ('cal_mac', 'nvs_set_blob', '02' * 6), ('cal_data', 'nvs_set_blob', '5a' * 1894))  # esp_phy, ESP-IDF 5.5.5

    def set_entry(self, key, call, value):
        """`call` is the function of ESP-IDF. Returns its error number."""
        cpu, name = self.s, self.cs(key)
        if call == 'nvs_erase_key':
            return cpu.call(0x420A2A84, self.h, name)
        if call == 'nvs_set_blob':
            content = bytes.fromhex(value)
            cpu.wb(self.buf, content)
            return cpu.call(0x420A2C58, self.h, name, self.buf, len(content))
        if call == 'nvs_set_str':
            cpu.wb(self.buf, value.encode() + b'\0')
            return cpu.call(0x420A2C28, self.h, name, self.buf)
        if call == 'nvs_set_i64':
            return cpu.call(0x420A2BC4, self.h, name, value & 0xFFFFFFFF, value >> 32 & 0xFFFFFFFF)
        address = {'nvs_set_u8': 0x420A2AEC, 'nvs_set_i32': 0x420A2B5C, 'nvs_set_u32': 0x420A2B90}[call]
        return cpu.call(address, self.h, name, value & 0xFFFFFFFF)

    NETWORK = {'sta.ssid': 36, 'sta.pswd': 65, 'sta.pmk': 32, 'sta.apinfo': 700, 'ap.ssid': 36, 'ap.passwd': 65, 'ap.pmk': 32}  # bytes, from its table

    def add_radio(self, every_entry):
        """The calibration and the entries of the Wi-Fi library. Contents are not real, sizes are.

        The library writes an entry when it differs from its default. At least the stored network and the last access point: 7 entries. At most all 84;
        those are written by its own code here."""
        if self.open('phy') or any(self.set_entry(*entry) for entry in self.CALIBRATION):
            raise RuntimeError('no room for the calibration')
        if not every_entry:
            if self.open('nvs.net80211') or any(self.set_entry(key, 'nvs_set_blob', '61' * size) for key, size in self.NETWORK.items()):
                raise RuntimeError('no room for the network')
            return
        cpu, data = self.s, bytearray(len(self.PSRAM_DATA))
        first = self.PSRAM_DATA.start
        read_bytes, read, write, write_bytes = cpu.rb, cpu.rd, cpu.wr, cpu.wb
        cpu.rb = lambda a, n: bytes(data[a - first:a - first + n]) if a in self.PSRAM_DATA else read_bytes(a, n)
        cpu.rd = lambda a, n=4: int.from_bytes(cpu.rb(a, n), 'little') if a in self.PSRAM_DATA else 0 if a < 0x1000 else read(a, n)
        cpu.wr = lambda a, v, n=4: cpu.wb(a, (v & (1 << 8 * n) - 1).to_bytes(n, 'little')) if a in self.PSRAM_DATA else write(a, v, n)
        cpu.wb = lambda a, b: data.__setitem__(slice(a - first, a - first + len(b)), b) if a in self.PSRAM_DATA else write_bytes(a, b)
        services = 0x3FC9E5A8  # g_wifi_osi_funcs
        cpu.wr(0x3FCEF940, services)
        cpu.wr(0x3C231B78 + 0x24, 1)  # wifi_init_config_t: nvs_enable

        def allocate(_, a):
            at = self.alloc(a[0])
            cpu.wb(at, bytes(a[0]))
            return at
        cpu.hooks[cpu.rd(services + 0x158)] = cpu.hooks[cpu.rd(services + 0x174)] = allocate
        cpu.hooks[cpu.rd(services + 0xB0)] = lambda _, a: self.release(a[0])
        cpu.hooks[0x420E10BC] = 0  # its log
        if cpu.call(0x420E61DC) or cpu.call(0x420E5F04, 1):
            raise RuntimeError('no room for the entries of Wi-Fi')


class Pages(Library):
    """The settings and the web page of the original without the rest of the program: quick, no clock, no tasks."""
    def load_from(self, area):
        self.boot(area)
        self.log.clear()
        self.s.wb(ifenv.PREFS + 4, bytes(8))  # not open: the program opens and loads the settings again
        self.s.call(0x42013A9C, ifenv.PREFS)
        self.lay = self.layout()
        return self.vals()

    raw = Original.raw

    def errors(self):
        """What the program has logged as an error since the last call."""
        found = [re.sub('\x1b\\[[0-9;]*m', '', line).split(': ', 1)[-1] for line in self.log if ' E (' in ' ' + line.replace('\x1b', ' ').replace('m', 'm ', 1) and 'NOT_FOUND' not in line]
        self.log.clear()
        return found
