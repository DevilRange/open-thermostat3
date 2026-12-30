"""Part of browser_test.py: what the page shows of the burner protection (docs/features/F05-burner-protection.md, "Web page")."""
import re
from pathlib import Path

from browser_test_pages import FAST, MESSAGES, NOTICES, open_page, sent, wait_for

SECTIONS = "[...document.querySelectorAll('section')].filter(section => section.checkVisibility() && section.textContent.startsWith('Burner protection'))"
# All visible texts of the section below the choice of the level.
REPORTS = f"{SECTIONS}.flatMap(section => [...section.querySelectorAll('.report')]).filter(row => row.checkVisibility()).map(row => [...row.children].map(part => part.textContent))"
FOLDED = f"{SECTIONS}.flatMap(section => [...section.querySelectorAll('summary')]).filter(line => line.checkVisibility()).map(line => line.textContent)"
ON_HOME = "[...document.querySelectorAll('.link-card')].filter(card => card.checkVisibility()).map(card => [...card.querySelectorAll('.row-label > span')].map(part => part.textContent))"
RESTING = 'burner resting'
LINE = ['Heating rests till 19:10 at the latest', 'Burner protection · last burn 6 min. Heats earlier below 21.7°']


def asked(server):
    return any(request['target'] == '/burner-protection' for request in server.requests)


def burner_protection_off_is_the_original(browser, server):
    """Off, the page shows only the choice with its help, and the starts of the last 24 hours to compare with; without the switch not even that."""
    for server.fixes in (True, False):
        open_page(browser, server, '/', 'normal')
        assert len(browser.run(ON_HOME)) == 1, 'only the hot water'
        open_page(browser, server, '/heating', 'normal')
        if server.fixes:
            wait_for(browser, f'{REPORTS}.length')
        starts = ['Last 24 hours', '', '4 heating starts, 17 min each on average. Starts for hot water are not counted here and cannot be reduced.']
        assert browser.run(f'{SECTIONS}.length') == int(server.fixes) and browser.run(REPORTS) == ([starts] if server.fixes else []), browser.run(REPORTS)
        assert asked(server) == server.fixes
        assert browser.run(FOLDED) == (['Advanced'] if server.fixes else []), browser.run(FOLDED)
        open_page(browser, server, '/heating', 'hybrid')
        assert browser.run(f'{SECTIONS}.map(section => section.textContent)') == (['Burner protectionHybrid protects the burner by itself.'] if server.fixes else [])


def burner_help_is_that_of_the_text(browser, server):
    """Levels, help and the honest sentences, word by word as in the feature's text, without a click."""
    server.fixes = True
    text = (Path(__file__).parents[2] / 'docs/features/F05-burner-protection.md').read_text().split('## Settings')[1].split('## Where it sits')[0]
    levels = re.findall(r'^\| (?:Off|Gentle|Balanced|Few starts) \|.*\| "([^"]+)" \|$', text, re.M)
    expected = [*levels, re.search(r'Below the text of the level: "([^"]+)"', text)[1], re.search(r'^Help: "([^"]+)"', text, re.M)[1]]
    assert len(levels) == 4 and 'cooler for a while' in expected[-1] and 'one or two starts a day more' in expected[-1]
    open_page(browser, server, '/heating', 'normal')
    shown = browser.run(f"{SECTIONS}[0].innerText").replace('’', "'").replace('\u00a0', ' ')
    places = [shown.find(sentence) for sentence in expected]
    assert -1 not in places and places == sorted(places), [sentence for sentence in expected if sentence not in shown]


def burner_pause_on_home(browser, server):
    server.fixes = True
    open_page(browser, server, '/', RESTING)
    wait_for(browser, f'{ON_HOME}.length === 2')
    assert browser.run(ON_HOME)[0] == LINE, browser.run(ON_HOME)
    assert browser.run("document.querySelector('.link-card a').getAttribute('href')") == '/heating'
    server.change({'burner': {'now': {'phase': 'ready'}}})
    browser.run(FAST)
    wait_for(browser, f'{ON_HOME}.length === 1')
    # Its time runs out while the thermostat does not answer any more.
    open_page(browser, server, '/', RESTING, {'burner': {'now': {'phase': 'waiting', 'since_s': 60, 'until_left_s': 2, 'until_is': 'time limit', 'reason': 'low demand'}}})
    wait_for(browser, f'{ON_HOME}.length === 2')
    server.change({'refuses': {'/system-status': 500}})
    wait_for(browser, f'{ON_HOME}.length === 1')


def burner_report_on_heating(browser, server):
    server.fixes = True
    open_page(browser, server, '/heating', RESTING)
    wait_for(browser, f'{REPORTS}[0]?.[1]')
    now, day = browser.run(REPORTS)
    assert now[:2] == ['Now', 'Resting'] and now[2].startswith('Since 18:10, until 19:10 at the latest. Reason: the last burn lasted 6 min, the boiler stopped it.'), now
    assert day[:2] == ['Last 24 hours', '5 pauses · 96 min'], day
    browser.click('Last pauses')
    assert browser.run(REPORTS)[2:] == [
        ['16:20 · 25 min', 'rest over', 'Burn of 6 min, stopped by the boiler'],
        ['14:50 · 12 min', 'enough heat needed', 'The PID asked for 38.2 °C, heating starts at 39 °C'],
        ['Jan 13, 20:06 · 8 min', 'stepped aside: boiler fault', 'Burn of under 1 min, stopped by the thermostat']], browser.run(REPORTS)
    # Words from outside stay words.
    open_page(browser, server, '/heating', RESTING, {'burner': {'now': {'phase': '<b>x</b>', 'hint': '<b>y</b>'}, 'events': [{'ago_s': 60, 'held_minutes': 1, 'end': 'stepped aside', 'case': '<b>z</b>'}]}})
    wait_for(browser, f"{REPORTS}[1]?.[1]")
    browser.click('Last pauses')
    assert browser.run(REPORTS)[2][1] == 'stepped aside: <b>z</b>' and browser.run(NOTICES) == [] and not browser.run("document.querySelectorAll('main b').length")
    open_page(browser, server, '/heating', 'burner ready', {'burner': {'now': {'phase': 'ready', 'hint': 'no flame reported'}, 'events': []}})
    wait_for(browser, f'{NOTICES}.length')
    assert 'Your boiler does not report its flame, so the burner protection cannot work.' in browser.run(NOTICES)[0]
    browser.click('Last pauses')
    assert browser.run(REPORTS)[2] == ['No pauses since the last start.', '', ''], browser.run(REPORTS)
    server.change({'burner': {'now': {'phase': 'resting', 'since_s': 5, 'until_left_s': 1500, 'until_is': 'end of rest'}}})
    wait_for(browser, f"{REPORTS}[2]?.[0] === 'No other pauses since the last start.'", 12)
    browser.click('Hybrid', 'radio')
    assert browser.run(NOTICES) == [], 'the warning goes with the section'
    browser.click('PID', 'radio')
    assert 'Your boiler does not report its flame, so the burner protection cannot work.' in browser.run(NOTICES)[0]
    # In use with Hybrid: only the one line, whatever the report says.
    open_page(browser, server, '/heating', 'hybrid', {'settings': {'burnerProt': 2}, 'burner': {'now': {'phase': 'stepped aside', 'since_s': 600, 'stepped_aside_because': 'Hybrid', 'hint': 'no flame reported'}}})
    for _ in range(50):
        if asked(server):
            break
        browser.wait(0.1)
    browser.settle()
    assert asked(server) and browser.run(NOTICES) == [] and browser.run(REPORTS) == [], browser.run(NOTICES)
    open_page(browser, server, '/heating', 'burner too fast')
    wait_for(browser, f'{REPORTS}[0]?.[1]')
    assert browser.run(REPORTS)[0] == ['Now', 'Not acting', 'Since 17:20, until tomorrow 17:20, heating works as without it. Reason: this room cools too fast for pauses.'], browser.run(REPORTS)
    open_page(browser, server, '/', 'burner too fast')
    assert len(browser.run(ON_HOME)) == 1, 'nothing on Home: there is no pause'
    # A report without a time: only that time is missing.
    open_page(browser, server, '/heating', RESTING, {'burner': {'now': {'phase': 'resting', 'since_s': None}, 'events': [{'held_minutes': 25, 'end': 'rest over'}]}})
    wait_for(browser, f'{REPORTS}[0]?.[1]')
    browser.click('Last pauses')
    shown = browser.run(REPORTS)
    assert shown[0][2].startswith('Until 19:10 at the latest. Reason:') and shown[2][:2] == ['25 min', 'rest over'], shown


def burner_settings_are_saved(browser, server):
    """The report follows what the thermostat has stored, not what is chosen on the page."""
    server.fixes = True
    open_page(browser, server, '/heating', 'normal')
    browser.run(FAST)
    browser.click('Balanced')
    assert [row[0] for row in browser.run(REPORTS)] == ['Last 24 hours'] and browser.run(FOLDED) == ['Advanced'], 'before it is saved'
    report = server.thermostat['burner']
    server.thermostat.data['burner'] = {'day': {'hours': 24, 'heating_starts': 4, 'burn_average_minutes': 17}}  # the control has not made its next pass yet
    browser.click('Save changes')
    wait_for(browser, f'{REPORTS}.length === 2')
    assert sent(server, '/save-config') == [{'burnerProt': 2}] and asked(server), sent(server, '/save-config')
    browser.settle()
    browser.click('Last pauses')
    assert browser.run(REPORTS)[0] == ['Now', '', ''] and browser.run(REPORTS)[1][:2] == ['Last 24 hours', ''], browser.run(REPORTS)
    server.thermostat.data['burner'] = dict(report, events=[])
    wait_for(browser, f"{REPORTS}[2]?.[0] === 'No pauses since the last start.'")
    browser.run(f"{SECTIONS}[0].querySelector('details:last-of-type').open = true")
    browser.fill('Rest after a burn', '5')
    browser.fill('Heat again when the room is too cool by', '0.3')
    browser.click('Save changes')
    assert len(sent(server, '/save-config')) == 1 and 'Enter 0, or a whole number from 10 to 45' in browser.run('document.body.textContent'), 'below 10 is refused'
    for name, wrong, words in (('Rest after a burn', '46', 'Enter 0, or a whole number from 10 to 45'), ('Heat again when the room is too cool by', '0.6', 'Enter 0, or a number from 0.1 to 0.5')):
        browser.fill(name, wrong)
        browser.click('Save changes')
        assert len(sent(server, '/save-config')) == 1 and words in browser.run('document.body.textContent'), f'{name} {wrong}'
        browser.fill(name, '0.3')
    browser.fill('Rest after a burn', '10')
    browser.click('Save changes')
    assert sent(server, '/save-config')[1:] == [{'bpRest': 10, 'bpLimit': 0.3}], sent(server, '/save-config')
    browser.run('scrollTo(0, 0)')  # otherwise the choice lies under the head of the page, which would take the click
    browser.click('Off')
    browser.click('Save changes')
    wait_for(browser, f'{REPORTS}.length === 1')
    assert server.thermostat['settings']['burnerProt'] == 0 and not any('failed' in text for text in browser.run(MESSAGES))


def burner_protection_is_off_after_crashes(browser, server):
    """Decision 68: a reduced start goes without it, whatever is stored. Heating says so and for how long, and the report comes back by itself."""
    off = ['Now', 'Off', 'The thermostat has crashed several times and goes without burner protection for up to {}; then it tries again.']
    crashed = 'burner off after crashes'
    server.fixes = True
    open_page(browser, server, '/', crashed)
    wait_for(browser, f'{NOTICES}.length === 1')
    assert 'crashed several times' in browser.run(NOTICES)[0] and len(browser.run(ON_HOME)) == 1, 'only the hot water'
    open_page(browser, server, '/heating', crashed)
    wait_for(browser, f'{REPORTS}[0]?.[1]')
    assert browser.run(REPORTS) == [[*off[:2], off[2].format('42 min')]] and browser.run(FOLDED) == ['Advanced'], browser.run(REPORTS)
    assert browser.run(f"{SECTIONS}[0].querySelector('[role=radio][aria-checked=true]').textContent").startswith('Balanced'), 'the stored choice stays'
    browser.run(FAST)
    server.change({'refuses': {'/system-status': 500}})
    browser.wait(1)
    assert browser.run(REPORTS)[0][1] == 'Off', 'without an answer nothing changes'
    del server.thermostat['refuses']['/system-status']
    server.change({'status': {'reducedMin': 121}})
    wait_for(browser, f"{REPORTS}[0][2] === {off[2].format('3 h')!r}")
    open_page(browser, server, '/heating', crashed, {'settings': {'burnerProt': 0}})
    for _ in range(50):
        if asked(server):
            break
        browser.wait(0.1)
    browser.settle()
    assert asked(server) and browser.run(REPORTS) == [], 'no counts, never 0'
    open_page(browser, server, '/heating', crashed)
    wait_for(browser, f'{REPORTS}[0]?.[1]')
    browser.run(FAST)
    server.change({'status': {'reducedStart': None, 'reducedMin': None}})
    wait_for(browser, f'{REPORTS}.length === 2')
    assert browser.run(REPORTS)[0][1] == 'Ready' and browser.run(FOLDED) == ['Last pauses', 'Advanced'], browser.run(REPORTS)


BURNER_TESTS = [burner_protection_off_is_the_original, burner_help_is_that_of_the_text, burner_pause_on_home, burner_report_on_heating, burner_settings_are_saved, burner_protection_is_off_after_crashes]
