"""State of the simulated thermostat: settings, measured values, and the answers built from them (specs 03a, 03b, 03c, 04b).

It behaves as spec 03 describes the original, including what the original does wrong with odd input (a field of the wrong
type is ignored and the answer is still OK). No heating control: measured values stay as the scenario sets them.
"""

import copy
import json
import math
import re
import time

import mock_update
from mock_scenarios import FIRST_VALUES, SCENARIOS

AWAY_C = 16.0
MIN_CH_C = 10
MAX_CH_C = 80
SENSOR_MODES = ('BuiltIn', 'MQTT', 'Bluetooth', 'External')
HEATING_MODES = ('off', 'heat', 'manual', 'cool')
WATER_MODES = ('off', 'water')
U8 = (0, 255)
# Whole-number fields of /save-config and the range the firmware accepts (03a 4.5).
WHOLE_NUMBERS = {
    'heatingAlgorithm': U8, 'outsideSource': U8, 'otMqttPub': U8, 'applType': U8, 'mqttHaStatePeriod': (1, 255),
    'dispActBrightness': U8, 'dispDimBrightness': U8, 'dispDimTimeout': U8, 'dispOffTimeout': U8,
    'sensorFaultCountIgnore': (0, 10), 'mqttPort': None, 'mqttConnectionTimeout': None, 'minBurnSec': None,
    'minOffSec': None, 'maxCyclesH': None, 'maxPreheatMin': None, 'legionellaDay': None,
}
RANGES = {'sensorFaultChangeThreshold': (0, 10), 'roomSpStep': (0.01, 1), 'roomSpMin': (5, 30), 'roomSpMax': (5, 30),
          'intSensorOffset': (-6.3, 6.3), 'extSensorOffset': (-6.3, 6.3), 'pidFloor': (0, 60)}
CUT_TO_WHOLE = ('roomSpMin', 'roomSpMax')
IGNORED_AT_ZERO = ('sensorFailureSp', 'pidIntegral')
# Request name -> name under which the value is read back.
READ_BACK = {'heatOnSensorFailure': 'heatOnSensorFail'}
FREE_WRONG_PASSWORDS = 4
LOCKS_S = (30, 60, 120, 240, 480, 900)  # after the 5th wrong password in a row, the 6th, ...
SECRETS = {'mqttPassword': 'mqttHasPassword', 'remotePassword': 'remoteHasPassword'}


class RequestError(Exception):
    """A request the thermostat refuses. Carries the status and the text of the answer."""

    def __init__(self, text, status=500):
        super().__init__(text)
        self.status = status


def read_fields(text):
    """The members of a JSON object. As in the original a broken text is no error: what stands before the break counts."""
    reader, fields, place = json.JSONDecoder(), {}, re.match(r'\s*\{?', text).end()
    if '{' not in text[:place]:
        return fields
    while name := re.compile(r'\s*("(?:[^"\\]|\\.)*")\s*:\s*').match(text, place):
        try:
            fields[json.loads(name[1])], end = reader.raw_decode(text, name.end())
        except ValueError:
            break
        comma = re.compile(r'\s*,').match(text, end)
        if not comma:
            break
        place = comma.end()
    return fields


def is_whole(value, limits):
    return isinstance(value, int) and not isinstance(value, bool) and limits[0] <= value <= limits[1]


def is_number(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def overlay(base, changes):
    """Puts nested dictionaries of changes over base."""
    for key, value in changes.items():
        if isinstance(value, dict) and isinstance(base.get(key), dict):
            overlay(base[key], value)
        else:
            base[key] = copy.deepcopy(value)


# Settings that only ours has, with their defaults; openWindowEn is in /algo-state, the others in /config-state.
EXTRAS = {'burnerProt': 0, 'bpRest': 0, 'bpLimit': 0, 'pidFloor': 0, 'sensorFallback': False, 'exhaustOther': False, 'boostDelta': 2.0, 'boostMinutes': 60}
WINDOW = 'openWindowEn'


class Thermostat:
    """All state of one simulated thermostat."""

    def __init__(self, scenario='normal', clock=time.time):
        """clock returns the Unix time in s; tests pass a fixed one."""
        self.clock = clock
        self.load(scenario)

    def load(self, scenario):
        """Starts afresh with the named scenario."""
        self.data = copy.deepcopy(FIRST_VALUES)
        self.change(SCENARIOS[scenario])

    def change(self, changes):
        overlay(self.data, changes)
        self._set_hold_end(self['hold']['lasts_s'])

    def _set_hold_end(self, lasts_s):
        self['hold']['until'] = int(self.clock()) + lasts_s if lasts_s else 0

    def __getitem__(self, part):
        return self.data[part]

    # ---- Answers ----
    def config_state(self):
        answer = dict(self['settings'], pidIntegral=self['status']['pidIntegralCurrent'])
        if self['extras']['closed']:
            answer.update(EXTRAS, extraSettings='FAILED')
        elif self['extras']['back'] and self._extras_in_use():
            answer['backInUse'] = self._extras_in_use()
        return answer

    def _extras_in_use(self):
        """Those that differ from their default."""
        stored = {name: self['settings'][name] for name in EXTRAS}
        in_use = {name: value for name, value in stored.items() if value is not None and value != EXTRAS[name]}
        return in_use | ({WINDOW: False} if self['algo'].get(WINDOW) is False else {})

    def answer_extras(self, fields):
        """/extras-seen: keeps or resets what is in use again."""
        if self['extras']['closed']:
            raise RequestError('The extra settings cannot be saved', 400)
        if fields.get('reset') is True:
            self['settings'].update(EXTRAS)
            self['algo'].pop(WINDOW, None)
        self['extras']['back'] = False

    def remove_extras(self):
        """Directly before the vendor's firmware starts. Afterwards they are as if never stored."""
        self['settings'].update(EXTRAS, pidFloor=None)
        self['algo'].pop(WINDOW, None)

    def system_status(self):
        """With the values that 3.0.0 lacks here and the corrected Home page needs (03e, B44 and B45; 03c, 3c-9)."""
        ours = {'notSaved': self['not_saved']} if self['not_saved'] else {}
        if 'now' in (burner := self.burner_protection()):  # not until the control has made its next pass
            ours['burnerProtectionNow'] = burner['now']
        names = ('chTemp', 'chTarget', 'outsideTemp', 'curveOutsideState', 'curveOutsideTemp')
        shared = {name: self['thermostat'][name] for name in names if name in self['thermostat']}
        return dict(self['status'], **self._wifi_signal(), **shared, **ours)

    def _wifi_signal(self):
        """The signal is only sent while the thermostat is in a network (03c 4.3)."""
        return {'wifiRssi': self['wifi']['rssi']} if self['wifi']['connected'] else {}

    def burner_protection(self):
        """/burner-protection, ours only (F05). A reduced start goes without the protection and counts nothing (decision 68)."""
        if self['status'].get('reducedStart'):
            return {}
        if self['settings']['burnerProt']:
            return self['burner']
        return {'day': {name: value for name, value in self['burner'].get('day', {}).items() if 'pause' not in name}}

    def system_data(self):
        settings = self['settings']
        names = ('chMax', 'chMin', 'sensorFailureSp')
        return dict(self['status'], **self._wifi_signal(), **{name: settings[name] for name in names}, **self['boiler_options'],
                    heatOnSensorFailure=settings['heatOnSensorFail'], pidIntegral=self['status']['pidIntegralCurrent'])

    def algo_state(self):
        shared = {'heatingAlgorithm': self['settings']['heatingAlgorithm']}
        return dict(self['algo'], **self['hybrid_settings'], **shared)

    def ota_state(self):
        """/ota-state, ours only (docs/features/F08-update-from-file.md, 9)."""
        update, settings = self['update'], self['settings']
        return {'installed': mock_update.installed(self), 'password': settings['webAuthEn'] and settings['webAuthHasPass'],
                **{name: update[name] for name in ('previous', 'slot', 'trial', 'passed', 'last', 'rollback')},
                **({'previous': None, 'looking': True} if update['looking'] else {})}

    def scan_results(self):
        scan = self['scan']
        answer = {'scanning': scan['polls_left'] > 0, 'empty': not scan['devices']}
        if scan['polls_left'] > 0:
            scan['polls_left'] -= 1
        found = scan['devices'] if scan['started'] else []
        return dict(answer, devices=found) if found else answer

    def push_message(self):
        """The JSON object the thermostat sends to every WebSocket client (03c 4.7)."""
        live, room = self['live'], self['room']
        manual = room['mode'] == 'manual'
        low, high = self._offered_range(manual)
        message = {
            'c_current': live['flow'] if manual else live['room'],
            'c_target': f"{room['manual_target'] if manual else room['target']:.1f}",
            'c_mode': room['mode'], 'c_action': live['action'], 'c_error': live['error'],
            'c_step': f"{self['settings']['roomSpStep']:.2f}", 'c_cool_avail': live['cooling_available'],
            'c_min': low, 'c_max': high,
            'w_current': live['water'], 'w_target': f"{self['water']['target']:.1f}",
            'w_mode': self['water']['mode'], 'w_action': live['water_action'],
            'holdMode': self['hold']['mode'],
        }
        if self['water']['range']:
            message['w_min'], message['w_max'] = self['water']['range']
        if self['hold']['mode'] != 'off':
            until = self['hold']['until']
            message.update(holdSetpoint=room['target'], holdUntil=until)
            if until and not self['hold']['has_clock']:
                message.update(holdUntil=0, holdLeft=until - int(self.clock()))
        return message

    def _offered_range(self, manual):
        settings, status = self['settings'], self['status']
        if not manual:
            return settings['roomSpMin'], settings['roomSpMax']
        limits = [value for value in (settings['chMax'], status['boilerMax'], status['boilerUpper']) if value and value > MIN_CH_C]
        return max(MIN_CH_C, settings['chMin']), min([MAX_CH_C, *limits])

    # ---- Changes ----
    def save_config(self, fields):
        """/save-config: every field on its own; what does not fit is ignored without a message. Returns the names it left out on purpose."""
        closed = (*EXTRAS, WINDOW) if self['extras']['closed'] else ()
        left_out = [name for name in fields if name in self['not_taken'] or name in closed]
        fields = {name: value for name, value in fields.items() if name not in left_out}
        for name, value in fields.items():
            if name in SECRETS:
                self._store_secret(name, value)
            elif name == 'webAuthPass':
                self._store_web_password(value)
            else:
                self._store_setting(name, value)
        if fields.get('webAuthEn') is True:
            self['settings']['webAuthEn'] = self['settings']['webAuthHasPass']
        self._follow_limits(fields)
        return left_out

    def _store_secret(self, name, value):
        if isinstance(value, str) and value:
            self['settings'][SECRETS[name]] = True

    def _store_web_password(self, value):
        if isinstance(value, str) and value:
            self['settings']['webAuthHasPass'] = True
            self['login'].update(password=value, sessions=[])

    def _store_setting(self, name, value):
        if name in IGNORED_AT_ZERO and value == 0:
            return
        if name == 'pidIntegral':
            self['status']['pidIntegralCurrent'] = value
            return
        target = self['hybrid_settings'] if name in self['hybrid_settings'] else self['settings']
        stored_as = READ_BACK.get(name, name)
        if stored_as in target and self._fits(name, value, target[stored_as]):
            target[stored_as] = int(value) if name in CUT_TO_WHOLE else value

    @staticmethod
    def _fits(name, value, present):
        if isinstance(present, (bool, str)):
            return type(value) is type(present)
        if not is_number(value):
            return False
        if name in WHOLE_NUMBERS:
            limits = WHOLE_NUMBERS[name]
            return isinstance(value, int) and (limits is None or limits[0] <= value <= limits[1])
        low, high = RANGES.get(name, (-math.inf, math.inf))
        return low <= value <= high

    def _follow_limits(self, fields):
        """CH min and max also move the manual setpoint (03a 4.6)."""
        room, settings = self['room'], self['settings']
        low, high = fields.get('chMin'), fields.get('chMax')
        if is_number(low):
            settings['chMin'] = low if low >= MIN_CH_C else 0
            room['manual_target'] = max(room['manual_target'], low)
        if is_number(high):
            room['manual_target'] = min(room['manual_target'], high)
        if settings['pidFloor'] is not None and settings['pidFloor'] < MIN_CH_C:
            settings['pidFloor'] = 0

    def save_sensor(self, fields):
        if fields.get('mode') in SENSOR_MODES:
            self['sensor']['sensorMode'] = fields['mode']
            self['status']['sensorType'] = fields['mode']
        if fields.get('mode') == 'Bluetooth':
            self['sensor']['bleAddr'] = str(fields.get('selectedDevice', 'null'))

    def save_schedule(self, fields):
        schedule = self['schedule']
        if isinstance(fields.get('skd_en'), bool):
            schedule['enabled'] = int(fields['skd_en'])
        if is_number(fields.get('tz_id')) and isinstance(fields.get('tz'), str):
            schedule['tz_id'] = fields['tz_id']
        if 'skd' in fields:
            text = fields['skd']
            schedule['schedule'] = text if isinstance(text, str) else json.dumps(text)

    def save_member_id(self, fields):
        value = fields.get('memberId')
        if not is_whole(value, U8):
            raise RequestError("Payload should contain a 'memberId' property of type uint8_t")
        self['boiler_options']['memberId'] = value

    def save_max_modulation(self, fields):
        level, repeat = fields.get('maxRelModLevel'), fields.get('loopMaxRelModLevel')
        if not is_whole(level, (0, 100)):
            raise RequestError("Payload should contain a 'maxRelModLevel' property of type uint8_t")
        if not isinstance(repeat, bool):
            raise RequestError("Payload should contain a 'loopMaxRelModLevel' property of type bool")
        self['boiler_options'].update(maxRelModLevel=level, loopMaxRelModLevel=repeat)

    def set_hold(self, fields):
        """/hold: temporary room setpoint (03b 4.5)."""
        mode, room, hold = fields.get('mode'), self['room'], self['hold']
        if mode not in ('off', 'boost', 'away', 'vacation'):
            raise RequestError('invalid mode')
        before = hold['before'] if hold['mode'] != 'off' else room['target']
        if mode == 'off':
            room['target'] = before
            hold.update(mode='off')
            return
        settings = self['settings']
        minutes = fields.get('minutes') or (settings['boostMinutes'] if mode == 'boost' else 0)
        default = before + settings['boostDelta'] if mode == 'boost' else AWAY_C
        room['target'] = min(fields.get('temp', default), settings['roomSpMax'])
        hold.update(mode=mode, before=before, lasts_s=minutes * 60)
        self._set_hold_end(minutes * 60)

    def algo_action(self, fields):
        action = fields.get('action')
        if action is None:
            raise RequestError('Error: missing action')
        effects = {'calibrate': {'calibrating': True}, 'cancel': {'calibrating': False}, 'reset': {},
                   'legionella': {'dhwBoost': True}}
        if action not in effects:
            raise RequestError('Error: unknown action')
        self['algo'].update(effects[action])

    def locked_for(self):
        """Seconds until a password is judged again. A test can set login.locked_for, then the lock does not end by itself."""
        login = self['login']
        return login['locked_for'] or max(0, math.ceil(login['locked_until'] - time.monotonic()))

    def judge_password(self, password):
        """True if it is right. Wrong ones in a row lock the login for longer and longer (03c 4.6)."""
        login = self['login']
        if password == login['password']:
            login['failures'] = 0
            return True
        locks = login['failures'] - FREE_WRONG_PASSWORDS
        login['failures'] += 1
        if locks >= 0:
            login['locked_until'] = time.monotonic() + LOCKS_S[min(locks, len(LOCKS_S) - 1)]
        return False

    def start_scan(self):
        if self['scan']['polls_left'] > 0:
            raise RequestError('already in scan mode')
        self['scan'].update(started=True, polls_left=self['scan']['length'])

    def receive(self, text):
        """A WebSocket message name=value (03c 4.7). Unknown ones are ignored."""
        name, _, value = text.partition('=')
        room, water = self['room'], self['water']
        if name == 'c_mode' and value in HEATING_MODES:
            room['mode'] = value
        elif name == 'w_mode' and value in WATER_MODES:
            water['mode'] = value
        elif name in ('c_target', 'w_target'):
            try:
                number = float(value)
            except ValueError:
                return
            if name == 'w_target':
                water['target'] = number
            else:
                room['manual_target' if room['mode'] == 'manual' else 'target'] = number
