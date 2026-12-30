"""Our own features with entities in Home Assistant, each a part of its own for whole_unit.py: `exhaust` (F02) and `burner` (F05)."""
import time
from datetime import datetime

from house import wait_until
from living_boiler import HEAT, HOT_WATER
from real_unit import FILTER_S, FLOOR, KP, PATIENCE, obeys, web_check

EXHAUST = 33  # its data ID; the unit asks for it every 65 to 85 s
ONE_ANSWER_S, TWO_ANSWERS_S, LONG_BURN_S = 100, 190, 120
NO_SENSOR = 0x8000
TOO_HOT = 60.0  # water at which the played boiler lets the flame go out
BURN_S, REST_S = 90, 20 * 60  # a burn of up to 5 min brings the whole rest of the level gentle


def check_exhaust(house, unit):
    """F02: the boiler sends whole degrees or 256 times as much, and the unit finds out which. Heating is on, and the flame burns all the time."""
    boiler, report, ha = unit.boiler, house.report, house.ha
    entity = unit.entity('diyless_{}_otExhaustTemp')
    boiler.now['flow'] = 30.0

    def answers():
        return sum(word >> 16 & 0xFF == EXHAUST for _, word in list(boiler.words))

    def shows(value):
        shown = ha.state(entity)['state']
        return shown == value if isinstance(value, str) or shown in ('unknown', 'unavailable') else float(shown) == value

    def step(name, value, seconds, least=0):
        """`least`: so many answers of the boiler are needed for it."""
        before = answers()
        done = wait_until(lambda: shows(value), seconds + 20 * PATIENCE, 0.2)
        needed = answers() - before
        report.check(f'{name}: {value} after {needed} answers', done and needed >= least, f'{ha.state(entity)["state"]}, at least {least} answers')

    def told_by_page():
        return web_check.state('/system-status')['exhaustTemperature']

    print('--- F02 off: the number of the boiler, as in the original', flush=True)
    boiler.now['exhaust'] = 95
    step('whole degrees', 95, ONE_ANSWER_S)
    boiler.now['exhaust'] = 55 * 256
    step('the other format', 55 * 256, ONE_ANSWER_S)
    boiler.now['exhaust'] = 10  # proves neither format
    step('a number that proves nothing', 10, ONE_ANSWER_S)

    print('--- F02 on', flush=True)
    house.new_log()
    web_check.save(exhaustOther=True)
    step('format not known yet', 'unknown', 0)
    before = answers()
    wait_until(lambda: answers() >= before + 2, TWO_ANSWERS_S + 20 * PATIENCE)
    report.check(f'it stays unknown and available, on the page too, after {answers() - before} more answers', answers() >= before + 2 and shows('unknown') and told_by_page() is None,
                 f'{ha.state(entity)["state"]}, page {told_by_page()}')
    boiler.now['exhaust'] = 0x374D
    step('the other format, 55.3 degrees', 55, TWO_ANSWERS_S, least=2)
    boiler.now['exhaust'] = 0x2699
    step('38.6 degrees', 39, ONE_ANSWER_S)
    report.check('the page shows the same', told_by_page() == 39, told_by_page())
    boiler.now['exhaust'] = NO_SENSOR
    step('no sensor', 'unknown', ONE_ANSWER_S)
    boiler.now['exhaust'] = 0x2699
    step('the sensor is back', 39, ONE_ANSWER_S)
    boiler.is_silent = True
    step('the boiler does not answer', 'unavailable', 120)
    boiler.is_silent = False
    step('it answers again, the format is still known', 39, ONE_ANSWER_S + 30)
    web_check.save(exhaustOther=False)
    step('off: the number of the boiler', 0x2699, 0)

    boiler.now['exhaust'] = 55
    step('off: whole degrees', 55, ONE_ANSWER_S)
    long_burn = time.monotonic()
    web_check.save(exhaustOther=True)
    step('on again: what was found is forgotten', 'unknown', 0)
    step('whole degrees, found in a long burn', 55, LONG_BURN_S + TWO_ANSWERS_S, least=2)
    flames = [burns for when, burns in list(boiler.flames) if when >= long_burn]
    report.check(f'the flame burnt in all {len(flames)} answers of the long burn', len(flames) >= LONG_BURN_S / 2 and all(flames), f'{flames.count(False)} times not')
    web_check.save(exhaustOther=False)
    house.check_log('F02')


def check_burner_protection(house, unit):
    """F05, level gentle: two sensors that exist only while it is on, a burn without a rest, a whole rest, one that a raised target ends, and the counts.
    PID, target 20.2, room 20, with a clock. What has to happen is in docs/features/F05-burner-protection.md, "The rule in short"."""
    boiler, report, ha = unit.boiler, house.report, house.ha
    heating = unit.entity('diyless_heat_{}')
    names = ('burnerProt', 'burnerProtEnd')
    unique = [f'diyless_{unit.mac}_{name}' for name in names]

    def exist():
        return [text in ha.entities() for text in unique]

    def told(which):
        return ha.state(unit.entity(unique[which]))

    def is_ready():
        return told(0)['state'] == 'ready' and told(1)['state'] == 'unknown'

    def announced():
        return {topic for _, topic, data, _ in unit.sent if topic.endswith('/config') and data}

    def burn():
        """The flame burns, until the water is too hot for the boiler; the room still wants heat. Returns when it went out."""
        boiler.now['flow'] = 30.0
        report.check('the flame burns', wait_until(lambda: boiler.burns, 60 * PATIENCE), boiler.flow_order)
        time.sleep(BURN_S)
        boiler.now['flow'] = TOO_HOT
        return time.time()

    def rests():
        """The boiler is told so at first, then Home Assistant, because a pause is shown after 30 s."""
        report.check('the unit lets the burner rest', wait_until(lambda: not boiler.order(HEAT), 60 + 20 * PATIENCE), boiler.flow_order)
        return report.check('Home Assistant shows: resting', wait_until(lambda: told(0)['state'] == 'resting', 60 + 20 * PATIENCE), told(0))

    print('--- F05 off', flush=True)
    report.check('no sensor of it', not any(exist()), exist())
    states = [data for _, _, data, _ in unit.states]
    report.check('nothing of it in the state', not any(b'burnerProtectionNow' in data for data in states))
    before = announced()

    print('--- F05 on: gentle', flush=True)
    web_check.save(burnerProt=1)
    if not report.check('both sensors appear', wait_until(lambda: all(exist()), 60 * PATIENCE), exist()):
        return
    new = {topic.split('/')[-2] for topic in announced() - before}
    report.check('two announcements more, those of F05', new == set(names), new)
    report.check('ready, without an end', wait_until(is_ready, 30 * PATIENCE), (told(0), told(1)))

    print('--- the room is 0.2 K too cool: no rest, it needs less than 0.1 K', flush=True)
    burn()
    report.check('heating goes on after the burn', not wait_until(lambda: not boiler.order(HEAT), 90), boiler.flow_order)
    report.check('still ready', is_ready(), (told(0), told(1)))

    print('--- the room is 0.03 K too cool: a whole rest', flush=True)
    unit.room = unit.room_now = 20.17
    report.check('the room filter has it', wait_until(lambda: boiler.order(HEAT) and boiler.flow_order < FLOOR + KP * 0.07, FILTER_S), boiler.flow_order)
    water, out = (boiler.order(HOT_WATER), boiler.hot_water_order), burn()
    if not rests():
        return
    began, now, shown = time.monotonic(), told(0)['attributes'], told(1)['state']
    why = {'reason': 'last burn', 'burn_ended_by': 'boiler', 'burn_minutes': 1, 'room_limit_c': 20.0, 'until_is': 'end of rest'}
    report.check('and why', why.items() <= now.items(), now)
    end = datetime.fromisoformat(shown).timestamp() if shown not in ('unknown', 'unavailable') else 0
    report.check(f'and until when: {(end - out) / 60:.1f} min after the burn', abs(end - out - REST_S) <= 30 and now.get('until') == now.get('rest_until'), (shown, now))
    report.check('the heating is idle, its target unchanged', ha.state(heating)['attributes']['hvac_action'] == 'idle' and ha.state(heating)['attributes']['temperature'] == 20.2, ha.state(heating))
    boiler.taps = True
    time.sleep(30)
    report.check('a tap is open: resting until the same time', told(0)['state'] == 'resting' and told(1)['state'] == shown and not boiler.order(HEAT), (told(0), told(1)))
    boiler.taps = False
    back = wait_until(lambda: boiler.order(HEAT), end - time.time() + 60 + 20 * PATIENCE)
    report.check(f'heat comes back {time.time() - end:.0f} s after the time shown', back and abs(time.time() - end) <= 30, boiler.flow_order)
    orders = {word >> 8 & HOT_WATER for when, word in list(boiler.words) if when >= began and word >> 16 & 0xFF == 0}
    report.check('hot water was ordered all the time, as before', water[0] and orders == {HOT_WATER} and boiler.hot_water_order == water[1], (water, orders, boiler.hot_water_order))
    report.check('ready again, without an end', wait_until(is_ready, 30 * PATIENCE), (told(0), told(1)))

    print('--- a raised target ends the next rest', flush=True)
    burn()
    if not rests():
        return
    obeys(house, unit, 'target 20.4', lambda: ha.call('climate.set_temperature', heating, temperature=20.4), lambda: boiler.order(HEAT), {heating: {'temperature': 20.4}})
    report.check('ready again, without an end', wait_until(is_ready, 30 * PATIENCE), (told(0), told(1)))

    print('--- the counts, after the first full hour', flush=True)
    counts = {'heating_starts_24h': 0, 'pauses_24h': 0, 'hours': 0}
    report.check('nothing is counted before', counts.items() <= told(0)['attributes'].items(), told(0)['attributes'])
    unit.let_an_hour_pass()
    counts = {'heating_starts_24h': 3, 'pauses_24h': 2, 'hours': 1, 'burn_average_minutes_24h': 1}
    counted = wait_until(lambda: counts.items() <= told(0)['attributes'].items(), 30 * PATIENCE)
    report.check('3 burns, 2 pauses', counted, told(0)['attributes'])
    minutes = told(0)['attributes'].get('paused_minutes_24h')
    report.check(f'{minutes} minutes of pause, one of them whole', minutes and 19 <= minutes <= 24, minutes)

    print('--- F05 off again', flush=True)
    web_check.save(burnerProt=0)
    report.check('both sensors are gone', wait_until(lambda: not any(exist()), 30 * PATIENCE), exist())
    house.check_log('F05')
