#!/usr/bin/env python3
"""Interrupts that promise to run without the flash cache, but do not. Usage: interrupt_check.py ELF

ESP_INTR_FLAG_IRAM says: this interrupt may come while the cache is off. Then everything it needs has to be in internal RAM, else the unit crashes.
The compiler and ESP-IDF look at the handler's own address only. This follows its calls through the finished program. Exit code 1 for:
- a handler with the flag, or a function that it calls, that is outside of internal RAM, or a constant or variable of theirs that is outside,
- a place that registers an interrupt and is not known here: look at it, then add it to PLACES.
Not seen: data that a handler gets as an argument, and calls through pointers. How many of these each handler has is printed; the handlers reached that way are named in BY_POINTER."""
import collections
import pathlib
import re
import struct
import subprocess
import sys

IRAM_FLAG = 0x400
# Registering function: (register of the flags, of the handler) in a windowed call.
REGISTER = {'esp_intr_alloc': ('a11', 'a12'), 'esp_intr_alloc_intrstatus': ('a11', 'a14'), 'gpio_install_isr_service': ('a10', None), 'gpio_isr_handler_add': (None, 'a11')}
# Places whose flags are not a constant in the program. True: with the flag; a name: the same, and this is the handler.
PLACES = {
    'esp_timer_impl_init': True,
    'btdm_intr_alloc': 'r_rwbtdm_isr_wrapper_hack',   # Bluetooth controller, closed library
    'esp_intr_alloc': False,                   # passes on what the places here say
    'gpio_isr_register_on_core_static': False,   # passes on what gpio_install_isr_service says
    'esp_lcd_new_i80_bus': False,
    'uart_driver_install': False,              # as long as the first option below is off
    'i2c_new_master_bus': False,               # the same with the second one
}
OPTIONS = ('CONFIG_UART_ISR_IN_IRAM=y', 'CONFIG_I2C_ISR_IRAM_SAFE=y')
# Handlers with the flag that are reached through pointers; the Wi-Fi interrupt does not go through the interrupt driver at all.
BY_POINTER = ('rtc_brownout_isr_handler', 'wDev_ProcessFiq', 'bt_bb_isr_wrapper')
# Ways out of internal RAM that Espressif accepts: (function, what it reaches).
ACCEPTED = {
    ('esp_crosscore_isr', 'task_wdt_timeout_abort'): 'a watchdog has struck, the unit restarts anyway',
    ('esp_crosscore_isr', 'esp_backtrace_print'): 'the same, its message',
    ('pp_post', 'wifi_log'): 'message when a queue is full',
}
MESSAGES = {'__assert_func', '_esp_error_check_failed', 'esp_rom_printf', 'abort'}

FUNCTION = re.compile(r'^([0-9a-f]{8}) <(.+)>:$')
INSTRUCTION = re.compile(r'^[0-9a-f]{8}:\s+(\S+)\s*(.*)$')
TARGET = re.compile(r'^(?:a\d+, )*[0-9a-f]+ <([^+]+)>$')
WINDOW = re.compile(r'^callx?(4|8|12)$')
LITERAL = re.compile(r'\(([0-9a-f]+)(?: <.*>)?\)$')


def literal(arguments):
    found = LITERAL.search(arguments)
    return int(found[1], 16) if found else None


def is_outside(address):
    return 0x3C000000 <= address < 0x3E000000 or 0x42000000 <= address < 0x44000000


class Program:
    def __init__(self, listing, elf=b''):
        self.functions, self.at, instructions = {}, {}, None
        for line in listing.splitlines():
            if name := FUNCTION.match(line):
                instructions = self.functions.setdefault(name[2], [])
                self.at[int(name[1], 16)] = name[2]
            elif instructions is not None and (found := INSTRUCTION.match(line)):
                instructions.append((found[1], found[2]))
        self.address = {name: address for address, name in self.at.items()}
        self.elf, self.sections = elf, []
        if elf:
            start, size, count = struct.unpack_from('<I', elf, 32)[0], *struct.unpack_from('<HH', elf, 46)
            for i in range(count):
                _, kind, _, address, offset, length = struct.unpack_from('<6I', elf, start + i * size)
                if kind == 1 and is_outside(address):
                    self.sections.append((address, offset, length))

    def is_text(self, address):
        """Constant that is a readable text: part of a message, not of the handler's work."""
        for start, offset, length in self.sections:
            if start <= address < start + length:
                text = self.elf[offset + address - start:][:400].split(b'\0')[0]
                return len(text) > 1 and all(32 <= c < 127 or c in b'\t\n\r\x1b' for c in text)
        return False

    def value(self, instructions, i, register):
        """Constant in the register before instruction i, None if it is not one."""
        for back, (operation, arguments) in enumerate(reversed(instructions[:i])):
            if (window := WINDOW.match(operation)) and int(register[1:]) >= int(window[1]):
                return None   # the called function has used this register
            if arguments.split(',')[0] == register and not operation.startswith(('s', 'b', 'call')):
                if operation == 'l32r':
                    return literal(arguments)
                if operation.startswith('mov') and not operation.startswith('movi') and arguments.count(',') == 1:   # a copy
                    return self.value(instructions, i - 1 - back, arguments.split(', ')[1])
                return int(arguments.split(',')[1], 0) if operation.startswith('movi') else None
        return None

    def target(self, instructions, i):
        operation, arguments = instructions[i]
        if operation.startswith('callx'):
            return self.at.get(self.value(instructions, i, arguments.strip()))
        found = TARGET.match(arguments) if operation.startswith(('call', 'j')) else None
        return found[1] if found else None

    def registrations(self):
        """(place, registering function, flags or None, handler or None)"""
        for place, instructions in self.functions.items():
            for i in range(len(instructions)):
                if (function := self.target(instructions, i)) in REGISTER:
                    flags, handler = (register and self.value(instructions, i, register) for register in REGISTER[function])
                    yield place, function, flags, self.at.get(handler)

    def ways_out(self, handler):
        """[(path, what is outside)] for everything that the handler reaches, and the number of calls that cannot be followed."""
        if is_outside(self.address[handler]):
            return [((handler,), 'its own code')], 0
        unknown, found, seen, waiting = 0, [], {handler}, collections.deque([(handler,)])
        while waiting:
            path = waiting.popleft()
            instructions = self.functions[path[-1]]
            for i, (operation, arguments) in enumerate(instructions):
                constant = literal(arguments) if operation == 'l32r' else None
                target = self.target(instructions, i)
                if operation.startswith('callx') and target is None:
                    address = self.value(instructions, i, arguments.strip())
                    unknown += address is None or is_outside(address)   # else it is in the chip's ROM
                if constant and 0x3C000000 <= constant < 0x3E000000 and not self.is_text(constant):
                    found.append((path, f'data at {constant:#x}'))
                elif target in self.functions and target not in MESSAGES and (path[-1], target) not in ACCEPTED:
                    if is_outside(self.address[target]):
                        found.append((path, target))
                    elif target not in seen:
                        seen.add(target)
                        waiting.append((*path, target))
        return found, unknown


def check(program):
    """({handler: calls that could not be followed}, complaints)"""
    handlers, complaints = {name for name in BY_POINTER if name in program.functions}, []
    registrations = list(program.registrations())
    pins_promise = any(flags is None or flags & IRAM_FLAG for _, function, flags, _ in registrations if function == 'gpio_install_isr_service')
    if pins_promise and 'gpio_intr_service' in program.functions:
        handlers.add('gpio_intr_service')   # ESP-IDF's own part, before the handlers of the pins
    for place, function, flags, handler in registrations:
        promises = pins_promise if function == 'gpio_isr_handler_add' else PLACES.get(place) if flags is None else bool(flags & IRAM_FLAG)
        if promises is None:
            complaints.append(f'{place} registers an interrupt and is not known: see PLACES')
        elif promises and function != 'gpio_install_isr_service':
            handler = promises if isinstance(promises, str) else handler
            if handler in program.functions:
                handlers.add(handler)
            else:
                complaints.append(f'{place} registers a handler that cannot be found in the program: see PLACES')
    unknown = {}
    for handler in sorted(handlers):
        found, unknown[handler] = program.ways_out(handler)
        for path, what in dict.fromkeys(found):
            complaints.append(f'outside of internal RAM: {what}, reached by {" > ".join(path)}')
    return unknown, complaints


def main():
    elf = pathlib.Path(sys.argv[1])
    listing = subprocess.run(['xtensa-esp32s3-elf-objdump', '-d', '--no-show-raw-insn', '-j', '.iram0.text', '-j', '.flash.text', elf], check=True, capture_output=True, text=True).stdout
    if re.search(r'\tl32r\t.*[^)]\n', listing):
        print('interrupts not checked: the compiler of this build (ESP-IDF 5.5.5) leaves out the table that tells code from data')
        return 0
    handlers, complaints = check(Program(listing, elf.read_bytes()))
    options = (elf.parent / 'sdkconfig').read_text().splitlines()
    complaints += [f'{option}: then PLACES no longer holds' for option in OPTIONS if option in options]
    if 'SysTickIsrHandler' not in handlers:
        complaints.append('the interrupt of the system clock was not found, so this check no longer understands the program')
    pointers = ', '.join(f'{name} {count}' for name, count in handlers.items() if count)
    text = f'interrupts that may come with the cache off: {", ".join(handlers)}\n'
    text += f'not followed: calls through pointers ({pointers or "none"}); nor is data that a handler gets as an argument\n'
    text += ''.join(f'INTERRUPT: {complaint}\n' for complaint in complaints)
    print(subprocess.run(['xtensa-esp32s3-elf-c++filt'], input=text, check=True, capture_output=True, text=True).stdout, end='')
    return 1 if complaints else 0


if __name__ == '__main__':
    sys.exit(main())
