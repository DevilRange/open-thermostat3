"""Opens a page in all states of page_cases.py against the simulated thermostat and records what is seen and what is sent.

Written per state and screen: a picture (PNG) and a record (JSON) with texts, controls, requests and addresses asked for.
"""

import json
from pathlib import Path
from urllib.parse import urlsplit

from browser import Browser, BrowserError
from mock_thermostat import HOST, MockServer
from page_cases import PAGE_CLOCK, TIME_ZONE

LOADING = ('GET', 'WS open')
SECTION = 'DisclosureTriangle'  # Chrome's name for the heading of a section that opens and closes
BLUR = ('(()=>{let e=document.activeElement;while(e&&e.shadowRoot&&e.shadowRoot.activeElement)e=e.shadowRoot.activeElement;'
        'if(e)e.blur()})()')


def file_name(case, variant):
    """Part of a file name that says which state and screen it is."""
    words = ''.join(letter if letter.isalnum() else ' ' for letter in case.name)
    return '-'.join(words.lower().split()) + '--' + variant.name


class Person:
    """Carries out the steps of a case in the browser."""

    def __init__(self, browser, server):
        self.browser, self.server = browser, server

    def do(self, step):
        name, *details = step
        getattr(self, name.replace(' ', '_'))(*details)

    def click(self, *details):
        self.browser.click(*details)

    def click_beside(self, *details):
        self.browser.click_beside(*details)

    def fill(self, *details):
        self.browser.fill(*details)

    def choose(self, *details):
        self.browser.choose(*details)

    def focus(self, name):
        self.browser.call('DOM.focus', backendNodeId=self.browser.find(name))

    def press(self, key):
        self.browser.press(key)
        self.browser.settle()

    def click_at(self, name, across, down):
        """Clicks at a place inside a control, given as fractions of its width and height."""
        self.browser.click_inside(name, across, down)

    def open_all(self):
        """Opens every closed section."""
        seen = {}
        for item in self.browser.controls():
            if item['role'] == SECTION:
                index = seen[item['name']] = seen.get(item['name'], -1) + 1
                if not item.get('expanded'):
                    self.browser.click(item['name'], SECTION, index)

    def change(self, changes):
        self.server.change(changes)
        self.browser.settle()

    def wait(self, seconds):
        self.browser.wait(seconds)

    def leave(self):
        self.browser.call('Input.dispatchMouseEvent', type='mouseMoved', x=0, y=0)
        self.browser.run(BLUR)
        self.browser.settle()


# What turns or blinks without end stands at its beginning in every picture; otherwise the picture depends on the moment.
STOP_TURNING = """for (const moving of document.getAnimations()) {
  if (moving.effect.getTiming().iterations === Infinity) { moving.pause(); moving.currentTime = 0; }
}"""


def browser_of(kind):
    if kind == 'chrome':
        return Browser()
    from other_browser import OtherBrowser  # only here: it needs Playwright, which Chrome does not
    return OtherBrowser(kind)


def foreign(addresses):
    """Addresses that do not belong to the simulated thermostat."""
    return [address for address in addresses if urlsplit(address).hostname not in (HOST, None, '')]


def capture_case(browser, server, case, variant):
    """Brings the page into one state. Returns the picture and the record."""
    server.load(case.scenario)
    browser.new_page(variant.width, variant.height, variant.scale, variant.dark, PAGE_CLOCK, TIME_ZONE)
    record = {'case': case.name, 'screen': variant.name, 'error': ''}
    browser.open(server.address + case.address)
    person = Person(browser, server)
    try:
        for step in case.steps:
            person.do(step)
    except BrowserError as error:
        record['error'] = str(error)
    browser.run(STOP_TURNING)
    picture, texts, controls = browser.picture(case.whole)
    requests = list(server.requests)
    record.update(texts=texts, controls=controls, foreign=foreign(browser.addresses), address=browser.run('location.pathname'), title=browser.run('document.title'),
                  loads=sorted({item['target'] for item in requests if item['kind'] in LOADING}),
                  actions=[item for item in requests if item['kind'] not in LOADING])
    return picture, record


def capture(folder, target, cases, variants, inject='', fixes=False, kind='chrome'):
    """Records all given states of the page in folder into the folder target.

    fixes: ours with its fixes, or without them as the original. kind: chrome, firefox or webkit."""
    target = Path(target)
    target.mkdir(parents=True, exist_ok=True)
    server = MockServer(folder, clock=lambda: PAGE_CLOCK, inject=inject, fixes=fixes)
    server.start()
    try:
        with browser_of(kind) as browser:
            for case in cases:
                for variant in variants:
                    picture, record = capture_case(browser, server, case, variant)
                    name = file_name(case, variant)
                    (target / f'{name}.png').write_bytes(picture)
                    (target / f'{name}.json').write_text(json.dumps(record, ensure_ascii=False, indent=1))
    finally:
        server.stop()
