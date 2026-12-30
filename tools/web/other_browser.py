"""Firefox, or WebKit, the engine of Safari, with the same methods as Browser in browser.py, so that the same tests run in it.

It answers the commands to Chrome that our tests use, with Playwright. README.md tells how to get it. Not the same as in Chrome:
a finger is only simulated by events of the page, so it cannot scroll, and Safari itself is not here, only its engine.
"""
import base64
import os
import re
import sys
import time
from contextlib import contextmanager
from functools import reduce
from pathlib import Path

from browser import CALL_TIMEOUT_S, CONTROL_ROLES, MIN_VISIBLE_PX, QUIET_S, SETTLE_LIMIT_S, Browser, BrowserError
from playwright.sync_api import Error, sync_playwright

TOOLS = Path(sys.prefix).parent  # .toolchain/other-browsers, where get_other_browsers.sh has put everything
# Roles of Chrome that are no roles of the standard, with their elements.
ELEMENTS = {'InputTime': 'input[type=time]', 'DisclosureTriangle': 'summary'}
STANDARD_NAMES = {'image': 'img'}
MOUSE = {'mousePressed': 'down', 'mouseReleased': 'up'}
FINGER = {'touchStart': 'pointerdown', 'touchMove': 'pointermove', 'touchEnd': 'pointerup', 'touchCancel': 'pointercancel'}
SPECIAL = re.compile(r'[\\^$.*+?()[\]{}|/]')  # in a pattern of JavaScript; re.escape escapes more than that allows
MOST_LOADS = 10
# The middle of an element, brought to where nothing lies over it. Behind an open dialog nothing can be reached.
PLACE = """element => {
  if (document.querySelector('dialog:modal') && !element.closest('dialog:modal')) return null;
  const middle = () => {
    const { left, top, width, height } = element.getBoundingClientRect();
    return width && height && [left + width / 2, top + height / 2];
  };
  const place = middle();
  if (!place) return null;
  const on = element.getRootNode().elementFromPoint(...place);
  if (!element.contains(on)) element.scrollIntoView({ block: 'center', inline: 'nearest', behavior: 'instant' });
  return middle();
}"""
BOX = 'element => (box => [box.left, box.top, box.width, box.height])(element.getBoundingClientRect())'
TEXTS = """leastPx => {
  const found = [], range = document.createRange();
  const visit = root => {
    for (const node of root.childNodes) {
      if (node.shadowRoot) visit(node.shadowRoot);
      if (node.nodeType !== Node.TEXT_NODE) { visit(node); continue; }
      if (node.parentElement?.checkVisibility() === false) continue; // in a closed section
      const text = node.data.trim(), style = getComputedStyle(node.parentElement ?? node.getRootNode().host);
      range.selectNodeContents(node);
      const { left, top, width, height } = range.getBoundingClientRect();
      if (!text || Math.min(width, height) <= leastPx || style.visibility === 'hidden' || style.opacity === '0') continue;
      const [x, y, w, h] = [left + scrollX, top + scrollY, width, height].map(length => Math.round(length * 10) / 10);
      found.push({ text, x, y, width: w, height: h, color: style.color, size: style.fontSize, weight: style.fontWeight });
    }
  };
  visit(document.body);
  return found.sort((a, b) => a.y - b.y || a.x - b.x);
}"""
SECTIONS = """() => [...document.querySelectorAll('summary')].filter(element => element.checkVisibility())
  .map(element => ({ role: 'DisclosureTriangle', name: element.textContent.trim(), value: '', expanded: element.parentElement.open }))"""
# A line of Playwright's list of what a screen reader sees; quoted as a whole if there is a colon in the name.
CONTROL_LINE = re.compile(r'''- '?(\w+) "(.*?)"((?: \[[^\]]*\])*)'?(?:: "?(.*?)"?)?'?$''', re.MULTILINE)
# Events made by a script have no pointer that could be captured, so the capture is simulated too.
TOUCH = """([kind, place]) => {
  if (kind === 'pointerdown') {
    window.finger = { on: document.elementFromPoint(...place) };
    Element.prototype.setPointerCapture = function () { finger.on = this; };
    Element.prototype.hasPointerCapture = function () { return finger.on === this; };
  }
  finger.place = place ?? finger.place;
  const [clientX, clientY] = finger.place;
  const pointer = { pointerId: 2, pointerType: 'touch', isPrimary: true };
  finger.on.dispatchEvent(new PointerEvent(kind, { clientX, clientY, ...pointer, bubbles: true, cancelable: true }));
}"""


@contextmanager
def told(what):
    """Playwright's errors as those of Browser, which the tests expect."""
    try:
        yield
    except Error as error:
        raise BrowserError(f'{what}: {error}') from error


class OtherBrowser(Browser):
    """kind: firefox or webkit. Use as a context manager, as Browser."""

    def __init__(self, kind):
        super().__init__()
        self.kind = kind
        self.context = None
        self.commands = {
            'Emulation.setDeviceMetricsOverride': self._set_size,
            'Emulation.setEmulatedMedia': self._set_media,
            'Emulation.setTimezoneOverride': lambda timezoneId: self.settings.update(timezone_id=timezoneId),
            'Emulation.setTouchEmulationEnabled': lambda enabled, maxTouchPoints: self.settings.update(has_touch=enabled),
            'Page.addScriptToEvaluateOnNewDocument': self._add_script,
            'Page.captureScreenshot': lambda format: {'data': base64.b64encode(self.page.screenshot(type=format))},
            'Page.navigate': lambda url: self.page.goto(url),
            'Runtime.evaluate': lambda expression: {'result': {'objectId': self.page.evaluate_handle(expression).as_element()}},
            'DOM.focus': lambda backendNodeId: backendNodeId.focus(),
            'DOM.setFileInputFiles': lambda files, objectId=None, backendNodeId=None: (objectId or backendNodeId).set_input_files(files),
            'Input.dispatchMouseEvent': self._mouse,
            'Input.dispatchTouchEvent': lambda type, touchPoints: self.page.evaluate(
                TOUCH, [FINGER[type], [touchPoints[0]['x'], touchPoints[0]['y']] if touchPoints else None]),
            'Input.dispatchKeyEvent': self._key,
            'Input.insertText': lambda text: self.page.keyboard.type(text),
        }

    def __enter__(self):
        os.environ.setdefault('PLAYWRIGHT_BROWSERS_PATH', str(TOOLS / 'browsers'))
        self.playwright = sync_playwright().start()
        try:
            self.program = getattr(self.playwright, self.kind).launch(env={**os.environ, 'HOME': str(TOOLS / 'home')})
        except Error as error:
            self.playwright.stop()
            raise BrowserError(str(error)) from error
        self._open_page()
        return self

    def __exit__(self, *error):
        self.program.close()
        self.playwright.stop()

    def _open_page(self):
        """The page itself is made when it is used first: Playwright wants to know its screen, time zone and scripts before."""
        if self.context:
            self.context.close()
        self.context, self.settings, self.scripts = None, {'locale': 'en-US'}, []
        self.addresses, self.last_traffic = [], time.monotonic()

    @property
    def page(self):
        if not self.context:
            self.context = self.program.new_context(**self.settings)
            for script in self.scripts:
                self.context.add_init_script(script)
            page = self.context.new_page()
            page.set_default_timeout(CALL_TIMEOUT_S * 1000)
            page.on('request', self._note_request)
            page.on('websocket', self._note_socket)
            for event in ('requestfinished', 'requestfailed', 'framenavigated'):
                page.on(event, self._note_traffic)
        return self.context.pages[0]

    def _note_traffic(self, _=None):
        self.last_traffic = time.monotonic()

    def _note_request(self, request):
        self.addresses.append(request.url)
        self._note_traffic()

    def _note_socket(self, socket):
        self.addresses.append(socket.url)
        for event in ('framereceived', 'framesent'):
            socket.on(event, self._note_traffic)

    # ---- The commands ----
    def call(self, method, **parameters):
        with told(method):
            return self.commands[method](**parameters)

    def _add_script(self, source):
        self.scripts.append(source)
        if self.context:
            self.context.add_init_script(source)

    def _set_size(self, width, height, deviceScaleFactor, mobile):
        size = {'width': width, 'height': height}
        if self.context:
            self.page.set_viewport_size(size)
        self.settings.update(viewport=size, device_scale_factor=deviceScaleFactor)

    def _set_media(self, features):
        wanted = {feature['name']: feature['value'] for feature in features}
        self.settings.update(color_scheme=wanted['prefers-color-scheme'], reduced_motion=wanted['prefers-reduced-motion'])

    def _mouse(self, type, x, y, button='left', clickCount=1):
        self.page.mouse.move(x, y)
        if type in MOUSE:
            getattr(self.page.mouse, MOUSE[type])(button=button)

    def _key(self, type, key, commands=(), **_):
        if commands:  # select all
            self.page.keyboard.press('Control+a')
        elif type == 'keyDown':
            self.page.keyboard.down(key)
        else:
            self.page.keyboard.up(key)

    # ---- What Browser does with events and with the trees of Chrome ----
    def wait(self, seconds):
        self.page.wait_for_timeout(seconds * 1000)

    def settle(self):
        end = time.monotonic() + SETTLE_LIMIT_S
        self.last_traffic = time.monotonic()
        while time.monotonic() < min(end, self.last_traffic + QUIET_S):
            self.wait(QUIET_S / 4)

    def run(self, script):
        for _ in range(MOST_LOADS):
            try:
                # Given directly, a script whose value is a function would run that too.
                return self.page.evaluate('script => (0, eval)(script)', script)
            except Error as error:
                if 'context was destroyed' not in str(error):
                    raise BrowserError(str(error)) from error
            self.wait(QUIET_S)  # another page is being loaded
        raise BrowserError(f'the page does not stop loading: {script}')

    def texts(self):
        with told('texts'):
            return self.page.evaluate(TEXTS, MIN_VISIBLE_PX)

    def controls(self):
        """Kind, name, value and states, as a screen reader gets them."""
        with told('controls'):
            found, lines = self.page.evaluate(SECTIONS), self.page.locator('body').aria_snapshot()
        for role, name, states, value in CONTROL_LINE.findall(lines):
            if role in CONTROL_ROLES or role in STANDARD_NAMES.values():
                found.append({'role': role, 'name': name, 'value': value, 'states': states.strip(), 'checked': str('[checked]' in states).lower()})
        return found

    def _named(self, role, name):
        if role in ELEMENTS:
            element = self.page.locator(ELEMENTS[role])
            return element.filter(has_text=name) if role == 'DisclosureTriangle' else self.page.get_by_label(name).and_(element)
        return self.page.get_by_role(STANDARD_NAMES.get(role, role), name=name)

    def find(self, name, role=None, index=0):
        roles, found = [role] if role else sorted(CONTROL_ROLES), []
        words = SPECIAL.sub(r'\\\g<0>', name)
        for pattern in (rf'^\s*{words}\s*$', rf'^\s*{words}\s+\S'):
            anywhere = reduce(lambda one, other: one.or_(other), (self._named(kind, re.compile(pattern)) for kind in roles))
            with told(name):
                found += anywhere.element_handles()
        places = [element for element in found if self.place(element)]
        if len(places) <= index:
            raise BrowserError(f'not found on the page: {role or "control"} "{name}"')
        return places[index]

    def place(self, number):
        try:
            return number.evaluate(PLACE)
        except Error:
            return None  # the element is gone

    def click_inside(self, name, across, down):
        with told(name):
            left, top, width, height = self.find(name).evaluate(BOX)
        self.click_at(left + width * across, top + height * down)
        self.settle()

    def choose(self, name, option):
        with told(name):
            self.find(name, 'combobox').select_option(label=option)
        self.settle()
