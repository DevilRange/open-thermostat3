"""The states in which two pages are compared: address, scenario of the simulated thermostat, and what the person does first.

Controls are named as a screen reader reads them, so the same steps work on every page that has the same labels.
Steps: ('click', name[, role[, index]]), ('click beside', text, pixels to its left), ('click at', name, across, down) with fractions of its size,
('open all',) opens every section, ('fill', name, text[, index]), ('choose', list, option), ('focus', name), ('press', key),
('change', changes to the thermostat), ('wait', seconds), ('leave',) puts the pointer and the focus nowhere.
"""

from dataclasses import dataclass

PAGE_CLOCK = 1768411210  # Wednesday 14 January 2026, 18:20:10 in Amsterdam
TIME_ZONE = 'Europe/Amsterdam'


@dataclass(frozen=True)
class Variant:
    """A screen: width and height in CSS pixels, device pixels per CSS pixel, colour scheme."""
    name: str
    width: int
    height: int
    scale: int
    dark: bool


VARIANTS = (
    Variant('phone-light', 390, 844, 2, False), Variant('phone-dark', 390, 844, 2, True),
    Variant('computer-light', 1280, 900, 1, False), Variant('computer-dark', 1280, 900, 1, True),
)


@dataclass(frozen=True)
class Case:
    """One state. whole: picture of the whole page; otherwise of the window, as for dialogs."""
    name: str
    address: str
    scenario: str = 'normal'
    steps: tuple = ()
    whole: bool = True


def window(name, address, scenario='normal', steps=()):
    """A case whose picture shows the window only."""
    return Case(name, address, scenario, steps, whole=False)


OPEN_MENU = ('click', 'Menu', 'tab')
RAISE, LOWER = ('click', 'Raise target'), ('click', 'Lower target')
SAVE, DISCARD = ('click', 'Save changes'), ('click', 'Discard')

HOME = (
    Case('home', '/'),
    Case('home heating', '/', 'heating'),
    Case('home cooling', '/', 'cooling available'),
    Case('home manual', '/', 'manual'),
    Case('home off', '/', 'off'),
    Case('home schedule', '/', 'schedule on'),
    Case('home boost', '/', 'boost'),
    Case('home away', '/', 'away'),
    Case('home vacation', '/', 'vacation'),
    Case('home sensor lost', '/', 'sensor lost'),
    Case('home boiler lost', '/', 'boiler lost'),
    Case('home boiler fault', '/', 'boiler fault'),
    Case('home unknown values', '/', 'unknown values'),
    Case('home long names', '/', 'long names'),
    Case('home bluetooth sensor', '/', 'bluetooth sensor'),
    Case('home hybrid', '/', 'hybrid'),
    Case('home outside by MQTT', '/', 'outside by MQTT'),
    Case('home hot water heating', '/', 'water heating'),
    Case('home hot water off', '/', 'water off'),
    Case('home before the first data', '/', 'no live data'),
    Case('home connection lost', '/', 'heating', (('change', {'reachable': False}), ('wait', 1))),
    window('menu', '/', 'normal', (OPEN_MENU,)),
    Case('home: target up twice', '/', 'normal', (RAISE, RAISE, ('leave',))),
    Case('home: target down', '/', 'normal', (LOWER, ('leave',))),
    Case('home: keys on the dial', '/', 'normal', (('focus', 'Heating temperature'), ('press', 'ArrowUp'), ('press', 'PageUp'), ('press', 'Home'), ('press', 'End'))),
    Case('home: tap on the ring', '/', 'normal', (('click at', 'Heating temperature', 0.5, 0.0833),)),
    Case('home: mode manual', '/', 'normal', (('click', 'Manual (boiler temp)'), ('leave',))),
    Case('home: manual target up', '/', 'manual', (RAISE, ('leave',))),
    Case('home: mode off', '/', 'normal', (('click', 'Off'), ('leave',))),
    Case('home: boost on', '/', 'normal', (('click', 'Boost'), ('leave',))),
    Case('home: away on', '/', 'normal', (('click', 'Away'), ('leave',))),
    Case('home: vacation on', '/', 'normal', (('click', 'Vacation'), ('leave',))),
    Case('home: boost cancelled', '/', 'boost', (('click', 'Boost'), ('leave',))),
    window('home: hold refused', '/', 'normal', (('change', {'refuses': {'/hold': 500}}), ('click', 'Boost'), ('leave',))),
)

HOT_WATER = (
    Case('hot water', '/dhw'),
    Case('hot water heating', '/dhw', 'water heating'),
    Case('hot water off', '/dhw', 'water off'),
    Case('hot water unknown values', '/dhw', 'unknown values'),
    Case('hot water: target up', '/dhw', 'normal', (RAISE, ('leave',))),
    Case('hot water: turned off', '/dhw', 'normal', (('click', 'Off'), ('leave',))),
    Case('hot water: on', '/dhw', 'water off', (('click', 'Hot water', 'button'), ('leave',))),
)

HEATING = (
    Case('heating PID', '/heating', 'heating'),
    Case('heating PID, advanced open', '/heating', 'normal', (('open all',),)),
    Case('heating curve', '/heating', 'curve', (('open all',),)),
    Case('heating curve without outside value', '/heating', 'curve without outside'),
    Case('heating constant', '/heating', 'constant'),
    Case('heating hybrid', '/heating', 'hybrid'),
    Case('heating weather service', '/heating', 'weather service'),
    Case('heating unknown values', '/heating', 'unknown values'),
    window('heating help', '/heating', 'normal', (('click', 'Help: Algorithm'),)),
    Case('heating: change shown', '/heating', 'normal', (('fill', 'Proportional gain (Kp)', '20'), ('leave',))),
    window('heating: Kp saved', '/heating', 'normal', (('fill', 'Proportional gain (Kp)', '20'), SAVE, ('leave',))),
    Case('heating: change discarded', '/heating', 'normal', (('fill', 'Proportional gain (Kp)', '20'), DISCARD, ('leave',))),
    Case('heating: CH min saved', '/heating', 'normal', (('fill', 'CH setpoint min', '40'), SAVE, ('leave',), ('wait', 3.2))),
    Case('heating: curve chosen', '/heating', 'normal', (('click', 'Heating curve', 'radio'), ('leave',))),
    window('heating: algorithm saved', '/heating', 'curve', (('click', 'Hybrid', 'radio'), SAVE, ('leave',))),
    Case('heating: gentle tuning', '/heating', 'normal', (('click', 'Gentle'), ('leave',), ('wait', 1.7))),
    window('heating: constant flow saved', '/heating', 'constant', (('fill', 'Boiler flow temperature', '48'), SAVE, ('leave',))),
    window('heating: band the wrong way round', '/heating', 'constant', (('fill', 'Stop heating at', '-0.5'), ('leave',))),
    window('heating: modulation saved', '/heating', 'normal', (('fill', 'Max modulation', '60'), SAVE, ('leave',))),
    Case('heating: outside source chosen', '/heating', 'curve', (('choose', 'Outside temperature source', 'WeatherAPI.com'), ('leave',))),
    window('heating: saving fails', '/heating', 'normal',
           (('change', {'refuses': {'/save-config': 500}}), ('fill', 'Integral gain (Ki)', '0.005'), SAVE, ('leave',))),
    Case('heating cannot load', '/heating', 'cannot load'),
)

SCHEDULE = (
    Case('schedule empty', '/schedule'),
    Case('schedule week', '/schedule', 'schedule on'),
    Case('schedule: another day', '/schedule', 'schedule on', (('click', 'Sun'), ('leave',))),
    window('schedule add', '/schedule', 'schedule on', (('click', 'Add setpoint'),)),
    window('schedule copy', '/schedule', 'schedule on', (('click', 'Copy day to…'),)),
    Case('schedule: preset added', '/schedule', 'normal', (('click', 'Add setpoint'), ('click', 'Wake'), ('leave',))),
    window('schedule: saved', '/schedule', 'normal',
           (('click', 'Add setpoint'), ('click', 'Custom setpoint'), ('click', 'Increase'), ('click', 'Weekly schedule', 'switch'),
            ('click', 'Save schedule'), ('leave',))),
    Case('schedule: day copied', '/schedule', 'schedule on',
         (('click', 'Copy day to…'), ('click beside', 'Thu', 20), ('click', 'Copy', 'button'), ('leave',))),
    Case('schedule: point deleted', '/schedule', 'schedule on', (('click', 'Delete setpoint', 'button', 1), ('leave',))),
    Case('schedule: time zone chosen', '/schedule', 'normal', (('choose', 'Time zone', 'Europe/London'), ('click', 'Save schedule'), ('leave',))),
)

SENSOR = (
    Case('sensor built-in', '/sensor', 'normal', (('open all',),)),
    Case('sensor bluetooth', '/sensor', 'bluetooth sensor'),
    Case('sensor external', '/sensor', 'external sensor'),
    Case('sensor MQTT', '/sensor', 'mqtt sensor'),
    Case('sensor: scan running', '/sensor', 'bluetooth sensor', (('click', 'Scan for thermometers'), ('leave',))),
    Case('sensor: found one chosen', '/sensor', 'bluetooth sensor',
         (('click', 'Scan for thermometers'), ('wait', 3.5), ('click', 'A4:C1:38:AB:CD:EF'), SAVE, ('leave',), ('wait', 3.2))),
    Case('sensor: nothing found', '/sensor', 'bluetooth none found', (('click', 'Scan for thermometers'), ('wait', 3.8), ('leave',))),
    window('sensor: scan refused', '/sensor', 'bluetooth sensor',
           (('change', {'refuses': {'/start-scan': 500}}), ('click', 'Scan for thermometers'), ('leave',))),
    window('sensor: source saved', '/sensor', 'normal', (('click', 'MQTT / REST', 'radio'), SAVE, ('leave',))),
    window('sensor: keep heating saved', '/sensor', 'normal', (('click', 'Keep heating on sensor failure', 'switch'), SAVE, ('leave',))),
)

CONNECTIVITY = (
    Case('connectivity', '/connect', 'mqtt sensor'),
    Case('connectivity all open', '/connect', 'normal', (('open all',),)),
    Case('connectivity long names', '/connect', 'long names', (('open all',),)),
    Case('connectivity unknown values', '/connect', 'unknown values'),
    window('connectivity: broker saved', '/connect', 'normal',
           (('fill', 'Broker address', '192.0.2.10'), ('fill', 'Password', 'pass word'), SAVE, ('leave',))),
    window('connectivity: forget, question', '/connect', 'normal', (('open all',), ('click', 'Forget…'),)),
    Case('connectivity: forget, restarting', '/connect', 'normal', (('open all',), ('click', 'Forget…'), ('click', 'Forget network'), ('leave',))),
)

SYSTEM = (
    Case('system', '/system', 'normal', (('open all',),)),
    Case('system bluetooth sensor', '/system', 'bluetooth sensor'),
    Case('system boiler fault', '/system', 'boiler fault'),
    Case('system boiler and sensor lost', '/system', 'boiler lost', (('change', {'status': {'sensorState': 'FAILED'}}), ('wait', 2.2))),
    Case('system code 255', '/system', 'code 255 without fault'),
    Case('system unknown values', '/system', 'unknown values'),
    Case('system low memory', '/system', 'low memory'),
    Case('system login on', '/system', 'login on, signed in'),
    window('system: restart, question', '/system', 'normal', (('click', 'Restart…'),)),
    window('system: restart', '/system', 'normal', (('click', 'Restart…'), ('click', 'Restart', 'button'), ('leave',))),
    window('system: reset, question', '/system', 'normal', (('click', 'Reset…'),)),
    window('system: reset', '/system', 'normal', (('click', 'Reset…'), ('click', 'Reset settings'), ('leave',))),
    window('system: password set', '/system', 'normal',
           (('click', 'Protect this interface', 'switch'), ('fill', 'Device password', 'secret'), SAVE, ('leave',))),
    window('system: sign out', '/system', 'login on, signed in', (('click', 'Sign out on this browser'), ('leave',))),
    Case('system: dark chosen', '/system', 'normal', (('click', 'Dark', 'tab'), ('leave',))),
    window('system: member ID saved', '/system', 'normal', (('open all',), ('fill', 'Member ID override', '4'), SAVE, ('leave',))),
    window('system: display saved', '/system', 'normal', (('fill', 'Screen off after', '0'), SAVE, ('leave',))),
)

HYBRID = (
    Case('hybrid not selected', '/algo'),
    Case('hybrid running, all open', '/algo', 'hybrid', (('open all',),)),
    Case('hybrid without outside value', '/algo', 'hybrid without outside'),
    Case('hybrid heat pump hint', '/algo', 'hybrid heat pump'),
    Case('hybrid calibrating', '/algo', 'hybrid calibrating'),
    Case('hybrid manual override', '/algo', 'hybrid manual override'),
    Case('hybrid unknown values', '/algo', 'unknown values', (('open all',),)),
    window('hybrid help', '/algo', 'hybrid', (('click', 'Help: Heat source'),)),
    Case('hybrid: profile applied', '/algo', 'hybrid',
         (('choose', 'Heat source', 'Heat pump'), ('choose', 'Heat emitters', 'Underfloor heating'), ('click', 'Apply'), ('leave',), ('wait', 8))),
    window('hybrid: setting saved', '/algo', 'hybrid', (('fill', 'Flow at −10 °C outside', '50'), SAVE, ('leave',))),
    window('hybrid: calibration, question', '/algo', 'hybrid', (('click', 'Start…'),)),
    window('hybrid: calibration', '/algo', 'hybrid', (('click', 'Start…'), ('click', 'Start', 'button'), ('leave',))),
    window('hybrid: calibration cancelled', '/algo', 'hybrid calibrating', (('click', 'Cancel'), ('leave',))),
    window('hybrid: boost now', '/algo', 'hybrid calibrating', (('click', 'Run…'), ('click', 'Run boost'), ('leave',))),
    window('hybrid: learned state reset', '/algo', 'hybrid', (('click', 'Reset…'), ('click', 'Reset', 'button'), ('leave',))),
)

UPDATE = (
    Case('update', '/fwupdate'),
    Case('update running', '/fwupdate', 'updating'),
    Case('update failed', '/fwupdate', 'update failed'),
    window('update: no file chosen', '/fwupdate', 'normal', (('open all',), ('click', 'Upload…'), ('leave',))),  # ours has it in a closed section (F08)
)

LOGIN = (
    Case('login', '/login', 'login on'),
    Case('login from another page', '/system', 'login on'),
    Case('login: wrong password', '/login', 'login on', (('fill', 'Device password', 'guess'), ('click', 'Sign in'), ('wait', 0.4), ('leave',))),
    Case('login: locked', '/login', 'login on', (('change', {'login': {'locked_for': 30}}), ('fill', 'Device password', 'guess'), ('click', 'Sign in'), ('leave',))),
    Case('login: password shown', '/login', 'login on', (('fill', 'Device password', 'guess'), ('click', 'Show password'), ('leave',))),
    Case('login: signed in', '/login', 'login on', (('fill', 'Device password', 'secret'), ('click', 'Sign in'), ('leave',))),
)

FIRST_START = (
    Case('first start', '/', 'first start'),
    Case('first start: networks', '/', 'first start', (('click', 'Scan for networks'), ('leave',))),
    Case('first start: connecting', '/', 'first start', (('fill', 'Network name (SSID)', 'HomeNet'), ('fill', 'Password', 'pass word'), ('click', 'Connect'), ('leave',))),
    Case('first start: connected', '/', 'first start',
         (('fill', 'Network name (SSID)', 'HomeNet'), ('fill', 'Password', 'pass word'), ('click', 'Connect'), ('wait', 3.5), ('leave',))),
    Case('first start: wrong password', '/', 'first start, wrong password',
         (('fill', 'Network name (SSID)', 'HomeNet'), ('fill', 'Password', 'x'), ('click', 'Connect'), ('wait', 1.8), ('leave',))),
)

CASES = HOME + HOT_WATER + HEATING + SCHEDULE + SENSOR + CONNECTIVITY + SYSTEM + HYBRID + UPDATE + LOGIN + FIRST_START
