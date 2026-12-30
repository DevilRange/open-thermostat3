"""Drives a headless Chrome over its debugging pipe. Python standard library only.

The browser runs in a network namespace that has nothing but the loopback interface, so an untrusted page cannot reach anything
except servers started in it. isolate() makes sure of it (needs unshare and ip, both part of every Linux system).
"""

import base64
import fcntl
import json
import os
import select
import shutil
import signal
import socket
import sys
import tempfile
import time

CHROME_NAMES = ('google-chrome', 'chromium', 'chromium-browser')
CHROME_OPTIONS = (
    '--headless=new', '--remote-debugging-pipe', '--no-first-run', '--no-default-browser-check', '--disable-sync',
    '--disable-background-networking', '--disable-component-update', '--disable-extensions', '--disable-default-apps',
    '--hide-scrollbars', '--force-color-profile=srgb', '--font-render-hinting=none', '--disable-gpu', '--mute-audio',
    '--no-proxy-server', '--lang=en-GB',
)
PIPE_IN, PIPE_OUT = 3, 4  # file numbers Chrome expects
FIRST_FREE_FILE = 10
CALL_TIMEOUT_S = 15
QUIET_S = 0.3
SETTLE_LIMIT_S = 4
READ_SIZE = 1 << 20
NETWORK_EVENTS = ('Network.requestWillBeSent', 'Network.loadingFinished', 'Network.webSocketFrameReceived',
                  'Network.webSocketFrameSent', 'Page.frameNavigated')
TEXT_STYLES = ('color', 'font-size', 'font-weight', 'visibility', 'opacity')
CONTROL_ROLES = {'button', 'link', 'textbox', 'spinbutton', 'combobox', 'switch', 'radio', 'checkbox', 'slider', 'tab',
                 'image', 'alert', 'status', 'dialog', 'InputTime', 'DisclosureTriangle', 'group'}
CONTROL_STATES = ('checked', 'pressed', 'selected', 'expanded', 'disabled', 'invalid', 'valuemin', 'valuemax')
KEY_CODES = {'Enter': 13, 'Escape': 27, 'Home': 36, 'End': 35, 'PageUp': 33, 'PageDown': 34, 'ArrowLeft': 37, 'ArrowUp': 38,
             'ArrowRight': 39, 'ArrowDown': 40, 'Tab': 9}
SELECT_ALL = 2  # modifier Ctrl
MIN_VISIBLE_PX = 1.5


class BrowserError(Exception):
    """The browser refused a command, or something on the page was not found."""


def isolate():
    """Restarts this program without network, except loopback, if it still has one."""
    if [name for _, name in socket.if_nameindex()] == ['lo']:
        return
    # First as the root user of a new namespace to switch loopback on, then back to the ordinary user, as Chrome wants it.
    back = f'ip link set lo up && exec unshare --user --map-user={os.getuid()} --map-group={os.getgid()} "$@"'
    os.execvp('unshare', ['unshare', '--user', '--map-root-user', '--net', 'sh', '-c', back, 'sh', sys.executable, *sys.argv])


def styles_text(strings, numbers):
    return dict(zip(TEXT_STYLES, (strings[number] if number >= 0 else '' for number in numbers)))


class Browser:
    """One Chrome process with one page. Use as a context manager so that it always ends."""

    def __init__(self, options=()):
        self.options = options

    def __enter__(self):
        self.profile = tempfile.mkdtemp(prefix='page-browser-')
        self.buffer, self.next_id, self.session, self.context = b'', 1, None, None
        self.pid = self._start()
        try:
            self._open_page()
        except BrowserError:
            self.__exit__()
            raise
        return self

    def _open_page(self):
        """A fresh page in a context of its own: no cookies or storage from earlier pages."""
        old, self.session = self.context, None
        if old:
            self.call('Target.disposeBrowserContext', browserContextId=old)
        self.context = self.call('Target.createBrowserContext')['browserContextId']
        target = self.call('Target.createTarget', url='about:blank', browserContextId=self.context)['targetId']
        self.session = self.call('Target.attachToTarget', targetId=target, flatten=True)['sessionId']
        for domain in ('Page', 'Network', 'Runtime', 'DOM', 'Accessibility'):
            self.call(f'{domain}.enable')
        self.addresses, self.last_traffic = [], time.monotonic()

    def __exit__(self, *error):
        try:
            os.killpg(self.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass  # it has ended by itself
        os.waitpid(self.pid, 0)
        os.close(self.reader)
        os.close(self.writer)
        shutil.rmtree(self.profile, ignore_errors=True)

    def _start(self):
        program = next(filter(None, map(shutil.which, CHROME_NAMES)), None)
        if not program:
            raise BrowserError('no Chrome or Chromium found')
        chrome_reads, self.writer = map(self._high, os.pipe())
        self.reader, chrome_writes = map(self._high, os.pipe())
        actions = [(os.POSIX_SPAWN_DUP2, chrome_reads, PIPE_IN), (os.POSIX_SPAWN_DUP2, chrome_writes, PIPE_OUT),
                   (os.POSIX_SPAWN_OPEN, 2, os.devnull, os.O_WRONLY, 0)]
        arguments = [program, *CHROME_OPTIONS, *self.options, f'--user-data-dir={self.profile}', 'about:blank']
        pid = os.posix_spawn(program, arguments, os.environ, file_actions=actions, setpgroup=0)
        os.close(chrome_reads)
        os.close(chrome_writes)
        return pid

    @staticmethod
    def _high(number):
        """Moves a file number out of the way of the two that Chrome expects."""
        moved = fcntl.fcntl(number, fcntl.F_DUPFD_CLOEXEC, FIRST_FREE_FILE)
        os.close(number)
        return moved

    # ---- Messages ----
    def call(self, method, **parameters):
        """Sends a command and returns its result."""
        number, self.next_id = self.next_id, self.next_id + 1
        message = {'id': number, 'method': method, 'params': parameters}
        if self.session:
            message['sessionId'] = self.session
        data = json.dumps(message).encode() + b'\0'
        while data:
            data = data[os.write(self.writer, data):]
        end = time.monotonic() + CALL_TIMEOUT_S
        while time.monotonic() < end:
            answer = self._read(end - time.monotonic())
            if answer and answer.get('id') == number:
                if 'error' in answer:
                    raise BrowserError(f"{method}: {answer['error']['message']}")
                return answer['result']
        raise BrowserError(f'{method}: no answer')

    def _read(self, seconds):
        """The next message, or None after the given time. Events also go to _watch."""
        while b'\0' not in self.buffer:
            if not select.select([self.reader], [], [], max(0, seconds))[0]:
                return None
            data = os.read(self.reader, READ_SIZE)
            if not data:
                raise BrowserError('the browser has ended')
            self.buffer += data
        line, self.buffer = self.buffer.split(b'\0', 1)
        message = json.loads(line)
        if 'method' in message:
            self._watch(message['method'], message['params'])
        return message

    def _watch(self, event, details):
        if event in NETWORK_EVENTS:
            self.last_traffic = time.monotonic()
        if event == 'Network.requestWillBeSent':
            self.addresses.append(details['request']['url'])
        elif event == 'Network.webSocketCreated':
            self.addresses.append(details['url'])

    def wait(self, seconds):
        """Lets the page run."""
        end = time.monotonic() + seconds
        while (left := end - time.monotonic()) > 0:
            self._read(left)

    def settle(self):
        """Waits until the page has stopped loading."""
        end = time.monotonic() + SETTLE_LIMIT_S
        self.last_traffic = time.monotonic()
        while time.monotonic() < min(end, self.last_traffic + QUIET_S):
            self._read(QUIET_S / 4)

    # ---- Page ----
    def new_page(self, width, height, scale, dark, clock_s, time_zone):
        """A fresh page with this screen size and colour scheme, and a clock that starts at the same moment on every page."""
        self._open_page()
        self.resize(width, height, scale)
        features = [{'name': 'prefers-color-scheme', 'value': 'dark' if dark else 'light'},
                    {'name': 'prefers-reduced-motion', 'value': 'reduce'}]
        self.call('Emulation.setEmulatedMedia', features=features)
        self.call('Emulation.setTimezoneOverride', timezoneId=time_zone)
        source = ('{const real=Date,shift=%d-real.now();'
                  'Date=class extends real{constructor(...a){a.length?super(...a):super(real.now()+shift)}'
                  'static now(){return real.now()+shift}};}' % (clock_s * 1000))
        self.call('Page.addScriptToEvaluateOnNewDocument', source=source)

    def resize(self, width, height, scale):
        self.size = (width, height, scale)
        self.call('Emulation.setDeviceMetricsOverride', width=width, height=height, deviceScaleFactor=scale, mobile=False)

    def open(self, address):
        self.call('Page.navigate', url=address)
        self.settle()

    def run(self, script):
        """Runs JavaScript in the page and returns its value."""
        answer = self.call('Runtime.evaluate', expression=script, returnByValue=True, awaitPromise=True)
        if 'exceptionDetails' in answer:
            details = answer['exceptionDetails']
            raise BrowserError(details.get('exception', {}).get('description') or details.get('text', 'script failed'))
        return answer['result'].get('value')

    def picture(self, whole_page):
        """PNG of the window, or of the whole page with the window grown to its height."""
        size = self.size
        if whole_page:
            height = self.run('document.documentElement.scrollHeight')
            self.resize(size[0], max(size[1], height), size[2])
            self.wait(QUIET_S / 3)
        data = base64.b64decode(self.call('Page.captureScreenshot', format='png')['data'])
        texts, controls = self.texts(), self.controls()
        if whole_page:
            self.resize(*size)
        return data, texts, controls

    # ---- What is visible ----
    def texts(self):
        """Every visible piece of text with its place, colour, size and weight, from top to bottom."""
        shot = self.call('DOMSnapshot.captureSnapshot', computedStyles=list(TEXT_STYLES))
        strings, document = shot['strings'], shot['documents'][0]
        layout, parents = document['layout'], document['nodes']['parentIndex']
        place = dict(zip(layout['nodeIndex'], layout['bounds']))
        found = []
        for node, text, bounds, styles in zip(layout['nodeIndex'], layout['text'], layout['bounds'], layout['styles']):
            words = strings[text].strip() if text >= 0 else ''
            box = place.get(parents[node], bounds)
            look = styles_text(strings, styles)
            if words and min(box[2:]) > MIN_VISIBLE_PX and look['visibility'] != 'hidden' and look['opacity'] != '0':
                found.append({'text': words, 'x': round(bounds[0], 1), 'y': round(bounds[1], 1), 'width': round(bounds[2], 1),
                              'height': round(bounds[3], 1), 'color': look['color'], 'size': look['font-size'],
                              'weight': look['font-weight']})
        return sorted(found, key=lambda item: (item['y'], item['x']))

    def controls(self):
        """Every control as a screen reader sees it: kind, name, value and state."""
        found = []
        for node in self.call('Accessibility.getFullAXTree')['nodes']:
            role = node.get('role', {}).get('value')
            if node.get('ignored') or role not in CONTROL_ROLES:
                continue
            states = {item['name']: item['value'].get('value') for item in node.get('properties', ())
                      if item['name'] in CONTROL_STATES}
            found.append({'role': role, 'name': node.get('name', {}).get('value', ''),
                          'value': node.get('value', {}).get('value', ''), **states})
        return found

    # ---- What a person does ----
    def find(self, name, role=None, index=0):
        """The visible control with this name for screen readers; the first words of the name are enough. role narrows the search."""
        exact, longer = [], []
        for node in self.call('Accessibility.getFullAXTree')['nodes']:
            kind, words = node.get('role', {}).get('value'), node.get('name', {}).get('value', '')
            if node.get('ignored') or kind not in CONTROL_ROLES or role not in (None, kind):
                continue
            if words == name:
                exact.append(node['backendDOMNodeId'])
            elif words.startswith(name + ' '):
                longer.append(node['backendDOMNodeId'])
        places = [number for number in exact + longer if self.place(number)]
        if len(places) <= index:
            raise BrowserError(f'not found on the page: {role or "control"} "{name}"')
        return places[index]

    def place(self, number):
        """Middle of an element in the window, or None if it has no box."""
        try:
            self.call('DOM.scrollIntoViewIfNeeded', backendNodeId=number)
            quad = self.call('DOM.getContentQuads', backendNodeId=number)['quads'][0]
        except (BrowserError, IndexError):
            return None
        return sum(quad[0::2]) / 4, sum(quad[1::2]) / 4

    def click_at(self, x, y):
        for kind in ('mousePressed', 'mouseReleased'):
            self.call('Input.dispatchMouseEvent', type=kind, x=x, y=y, button='left', clickCount=1)

    def click(self, name, role=None, index=0):
        self.click_at(*self.place(self.find(name, role, index)))
        self.settle()

    def click_beside(self, text, distance):
        """Clicks this many pixels to the left of a visible text, for boxes that have no name of their own."""
        found = [item for item in self.texts() if item['text'] == text]
        if not found:
            raise BrowserError(f'text not found on the page: "{text}"')
        across, down = self.run('[scrollX, scrollY]')
        self.click_at(found[-1]['x'] - across - distance, found[-1]['y'] - down + found[-1]['height'] / 2)
        self.settle()

    def click_inside(self, name, across, down):
        """Clicks at a place inside a control, given as fractions of its width and height."""
        quad = self.call('DOM.getContentQuads', backendNodeId=self.find(name))['quads'][0]
        self.click_at(quad[0] + (quad[2] - quad[0]) * across, quad[1] + (quad[5] - quad[1]) * down)
        self.settle()

    def fill(self, name, text, index=0):
        """Replaces the text of an input field."""
        self.call('DOM.focus', backendNodeId=self.find(name, None, index))
        self.call('Input.dispatchKeyEvent', type='keyDown', key='a', code='KeyA', windowsVirtualKeyCode=65,
                  modifiers=SELECT_ALL, commands=['selectAll'])
        self.press('Delete')
        self.call('Input.insertText', text=text)
        self.run('document.activeElement.dispatchEvent(new Event("change",{bubbles:true}))')
        self.settle()

    def choose(self, name, option):
        """Picks an option of a list by its text."""
        handle = self.call('DOM.resolveNode', backendNodeId=self.find(name, 'combobox'))['object']['objectId']
        script = ('function(text){const o=[...this.options].find(o=>o.text===text);if(!o)return false;this.value=o.value;'
                  'for(const kind of ["input","change"])this.dispatchEvent(new Event(kind,{bubbles:true}));return true}')
        answer = self.call('Runtime.callFunctionOn', objectId=handle, functionDeclaration=script,
                           arguments=[{'value': option}], returnByValue=True)
        if not answer['result']['value']:
            raise BrowserError(f'"{name}" has no option "{option}"')
        self.settle()

    def press(self, key):
        code = KEY_CODES.get(key, ord(key[0].upper()) if len(key) == 1 else 46)
        text = {'text': key} if len(key) == 1 else {}
        self.call('Input.dispatchKeyEvent', type='keyDown', key=key, code=key, windowsVirtualKeyCode=code, **text)
        self.call('Input.dispatchKeyEvent', type='keyUp', key=key, code=key, windowsVirtualKeyCode=code)
