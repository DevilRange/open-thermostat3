"""What the scripts of this folder for GDB have in common. Loaded by emulator_trace.py and emulator_picture.py."""
import os
import signal
import threading
import time

import gdb


def number(expression):
    return int(gdb.parse_and_eval(expression))


def argument(place):
    """An argument of the function that was just called. The breakpoint stands before the function has turned its register window,
    so the arguments are still in the registers of the caller; how far the window will turn is in PS."""
    turn = number('$ps') >> 16 & 3
    return number(f'$a{2 + 4 * turn + place}') & 0xFFFFFFFF


def return_at_once():
    """Leaves the function that was just called, as if it had done its work."""
    turn = number('$ps') >> 16 & 3
    back = number(f'$a{4 * turn}') & 0x3FFFFFFF | 0x40000000  # the two highest bits of a return address hold the turn
    gdb.execute(f'set $pc = {back:#x}')


def return_values(*values):
    """The same with a result: a number, or the up to four words of a small structure."""
    turn = number('$ps') >> 16 & 3
    for place, value in enumerate(values):
        gdb.execute(f'set $a{2 + 4 * turn + place} = {value}')
    return_at_once()


class At(gdb.Breakpoint):
    """Calls `action` whenever the program enters the function; stops there if that returns True."""
    hits = 0

    def __init__(self, address, action):
        super().__init__(f'*{address:#x}', type=gdb.BP_HARDWARE_BREAKPOINT, internal=True)
        self.silent = True
        self.action = action

    def stop(self):
        At.hits += 1
        return bool(self.action())


def run_until_stopped(quiet_s=60):
    """Lets the unit work until an action stops it. Returns where all threads stand if none of our functions was reached for `quiet_s` seconds: it hangs."""
    is_hanging = threading.Event()

    def watch():
        last, since = -1, time.monotonic()
        while time.monotonic() - since < quiet_s:
            time.sleep(1)
            if At.hits != last:
                last, since = At.hits, time.monotonic()
        is_hanging.set()
        os.kill(os.getpid(), signal.SIGINT)

    threading.Thread(target=watch, daemon=True).start()
    gdb.execute('continue', to_string=True)
    if not is_hanging.is_set():
        return None
    registers = ''.join(gdb.execute(f'x/{count}xw {device:#x}', to_string=True) for device, count in ((UART1, 12), (I2C0, 12), (NETWORK_CARD, 4)))
    return registers + gdb.execute('thread apply all -s backtrace 16', to_string=True)


def address_of(function):
    return int(gdb.parse_and_eval(f"(unsigned)&'{function}'"))


def break_functions(wishes):
    """"nvs_open=0x1102" lets this function do nothing and return the error, at every call; several with commas."""
    for wish in filter(None, wishes.split(',')):
        function, code = wish.split('=')
        At(address_of(function), lambda code=code: return_values(int(code, 0)))


def connect_room_sensor(temperature_c, answer=None):
    """The emulator has no AHT20. Ours is asked through these three functions, so its answers come in there. `answer` gives the last one instead."""
    raw = round((temperature_c + 50) / 200 * 2**20)
    driver = 'ot3::app::BuiltinSensorDriver::'
    At(address_of(driver + 'initialise()'), lambda: return_values(1))
    At(address_of(driver + 'start_measurement()'), lambda: return_values(1))
    At(address_of(driver + 'read_measurement()'), answer or (lambda: return_values(0, raw, 2**19)))


def calibrate_pll():
    gdb.execute('set var s_cur_pll_freq = 480')
    return_at_once()


def skip_calibration_of_pll():
    """From 5.5.7 on ESP-IDF calibrates the PLL once more at the start, and the emulator never says that this is done (github.com/espressif/qemu/issues/193).
    Older versions do not wait there; with -Os they do not even have this function."""
    if gdb.lookup_static_symbol('rtc_clk_bbpll_configure'):
        At(address_of('rtc_clk_bbpll_configure'), calibrate_pll)


def skip_wait_for_lcd(then_stop=False):
    """ESP-IDF waits there for a sign of the LCD unit, which the emulator does not have. With -Os the function has become a part of its only caller:
    then only the loop that ends it is left out."""
    function, loop = 'lcd_periph_trigger_quick_trans_done_event', 'while (!(lcd_ll_get_interrupt_status('
    if gdb.lookup_static_symbol(function):
        place, leave = address_of(function), return_at_once
    else:
        path = gdb.lookup_global_symbol('esp_lcd_new_i80_bus').symtab.fullname()  # in the same file
        # a released image names no folder of the computer that built it (firmware/build.sh)
        with open(path.replace('/toolchain', os.path.dirname(os.environ['IDF_PATH']), 1) if path.startswith('/toolchain/') else path, encoding='utf-8') as source:
            lines = list(source)
        line = max(number for number, text in enumerate(lines, 1) if loop in text)  # the last one in ESP-IDF 5.5.5 (774) and 5.5.7 (777)
        place = gdb.decode_line(f'{path}:{line}')[1][0].pc
        block = gdb.block_for_pc(place)
        while block.function is None or block.function.name != function:
            block = block.superblock

        def leave():
            gdb.execute(f'set $pc = {block.end:#x}')

    def skip():
        leave()
        return then_stop
    At(place, skip)


def skip_endless_waits(then_stop=False):
    """`then_stop`: after the last one of them."""
    skip_calibration_of_pll()
    skip_wait_for_lcd(then_stop)


def endless_loop():
    """The address of a jump to itself in internal memory, where the core needs nothing of the flash. Only once the program runs: before, its memory is empty."""
    function = address_of('esp_restart_noos')
    return function + gdb.selected_inferior().read_memory(function, 0x200).tobytes().index(b'\x06\xff\xff')


def stall_cores():
    """The emulator does not carry out esp_cpu_stall(), by which a crash or a restart stops the other core. That core would work on beside the crash report, and
    both would use the flash. So it is sent into an endless loop here, with its interrupts off, until the restart."""
    def stall():
        core, loop = argument(0), endless_loop()
        here = gdb.selected_thread()
        next(thread for thread in gdb.selected_inferior().threads() if thread.num == core + 1).switch()
        gdb.execute(f'set $pc = {loop:#x}')
        gdb.execute('set $ps = $ps | 15')
        here.switch()
    At(address_of('esp_cpu_stall'), stall)


def write_registers(values):
    gdb.execute('maintenance packet Qqemu.PhyMemMode:1', to_string=True)   # without it a write does not reach a register
    for address, value in values:
        gdb.execute(f'set {{unsigned int}}{address:#x} = {value}')
    gdb.execute('maintenance packet Qqemu.PhyMemMode:0', to_string=True)


UART0, UART1, I2C0, NETWORK_CARD = 0x60000000, 0x60010000, 0x60013000, 0x600CD000   # the card exists in the emulator only


def silence_devices():
    """The emulator resets the registers of these devices at a restart, but an interrupt that one of them has just raised stays raised: in the next start it is
    served without end, although the registers say that there is none (seen with all but UART 0; with the network card the second start hung if pages were asked for
    all the time). On a chip the reset takes the interrupt back."""
    everything = 0xFFFFFFFF
    uart_enabled, uart_clear = 0x0C, 0x10
    i2c_clear, i2c_enabled = 0x24, 0x28
    card_mode, card_reasons, card_enabled, mode_after_reset = 0x00, 0x04, 0x08, 0xA000
    At(address_of('esp_restart_noos'), lambda: write_registers([
        (UART0 + uart_enabled, 0), (UART0 + uart_clear, everything),   # here the played Bluetooth radio may be
        (UART1 + uart_enabled, 0), (UART1 + uart_clear, everything),
        (I2C0 + i2c_enabled, 0), (I2C0 + i2c_clear, everything),
        (NETWORK_CARD + card_enabled, 0), (NETWORK_CARD + card_mode, mode_after_reset), (NETWORK_CARD + card_reasons, everything),
    ]))


class OwnClock:
    """The counter behind esp_timer_get_time(), 16 for each microsecond. It stands still while the debugger holds the emulator, so it also gives the time from
    one start to the next, which nothing else does. The chip resets it at every restart, the emulator lets it go on."""
    OPERATION, LOAD_HIGH, LOAD_LOW, VALUE_HIGH, VALUE_LOW, LOAD = (0x60023000 + offset for offset in (0x04, 0x0C, 0x10, 0x40, 0x44, 0x5C))
    FREEZE_FOR_READING = 1 << 30

    def __init__(self):
        self.before = 0

    def since_start(self):
        write_registers([(self.OPERATION, self.FREEZE_FOR_READING)])
        high, low = (number(f'*(volatile unsigned int*){address:#x}') for address in (self.VALUE_HIGH, self.VALUE_LOW))
        return ((high << 32) + low) / 16e6

    def seconds(self):
        """Of all starts together."""
        return self.before + self.since_start()

    def restart(self):
        """What the chip does. To be called at `call_start_cpu0`, before the program reads the counter."""
        self.before = self.seconds()
        write_registers([(self.LOAD_HIGH, 0), (self.LOAD_LOW, 0), (self.LOAD, 1)])


class Panel:
    """The frame buffer in PSRAM, as the LCD unit would send it to the panel."""
    LINES = 480

    def __init__(self):
        self.address = 0
        At(address_of('lgfx::v1::Panel_RGB::writeCommand(unsigned long, unsigned int)'), self.remember)

    def remember(self):
        self.address = self.address or argument(0)

    def line(self, index):
        return number(f'(unsigned)((lgfx::v1::Panel_FrameBufferBase*){self.address:#x})->_lines_buffer[{index}]')

    def write_picture(self, path):
        """Returns where it begins and the bytes from line to line, more than one number if the lines do not follow each other."""
        first = self.line(0)
        distances = {self.line(index + 1) - self.line(index) for index in range(self.LINES - 1)}
        gdb.execute(f'dump binary memory {path} {first:#x} {first + self.LINES * max(distances):#x}')
        return first, distances
