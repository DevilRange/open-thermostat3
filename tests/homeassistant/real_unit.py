"""The device image in the emulator, what is true for it, and how Home Assistant is compared with that. For whole_unit.py and failures.py."""
import os
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.append(str(ROOT / 'tests/network/emulated'))
import web_check  # noqa: E402
from house import wait_until  # noqa: E402
from lab import BROKER_PORT, PASSWORD, USER, WORK  # noqa: E402
from living_boiler import LivingBoiler  # noqa: E402
from time_server import ADDRESS, TimeServer  # noqa: E402

BROKER_FOR_THE_UNIT = {'mqttAddress': '10.0.2.100', 'mqttPort': 1883}  # firmware/emulate.sh passes it on to BROKER_PORT
WEB_PORT, DEBUG_PORT, NETWORK_PORT = 18080, 18081, 18082
PATIENCE = float(os.environ.get('OT3_PATIENCE', '2'))  # for a computer under load
LONGEST_S = int(os.environ.get('OT3_UNIT_SECONDS', '3000'))
KP, FLOOR, CH_MAX = 20, 37, 56
ROOM, OUTSIDE, SECOND_ROOM = 20.0, -4.5, 18.5
ON_LEVEL, DIM_LEVEL = 200, 90
SETTINGS = {'heatingAlgorithm': 0, 'pidKp': KP, 'pidKi': 0.0001, 'pidFloor': FLOOR, 'chMax': CH_MAX, 'outsideSource': 2, 'openWindowEn': False, 'sensorFallback': True,
            'dispActBrightness': ON_LEVEL, 'dispDimBrightness': DIM_LEVEL, 'dispDimTimeout': 0, 'dispOffTimeout': 0}
COMMANDS = '/cmnd/things/thermostat/properties/'
STATE = '/stat/things/thermostat/properties'
NOT_IN_THE_EMULATOR = {
    'ble': 'no Bluetooth yet', 'owm': 'the emulator has no internet',
    'wapi': 'the emulator has no internet'}
# Entities without a value of boiler, sensors or settings. A button that was never pressed is `unknown`. The signal is the fixed one of the emulator's radio.
FIXED = {'btnDisplayOn': 'unknown', 'btnDisplayOff': 'unknown', 'btnDisplayDimOn': 'unavailable', 'wifiRssi': '-50'}


class Unit:
    """The emulator. `mac` and `sent` as house.py wants them."""

    def __init__(self, house):
        self.house, self.mac = house, None
        self.boiler = LivingBoiler(WORK / 'uart')
        self.room, self.outside = ROOM, OUTSIDE
        self.room_now, self.target = ROOM, None
        self.pushed_at, self.pushes_room, self.push_every_s, self.pushed = None, True, 20, 0  # the other sensors of the house, see _other_sensors
        self.builtin, self.debugger = None, None  # what the built-in sensor measures, see connect_builtin
        self.launches, self.clock = 0, None
        web_check.PORT = WEB_PORT
        self.launch()

    def launch(self, keeps_flash=False):
        """Power on. With `keeps_flash` it goes on with the settings from before."""
        self.launches += 1
        self.console = WORK / ('unit.console' if self.launches == 1 else f'unit_{self.launches}.console')
        (WORK / 'uart').unlink(missing_ok=True)
        environment = {**os.environ, 'OT3_WEB_PORT': str(WEB_PORT), 'OT3_BROKER_PORT': str(BROKER_PORT), 'OT3_KEEP_FLASH': str(int(keeps_flash)),
                       'OT3_FRAMES_PORT': str(NETWORK_PORT)}
        self.process = subprocess.Popen([ROOT / 'firmware/emulate.sh', 'emulator', str(LONGEST_S), '-serial', f'unix:{self.boiler.path},server=on,wait=off',
                                         '-gdb', f'tcp:127.0.0.1:{DEBUG_PORT}', '-S'], env=environment, stdout=self.console.open('w'), stderr=subprocess.STDOUT, start_new_session=True)
        self.started = time.monotonic()
        self.boiler.start()
        self._skip_the_wait_for_the_panel()
        if not wait_until(self._answers, 120 * PATIENCE, 1):
            raise RuntimeError(f'the web page does not answer, see {self.console}')
        if self.clock:
            self.clock = TimeServer(NETWORK_PORT)

    def start_clock(self):
        """Until now the unit has no time, as without internet."""
        self.clock = TimeServer(NETWORK_PORT)
        web_check.save(sntpServer1=ADDRESS)
        return wait_until(lambda: self.clock.answers, 60 * PATIENCE)

    def cut_power(self):
        """No goodbye to anybody."""
        subprocess.run(['pkill', '-KILL', '-s', str(self.process.pid)], check=False)  # the emulator has a process group of its own
        self.process.wait(20)

    def _skip_the_wait_for_the_panel(self):
        """The debugger ends two waits that the emulator cannot end, and leaves; as in tests/network/emulated/run_unit.sh."""
        skip = f"python import sys; sys.path.insert(0, '{ROOT}/tests/device'); from emulator_gdb import skip_endless_waits; skip_endless_waits(then_stop=True)"
        Unit._debug('unit.gdb', skip, 'continue')

    @staticmethod
    def _debug(log, *commands, **environment):
        """GDB does this with the running unit, and leaves it alone afterwards."""
        steps = [part for command in ('set pagination off', f'target remote 127.0.0.1:{DEBUG_PORT}', *commands, 'detach') for part in ('-ex', command)]
        return subprocess.Popen([os.environ['OT3_GDB'], '-nx', '-batch', *steps, ROOT / 'firmware/build/emulator/open_thermostat3_emulator.elf'], env={**os.environ, **environment},
                                stdin=subprocess.DEVNULL, stdout=(WORK / log).open('w'), stderr=subprocess.STDOUT)

    def connect_builtin(self, value):
        """The emulator has no built-in sensor (AHT20), so the debugger answers for it, as in tests/device."""
        self.builtin = value
        self.debugger = self._debug('sensor.gdb', f'source {HERE}/unit_in_gdb.py', OT3_PLAY=f'sensor {value}', OT3_STOP=str(WORK / 'sensor.stop'))

    def disconnect_builtin(self):
        (WORK / 'sensor.stop').touch()
        self.debugger.wait(60 * PATIENCE)
        self.builtin = None

    def let_an_hour_pass(self):
        """Only for the counts of F05, which take in an hour when it is over."""
        self._debug('hour.gdb', f'source {HERE}/unit_in_gdb.py', OT3_PLAY='hour').wait(60 * PATIENCE)

    @staticmethod
    def _answers():
        try:
            return web_check.ask('GET', '/login', timeout=3)[0] == 200
        except OSError:
            return False

    @property
    def sent(self):
        return [message for message in list(self.house.ear.messages) if self.mac and self.mac in message[1] and '/cmnd/' not in message[1]]

    @property
    def states(self):
        return [message for message in self.sent if message[1].endswith(STATE)]

    def connect(self):
        """As the user does it, on the web page."""
        web_check.save(**BROKER_FOR_THE_UNIT, mqttUser=USER, mqttPassword=PASSWORD, **SETTINGS)
        found = wait_until(lambda: next((re.search('_([0-9A-F]{12})/', topic) for _, topic, _, _ in list(self.house.ear.messages) if topic.endswith('/avail')), None), 60 * PATIENCE)
        if not found:
            raise RuntimeError('the unit does not come to the broker')
        self.mac = found.group(1)
        threading.Thread(target=self._other_sensors, daemon=True).start()

    def publish(self, name, payload):
        return self.house.ha.call('mqtt.publish', topic=f'diyless_thermostat_{self.mac}{COMMANDS}{name}', payload=str(payload))

    def _other_sensors(self):
        """Two other sensors of the house. Not through Home Assistant, because they go on while it restarts."""
        while True:
            for name, value, is_sent in (('temperature', self.room, self.pushes_room), ('outside_temperature', self.outside, True)):
                if is_sent:
                    self.house.ear.client.publish(f'diyless_thermostat_{self.mac}{COMMANDS}{name}', str(value))
                    self.pushed += 1
            self.pushed_at = time.monotonic()
            time.sleep(self.push_every_s)

    def entity(self, unique):
        row = self.house.ha.entities().get(unique.format(self.mac))
        return row and row['entity_id']


FILTER_S = 600  # the room filter takes 1/120 of the difference per second: 1.5 K are down to 0.05 K after about 410 s


class nearly:  # noqa: N801  (used like a function)
    """A number that may differ a little."""

    def __init__(self, value, by=0.01):
        self.value, self.by = value, by

    def __call__(self, shown):
        return abs(float(shown) - self.value) <= self.by

    def __repr__(self):
        return f'{self.value} +/- {self.by}'


def truth_of_boiler(unit):
    """What boiler and STM32 have. Keys: the object of the entity in the table of specs/03d-mqtt.md, 4.7."""
    boiler, now = unit.boiler, unit.boiler.now
    if boiler.is_silent:
        return {'otConnState': False, **{name: 'unavailable' for name in ('otFlameLevel', 'otFlameState', 'otCHTemperature', 'otCHSetpoint', 'otCHActive', 'otCHUpper', 'otCHMax', 'otCHPressure', 'otCHRetTemp',
                                                 'otDhwState', 'otDhwTemp', 'otDhwTemp2', 'otOutdoorTemp', 'otExhaustTemp', 'otDiagnostics', 'otFault', 'otFaultCode', 'otFaultFlags')}}
    flags = [(0, 'service required'), (2, 'low water pressure'), (3, 'gas/flame fault'), (4, 'air pressure fault'), (5, 'water over-temp')]
    told = ', '.join(text for bit, text in flags if now['fault_flags'] >> bit & 1)
    return {'otFlameLevel': nearly(now['modulation']), 'otFlameState': boiler.burns, 'otCHTemperature': nearly(now['flow']), 'otCHSetpoint': nearly(boiler.flow_order),
            'otCHActive': boiler.heats, 'otCHUpper': nearly(now['heating_limit']), 'otCHMax': nearly(now['heating_max']), 'otCHPressure': nearly(now['pressure']),
            'otCHRetTemp': nearly(now['back']), 'otDhwState': boiler.taps, 'otDhwTemp': nearly(now['hot_water']), 'otDhwTemp2': nearly(now['hot_water_2']),
            'otOutdoorTemp': nearly(now['outside']), 'otExhaustTemp': nearly(now['exhaust']), 'otDiagnostics': boiler.diagnostic, 'otFault': boiler.fault,
            'otFaultCode': nearly(now['fault_code']), 'otFaultFlags': told or 'unknown', 'otConnState': True}


def truth_of_the_rest(unit, room_source, schedule=False):
    """Sensors, settings and screen. `room_source`: 'mqtt' or 'wired'."""
    boiler = unit.boiler
    age = time.monotonic() - (unit.pushed_at or 0)
    here = {'piFactorI': lambda shown: abs(boiler.flow_order - max(10, min(CH_MAX, float(shown) + KP * (unit.target - unit.room_now)))) < 0.6 if boiler.heats else float(shown) >= FLOOR,
            'mqttOutSenTemp': nearly(unit.outside), 'mqttOutSenConnState': True, 'mqttOutSenState': True, 'mqttOutSenLastSeen': nearly(age, 9 * PATIENCE), 'outdoorTemp': nearly(unit.outside),
            'scheduleState': schedule, 'dispLit': True, 'dispDim': False, 'dispOnLvl': nearly(ON_LEVEL), 'dispDimLvl': nearly(DIM_LEVEL), 'dispCurrLvl': nearly(ON_LEVEL),
            'ambLight': nearly(boiler.now['light']), 'uptime': lambda shown: 0 < float(shown) <= time.monotonic() - unit.started + 2, 'roomFallback': False}
    # F04: the built-in sensor has a value beside another source, too.
    here |= dict.fromkeys(('intSenTemp', 'intSenConnState', 'intSenState'), 'unavailable') if unit.builtin is None else {
        'intSenTemp': nearly(unit.builtin, 0.06), 'intSenConnState': 'unknown', 'intSenState': False}
    pushed = {'mqttSenTemp': nearly(unit.room), 'mqttSenConnState': True, 'mqttSenState': True, 'mqttSenLastSeen': nearly(age, 9 * PATIENCE)}
    wired = {'stmExtSenTemp': nearly(boiler.now['wired']), 'stmExtSenConnState': True, 'stmExtSenState': True, 'stmExtSenLastSeen': nearly(3, 9 * PATIENCE)}
    return {**here, **(pushed if room_source == 'mqtt' else wired)}


def fits(shown, wanted):
    if callable(wanted):
        try:
            return wanted(shown)
        except (TypeError, ValueError):  # the boiler or the unit has no number yet
            return False
    return shown == {True: 'on', False: 'off'}.get(wanted, wanted)


def compare(house, unit, name, truth, seconds=60):
    """All entities of the unit against the truth, until everything fits or the time is over. Returns those without a value."""
    def differences():
        states, now = house.ha.states(), truth()
        shown = {unique.replace(f'diyless_{unit.mac}_', ''): states[row['entity_id']]['state'] for unique, row in register.items() if unique.startswith(f'diyless_{unit.mac}_')}
        wrong.clear()
        wrong.extend(f'{key}: shown {shown.get(key)!r}, is {"a number that fits" if callable(wanted) and not isinstance(wanted, nearly) else repr(wanted)}'
                     for key, wanted in now.items() if not fits(shown.get(key, 'missing'), wanted))
        others.clear()
        others.update({key: value for key, value in shown.items() if key not in now})
        return not wrong
    register, wrong, others = house.ha.entities(), [], {}
    done = wait_until(differences, seconds * PATIENCE, 1)
    house.report.check(f'{name}: {len(truth())} entities show what is really there', done, wrong)
    return others


def climates(house, unit, wanted, name):
    """The three climates; `wanted`: prefix -> (mode, target, current temperature, action)."""
    def shown():
        result = {}
        for prefix in wanted:
            state = house.ha.state(unit.entity(f'diyless_{prefix}_{{}}'))
            result[prefix] = (state['state'], *(state['attributes'].get(key) for key in ('temperature', 'current_temperature', 'hvac_action')))
        return result
    house.report.check(f'{name}: the climates show what is really there', wait_until(lambda: shown() == wanted, 30 * PATIENCE, 1), f'shown {shown()}, wanted {wanted}')


def matches(state, key, value):
    shown = state['state'] if key == 'state' else state['attributes'].get(key)
    return nearly(value)(shown) if isinstance(value, float) and shown is not None else shown == value


def differs(house, shows):
    """What Home Assistant shows otherwise than wanted. `shows`: entity -> {'state' or an attribute: value}."""
    now = {entity: house.ha.state(entity) for entity in shows}
    return [f'{entity} {key}: shown {now[entity]["state"] if key == "state" else now[entity]["attributes"].get(key)!r}, wanted {value!r}'
            for entity, wanted in shows.items() for key, value in wanted.items() if not matches(now[entity], key, value)]


def jumps(house, shows, start):
    """Where a value was right and then wrong again, in every change that Home Assistant has reported since `start`, however short."""
    found = []
    for entity, wanted in shows.items():
        changes = [new for when, changed, _, new in list(house.ha.changes) if when >= start and changed == entity and new]
        for key, value in wanted.items():
            was_right = False
            for new in changes:
                is_right = matches(new, key, value)
                if was_right and not is_right:
                    found.append(f'{entity} {key}: {value!r}, then {new["state"] if key == "state" else new["attributes"].get(key)!r}')
                was_right = was_right or is_right
    return found


def obeys(house, unit, name, act, condition, shows):
    """`act` is done in Home Assistant, `condition` looks at what the boiler is ordered to do. Afterwards Home Assistant has to show the new values, and
    must not jump back while the next two states of the unit come in."""
    before, start = (unit.boiler.flow_order, unit.boiler.orders), time.monotonic()
    if condition():
        house.report.check(f'{name}: proves nothing, the boiler has this order already', False)
        return
    error = act()
    done = wait_until(condition, 90 * PATIENCE, 0.2)
    order = f'{before[0]}, orders {before[1]} -> {unit.boiler.flow_order}, orders {unit.boiler.orders}'
    house.report.check(f'{name}: at the boiler after {time.monotonic() - start:.1f} s ({order})', done and not error, f'error {error}')
    if not shows:
        return
    if not wait_until(lambda: not differs(house, shows), 30 * PATIENCE, 0.2):
        house.report.check(f'{name}: shown in Home Assistant', False, differs(house, shows))
        return
    states = len(unit.states)
    if not wait_until(lambda: len(unit.states) >= states + 2, 60 * PATIENCE, 0.2):
        house.report.check(f'{name}: two more states come', False)
        return
    wrong = differs(house, shows) + jumps(house, shows, start)
    house.report.check(f'{name}: shown in Home Assistant, no jump back in two more states', not wrong, wrong)
