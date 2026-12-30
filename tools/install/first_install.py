"""First installation of Open Thermostat on a DIYLESS Thermostat 3 over USB, and the way back.

Order: backup, install. Later, only if nothing else helps: restore. Without --write, install and restore only show what they would do.
If the original is back although you had installed Open Thermostat: trial says why. The other commands say it too, before they write.
While the tool is connected, the thermostat does not run and the heating is not controlled. It starts again by itself afterwards.
Do not connect while Open Thermostat is on trial: that ends the trial, and the original comes back."""
import argparse
import pathlib
import shlex
import subprocess
import sys

import endings
import last_trial
import saved_flash
import writing
from words import Lost, Stop

BAUD = 460800    # the fastest one that common USB converters manage; without meaning for a chip with USB of its own


def progress(what, done, total):
    if sys.stdout.isatty():
        print(f'\r   {what} {100 * done // total} %', end='\n' if done == total else '', flush=True)


def connect(options):
    try:
        from unit_link import Unit, ports
    except ImportError as error:
        raise Stop('The package "esptool" is missing or too old. Install it with: python -m pip install -r requirements.txt\n'
                   'If your system refuses that: docs/switch.md.') from error
    if not options.port:
        found = '\n'.join(ports()) or ('none. Is it a cable with data lines? If the screen of the thermostat is dark, touch it so that it lights up, and look again.')
        raise Stop(f'Say with --port where the thermostat is connected. Serial ports of this computer:\n{found}')
    print('From now on the thermostat does not run and nobody controls the heating, until this command ends. It starts again by itself.\n'
          'If this is interrupted (window closed, computer asleep, cable out): unplug the thermostat and plug it in again.', flush=True)
    return Unit(options.port, options.baud, progress)


def run(options, unit):
    if options.command == 'backup':
        is_way_back = saved_flash.make(unit, options.folder, print)
        last_trial.tell(unit, options.folder, print)
        return 0 if is_way_back else 3
    last_trial.tell(unit, options.folder, print)    # before anything is written: the next trial overwrites it
    if options.command == 'trial':
        return 0
    plan = writing.plan_install(unit, options.folder, options.file) if options.command == 'install' else writing.plan_restore(unit, options.folder)
    writing.show(plan, print)
    if options.write:
        writing.carry_out(unit, plan, print)
    else:
        print('Nothing was written. To do it, repeat the command with --write')
    return 0


def _place(text):
    return pathlib.Path(text).expanduser()


def parser():
    top = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = top.add_subparsers(dest='command', required=True)
    for name, text in (('backup', 'read the whole flash twice and keep it; writes nothing to the thermostat'),
                       ('install', 'put Open Thermostat beside the original, as a trial'),
                       ('restore', 'write the full backup back'),
                       ('trial', 'say how the last trial of Open Thermostat ended, and keep that in the folder; writes nothing to the thermostat'),
                       ('check', 'for developers: play the installation in the emulator')):
        command = commands.add_parser(name, help=text, description=text)
        command.add_argument('--folder', required=True, type=_place, help='folder of the backup, for example ~/thermostat-backup')
        if name in ('install', 'check'):
            command.add_argument('file', type=_place, help='the file open-thermostat3-VERSION-update.bin')
        if name != 'check':
            command.add_argument('--port', help='serial port, for example COM5, /dev/ttyACM0 or /dev/cu.usbmodem1101')
            command.add_argument('--baud', type=int, default=BAUD, help=f'speed of the port (default {BAUD}); 115200 if the connection fails')
        if name in ('install', 'restore'):
            command.add_argument('--write', action='store_true', help='really write; without it the command only shows what it would do')
    return top


def _once_more(arguments):
    words = ['python', sys.argv[0], *arguments]
    command = subprocess.list2cmdline(words) if sys.platform == 'win32' else shlex.join(words)
    goes_on = ' What has been written already is not written again.' if '--write' in arguments else ''
    return (f'What to do now: pull the cable out, plug it in again, and repeat the same command.{goes_on}\n   {command}\n'
            'If the port has another name now: without --port the tool lists the ports.\n'
            'If it breaks off again: another cable, another port of the computer, or the same command with --baud 115200, which takes four times as long.')


def main(arguments=None):
    options = parser().parse_args(arguments)
    unit = None
    try:
        if options.command == 'check':
            import emulator_check
            return emulator_check.play(options.folder, options.file, print)
        unit = connect(options)
        return run(options, unit)
    except Stop as stop:
        print(f'\n{stop}', file=sys.stderr)
        if isinstance(stop, Lost):
            print(_once_more(sys.argv[1:] if arguments is None else arguments), file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print('\nStopped. Nothing was written.', file=sys.stderr)
        return 1
    finally:
        if unit:
            unit.leave()


if __name__ == '__main__':
    endings.treat_like_ctrl_c()
    sys.exit(main())
