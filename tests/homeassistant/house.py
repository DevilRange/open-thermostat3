"""What the tests in run.py share: the house, the checks and the comparison of a message with what Home Assistant shows."""
import json
import re
import time

from lab import Broker, HomeAssistant, Listener, Thermostat, wait_until

# Values of a usual evening, as the thermostat has them from the boiler and its sensors.
EVENING = {'room': 20.4, 'outside': 3.5, 'flow_setpoint': 45, 'ch_active': True, 'flame': True, 'flow': 41.26, 'return': 35.5, 'dhw': 48.04, 'dhw2': 47,
           'boiler_outside': 3.5, 'pressure': 1.44, 'exhaust': 80, 'modulation': 37, 'max_ch': 75, 'integral': 12.34, 'builtin': 20.4,
           'src_builtin': {'selected': True, 'connected': True, 'temp': 20.4, 'seen': None}, 'rssi': -61, 'display_level': 150, 'display_lit': True, 'ambient': 123}
USUAL = {'chMode': 'heat', 'roomSp': 21, 'chMin': 37, 'chLimit': 56, 'optStart': False, 'tz': 'UTC0'}
STATE, AVAILABILITY = '/stat/things/thermostat/properties', '/avail'
OWN = ('diyless_boost_{}', 'diyless_{}_roomFallback')  # the entities that only our firmware has
VENDOR_WEATHER = tuple(f'diyless_{{}}_dlOutSen{end}' for end in ('Temp', 'ConnState', 'State', 'LastSeen'))  # those that only the original has (spec 03d, 3d-17)


def vendor_weather(mac):
    return {text.format(mac) for text in VENDOR_WEATHER}


class Report:
    """Checks with a yes or no, and what was only seen."""

    def __init__(self):
        self.failed, self.passed, self.seen = [], 0, []

    def check(self, name, is_good, detail=''):
        if is_good:
            self.passed += 1
        else:
            self.failed.append(name)
        print(f'{"ok    " if is_good else "FAILED"} {name}' + (f'   {detail}' if detail and not is_good else ''), flush=True)
        return bool(is_good)

    def note(self, text):
        self.seen.append(text)
        print(f'       {text}', flush=True)


class House:
    """Broker, Home Assistant and listener, and the thermostats that were put into it."""

    def __init__(self, records=False):
        self.report = Report()
        self.broker = Broker()
        self.broker.start()
        self.ear = Listener()
        self.ha = HomeAssistant(records)
        self.log_seen = 0
        self.thermostats = []

    def open(self, automations=(), scripts=None):
        (self.ha.folder / 'automations.yaml').write_text(json.dumps(list(automations)))
        (self.ha.folder / 'scripts.yaml').write_text(json.dumps(scripts or {}))
        self.ha.start()
        self.ha.add_broker()

    def thermostat(self, mac, original=False, settings=None, live=None, **more):
        """One that stands on the wall and is connected."""
        unit = Thermostat(mac, original, **more)
        unit.settings(**{**USUAL, **(settings or {})})
        unit.live(**{**EVENING, **(live or {})})
        unit.connect()
        self.thermostats.append(unit)
        return unit

    def new_log(self, about=('mqtt', 'diyless', 'template')):
        """What Home Assistant complained about since the last call, equal lines counted together."""
        lines = self.ha.log_lines()
        fresh, self.log_seen = lines[self.log_seen:], len(lines)
        counted = {}
        for line in fresh:
            if any(word in line.lower() for word in about):
                text = re.sub(r'^\S+ \S+ ', '', line)
                counted[text] = counted.get(text, 0) + 1
        return counted

    def check_log(self, name):
        found = self.new_log()
        self.report.check(f'{name}: no warning in Home Assistant\'s log', not found, f'{len(found)} different')
        for text, count in list(found.items())[:12]:
            self.report.note(f'{count} x {shorter(text)}')
        return found

    def show_log(self, name):
        """The same for the original's messages, which are as they are."""
        for text, count in list(self.new_log().items())[:12]:
            self.report.note(f'{name}, log of Home Assistant: {count} x {shorter(text)}')

    def wait_for_life(self, unit, seconds=20):
        """Until the heating entity of this thermostat is available."""
        unique = f'diyless_heat_{unit.mac}'
        row = wait_until(lambda: self.ha.entities().get(unique), seconds)
        return row and wait_until(lambda: (self.ha.state(row['entity_id']) or {'state': 'unavailable'})['state'] != 'unavailable', seconds)

    def last(self, unit, end):
        """The last message of this thermostat on a topic with this end, as JSON."""
        found = [m for m in unit.sent if m[1].endswith(end) and m[2]]
        return json.loads(found[-1][2]) if found else None

    def announced(self, unit):
        """The last announcements by unique ID."""
        result = {}
        for _, topic, payload, _ in unit.sent:
            if topic.endswith('/config') and payload:
                data = json.loads(payload)
                result[data['unique_id']] = {**data, 'component': topic.split('/')[1]}
        return result


def shorter(text):
    """Without the message that Home Assistant repeats in its complaint."""
    return re.sub(r"payload: b'.*?\\}'", 'payload: ...', text, flags=re.DOTALL)[:900]


def key_of(template):
    found = re.search(r'value_json\.(\w+)', template or '')
    return found and found.group(1)


def group_of(announcement):
    availability = announcement.get('availability') or {'value_template': announcement.get('availability_template')}
    return key_of(availability['value_template'])


def expected_state(announcement, state, availability):
    """What Home Assistant has to show for a sensor or a binary sensor, taken from the messages alone."""
    if availability.get(group_of(announcement)) != 'online':
        return 'unavailable'
    value = state.get(key_of(announcement['value_template']))
    if value is None or value == '':
        return 'unknown'
    if announcement['component'] == 'binary_sensor':
        return 'on' if value is True else 'off' if value is False else 'unknown'
    return value


def is_same(shown, expected):
    if isinstance(expected, (int, float)) and not isinstance(expected, bool):
        try:
            return abs(float(shown) - expected) <= 1e-6 * max(1.0, abs(expected))
        except ValueError:
            return False
    return shown == str(expected)


def compare_sensors(house, unit):
    """Every sensor against the last messages. Returns the differences."""
    state, availability = house.last(unit, STATE), house.last(unit, AVAILABILITY)
    register, states, wrong = house.ha.entities(), house.ha.states(), []
    count = 0
    for unique, announcement in house.announced(unit).items():
        if announcement['component'] not in ('sensor', 'binary_sensor') or unique not in register or register[unique]['disabled_by']:
            continue
        shown = states.get(register[unique]['entity_id'], {'state': 'missing'})['state']
        if (register[unique]['options'].get('sensor') or {}).get('unit_of_measurement'):
            continue  # the user chose another unit, so Home Assistant shows another number
        expected = expected_state(announcement, state, availability)
        count += 1
        if announcement.get('state_topic', '').endswith(STATE) and key_of(announcement['value_template']) != 'uptime' and not is_same(shown, expected):
            wrong.append(f'{unique}: message {expected!r}, shown {shown!r}')
    return count, wrong


def settle(seconds):
    time.sleep(seconds)
