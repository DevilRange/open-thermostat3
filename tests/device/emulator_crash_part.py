"""One part of the unit crashes on purpose, start after start: what the reduced start makes of it (design decision 68), what the boiler hears, what is written.

Runs inside of GDB, started by firmware/debug_emulator.sh.
  OT3_CRASH           the part, see PARTS
  OT3_CRASH_AFTER_MS  its first call after so many ms of a start crashes (default 0)
  OT3_CRASH_WITH_ROOM=1  only for "heating": its first call that has a room temperature
  OT3_CRASH_STARTS    it crashes in so many starts only and works afterwards (default: always)
  OT3_STARTS          how many starts are watched (default 12), the last one for OT3_LAST_MS (default 0)
  OT3_WAIT_MIN        minutes until everything is tried again (default 2 instead of 60, later 4 instead of 360)
  OT3_REDUCED=0       the unit without the reduced start
  OT3_PICTURE_MS      when the picture of each start is taken, to FILE.start1.raw and so on (default: none)
Times are seconds of the unit's own clock, from the first code of our program on; so the boot loader counts to the start before. What has to be told in ms from outside
are ticks of FreeRTOS, which fall behind while the debugger holds the unit. A busy computer makes the unit slower than its clock. The room is cold (17 degrees); whether heating is
wanted at all stands in the settings (OT3_SETTINGS). The calls that write to the flash are counted in our program only. What the boot loader writes shows in the flash
itself (OT3_FLASH, from debug_emulator.sh), which is compared before and after it."""
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_boiler import WORD, word_in  # noqa: E402
from emulator_gdb import At, OwnClock, Panel, address_of, argument, connect_room_sensor, number, return_values, run_until_stopped, silence_devices, skip_endless_waits, stall_cores  # noqa: E402

PARTS = {
    'none': None,
    'bluetooth': 'ot3::bluetooth::Radio::start()',
    'mqtt': 'ot3::network::start_mqtt(ot3::network::Unit&)',
    'weather': 'ot3::network::WeatherPart::pass(bool)',
    'network': 'ot3::network::WifiPart::start(unsigned long)',
    'heating': 'ot3::control::Controller::run(unsigned long, ot3::control::Orders const&, ot3::control::LinkState const&, ot3::control::HybridPort&)',
    'screen': 'ot3::display::Display::pass(ot3::screen::View const&, ot3::display::LightSettings const&)',
    'page': 'ot3::network::start_web(ot3::network::Unit&, ot3::network::WifiPart&, std::span<ot3::network::ExtraRoute const, 4294967295u>)',
}
AREAS = {'boot loader and table': (0, 0x9000), 'nvs': (0x9000, 0xE000), 'list of starts': (0xE000, 0x10000),
         'programs': (0x10000, 0x7B0000), 'own area': (0x7B0000, 0x7F0000), 'crash report': (0x7F0000, 0x800000)}
MINUTE_MS = 60_000
HEATING_BIT = 0x0100
FLOW_SETPOINT_ID = 1
part = os.environ.get('OT3_CRASH', 'none')
after_ms, last_ms, picture_ms = (int(os.environ.get(name, '0')) for name in ('OT3_CRASH_AFTER_MS', 'OT3_LAST_MS', 'OT3_PICTURE_MS'))
needs_room = os.environ.get('OT3_CRASH_WITH_ROOM') == '1'
crash_starts, watched_starts = int(os.environ.get('OT3_CRASH_STARTS', '1000000')), int(os.environ.get('OT3_STARTS', '12'))
wait_ms = int(os.environ.get('OT3_WAIT_MIN', '2')) * MINUTE_MS


class Start:
    def __init__(self, count, first_line=''):
        self.count, self.words, self.flash, self.calls, self.first_line = count, [], {}, 0, first_line
        self.crashed, self.has_picture, self.room_known_at = False, False, 0.0


class Times:
    """In seconds of the unit, over all starts."""
    began = before = ended = last_word = silent_since = 0.0


clock = OwnClock()
now = Start(0)
crashes = 0
flash_before = b''


def flash_changes():
    """What is different in the flash since the last time this was asked, whoever wrote it."""
    global flash_before
    page = 4096
    with open(os.environ['OT3_FLASH'], 'rb') as flash:
        content = flash.read()
    changed = {}
    for at in range(0, len(flash_before), page):
        if flash_before[at:at + page] != content[at:at + page]:
            name = area_of(at)
            changed[name] = changed.get(name, 0) + sum(a != b for a, b in zip(flash_before[at:at + page], content[at:at + page], strict=True))
    flash_before = content
    return ', '.join(f'{name} {count} bytes' for name, count in sorted(changed.items())) or 'nothing'


def ticks():
    return number('(unsigned)xTickCount')


def area_of(address):
    return next((name for name, (first, end) in AREAS.items() if first <= address < end), hex(address))


def heating_words(words):
    return [(second, 'on' if word & HEATING_BIT else 'off') for second, word in words if word >> 16 & 0xFF == 0]


def report(file):
    """What the start has done that has just ended."""
    about_heating = heating_words(now.words)
    words = f'{len(now.words)} words from {now.words[0][0]:.1f} to {now.words[-1][0]:.1f} s' if now.words else 'no word'
    last_second = now.words[-1][0] if now.words else 0
    ends_of_states = [second for second, _ in about_heating[1:]] + [last_second]   # what a word says holds until the next one about heating
    asked = [(begin, end - begin) for (begin, state), end in zip(about_heating, ends_of_states, strict=False) if state == 'on']
    heating = f'asked for from {asked[0][0]:.1f} s on, for {sum(length for _, length in asked):.1f} s up to the last word' if asked else 'never asked for'
    ends = f' (first word about it: {about_heating[0][1]}, last one: {about_heating[-1][1]} at {about_heating[-1][0]:.1f} s)' if about_heating else ''
    flow = next((f'; first flow setpoint {(word & 0xFFFF) / 256:g} at {second:.1f} s' for second, word in now.words if word >> 16 & 0xFF == FLOW_SETPOINT_ID), '')
    room = f'first room value read at {now.room_known_at:.2f} s' if now.room_known_at else 'no room value'
    first = f', first word about heating at {about_heating[0][0]:.2f} s' if about_heating else ''
    print(f'    boiler: {words}; heating {heating}{ends}{flow}; {room}{first}', file=file)
    flash = ', '.join(f'{name}: {writes} writes with {size} bytes, {erased} bytes erased' for name, (writes, size, erased) in sorted(now.flash.items()))
    print(f'    flash: {flash or "nothing written"}; {part} called {now.calls} times', file=file, flush=True)


def on_decision():
    rules = f"(('ot3::update::Updater'*){argument(0):#x})->facts_.reduced_start"
    gdb.execute(f'set var {rules}.first_wait_ms = {wait_ms}')
    gdb.execute(f'set var {rules}.later_wait_ms = {2 * wait_ms}')
    if os.environ.get('OT3_REDUCED') == '0':
        gdb.execute(f'set var {rules}.is_allowed = false')


def on_reset(file):
    """The first thing of our program in every start, right behind the boot loader."""
    global now
    changes = flash_changes()
    clock.restart()
    Times.before, Times.began, Times.silent_since = Times.began, clock.before, Times.last_word
    if now.count:
        report(file)
        print(f'    it worked for {Times.ended - Times.before:.1f} s; to the next start {Times.began - Times.ended:.1f} s more', file=file)
        print(f'    changed by the boot loader: {changes}', file=file, flush=True)
    now = Start(now.count + 1, f'after a {"crash" if now.crashed else "restart"}' if now.count else 'with power')


def on_end(file):
    """The last thing of our program, behind the crash report."""
    print(f'start {now.count} has changed in the flash: {flash_changes()}', file=file, flush=True)


def on_start(file):
    updater = f"(('ot3::app::Application'*){argument(0):#x})->update_.updater_"
    left_out = ['nothing', 'Bluetooth, MQTT, weather', 'these and the network'][int(gdb.parse_and_eval(f'(int){updater}.is_reduced_ + (int){updater}.leaves_out_network_'))]
    print(f'start {now.count} {now.first_line}: the unit says {gdb.parse_and_eval('s_reset_reason')}; left out: {left_out}; still to wait: {number(updater + ".facts_.reduced_wait_ms")} ms', file=file, flush=True)
    return now.count == watched_starts and not last_ms and finish(file, 'its begin')


def finish(file, moment):
    """The last line, which debug_emulator.sh looks for."""
    print('NO END: nothing has crashed' if PARTS[part] and not crashes else f'end at {moment} of start {now.count}, after {crashes} crashes', file=file)
    return True


def has_room():
    return bool(number(f"(int)(('ot3::control::Orders'*){argument(2):#x})->room.valid"))


def on_part():
    global crashes
    now.calls += 1
    if now.count <= crash_starts and ticks() >= after_ms and (not needs_room or has_room()):
        now.crashed, Times.ended = True, clock.seconds()
        crashes += 1
        gdb.execute(f"set $pc = {address_of('abort'):#x}")


def on_restart():
    if not now.crashed:
        Times.ended = clock.seconds()


def on_measurement():
    now.room_known_at = now.room_known_at or clock.since_start()
    return_values(0, round((17.0 + 50) / 200 * 2**20), 2**19)


def on_word(file):
    length = argument(2)
    frame = gdb.selected_inferior().read_memory(argument(1), length).tobytes()
    if length <= 11 or frame[2] != WORD:
        return
    had_one_about_heating = bool(heating_words(now.words))
    seconds = clock.seconds()
    now.words.append((seconds - Times.began, word_in(frame)))
    is_about_heating = not had_one_about_heating and bool(heating_words(now.words))
    if Times.silent_since and (len(now.words) == 1 or is_about_heating):
        what = f'first word about heating ({heating_words(now.words)[0][1]})' if is_about_heating else 'first word'
        print(f'    {what} at {now.words[-1][0]:.1f} s, {seconds - Times.silent_since:.1f} s after the last word of the start before', file=file, flush=True)
    Times.last_word = seconds


def on_flash(address, size, is_erased):
    name = area_of(address)
    writes, written, erased = now.flash.get(name, (0, 0, 0))
    now.flash[name] = (writes, written, erased + size) if is_erased else (writes + 1, written + size, erased)


def on_pass(file):
    if picture_ms and not now.has_picture and ticks() >= picture_ms:
        now.has_picture = True
        panel.write_picture(f'{os.environ["OT3_FILE"]}.start{now.count}.raw')
    if now.count < watched_starts or ticks() < last_ms:
        return False
    report(file)
    return finish(file, f'{clock.since_start():.1f} s')


skip_endless_waits()
stall_cores()
if os.environ.get('OT3_KEEP_INTERRUPTS') != '1':
    silence_devices()
connect_room_sensor(17.0, on_measurement)
panel = Panel()
At(address_of('ot3::update::Updater::decide_what_starts()'), on_decision)
At(address_of('esp_restart'), on_restart)
At(address_of('esp_flash_write'), lambda: on_flash(argument(2), argument(3), False))
At(address_of('esp_flash_erase_region'), lambda: on_flash(argument(1), argument(2), True))
if PARTS[part]:
    At(address_of(PARTS[part]), on_part)
with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as lines:
    At(address_of('uart_write_bytes'), lambda: on_word(lines))
    At(address_of('call_start_cpu0'), lambda: on_reset(lines))
    At(address_of('esp_restart_noos'), lambda: on_end(lines))
    At(address_of('ot3::app::Application::start_boiler()'), lambda: on_start(lines))
    At(address_of('ot3::app::Application::pass()'), lambda: on_pass(lines))
    if stands_at := run_until_stopped():
        print(f'NO END: it hangs in start {now.count} at {clock.since_start():.1f} s, counter of FreeRTOS {ticks()}\n{stands_at}', file=lines)
gdb.execute('kill')
