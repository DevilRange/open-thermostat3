#!/usr/bin/env python3
"""Checks of the page files that need no browser: rules of spec 03e and of the brief that a person easily breaks.

    check_files.py FOLDER

Prints one line per finding. Exit code 1 if there is one.
"""

import re
import sys
from pathlib import Path

from packed_page import packed_files

LARGEST_PACKED = 135_000  # docs/resource-budget.md, with F05
MOST_LINES = 400
# Ways to turn text into HTML or code. dom.js reads the icons with DOMParser, and only them.
FORBIDDEN = ('innerHTML', 'outerHTML', 'insertAdjacentHTML', 'document.write', 'eval(', 'new Function', 'srcdoc', 'createContextualFragment')
ICON_READER = ('js/dom.js', 'DOMParser')
# Addresses that are only names or texts: nothing is loaded from them.
ALLOWED_ADDRESSES = ('http://www.w3.org/2000/svg', 'http://192.168.4.1', 'https://creativecommons.org/licenses/by/4.0/')
ADDRESS = re.compile(r'(?:https?:)?//[a-zA-Z0-9][\w.-]*\.[\w/.-]+')
IMPORT = re.compile(r"""(?:from|import)\s*['"]([^'"]+)['"]""")
ON_DEMAND = re.compile(r"""\bimport\s*\(\s*([^)]*)\)""")  # loaded only when it is needed, so without a line in the HTML file
PRELOAD = re.compile(r'rel="modulepreload" href="/a/VERSION/([^"]+)"')
LOADED = re.compile(r'(?:src|href)="/(?:a/VERSION/)?([^"]+)"')
UNVERSIONED = re.compile(r'(?:src|href)="(/(?:css|js|img)/[^"]+)"')
MODULE = re.compile(r'<script type="module" src="/a/VERSION/([^"]+)"')
COLOUR = re.compile(r'#[0-9a-fA-F]{3,8}\b')
VALUE_LINE = re.compile(r'\s+--[\w-]+:')
FIXES = 'js/fixes.js'
SWITCH = re.compile(r'^  (\w+): (?:true|false), // (?:[BFD]\d+|own check)( open)?$', re.MULTILINE)
ASKED = re.compile(r'\bFIXES\.(\w+)')


def texts(folder):
    return {str(path.relative_to(folder)): path.read_text() for path in sorted(folder.rglob('*')) if path.suffix in ('.html', '.css', '.js', '.svg')}


def path_from(name, target):
    return str((Path('/') / Path(name).parent / target).resolve())[1:]


def used_modules(files, name, seen):
    """All modules that a module loads at its start, directly or through others."""
    for target in IMPORT.findall(files[name]):
        path = path_from(name, target)
        if path not in seen:
            seen.add(path)
            if path in files:
                used_modules(files, path, seen)
    return seen


def check_text(name, text):
    for word in FORBIDDEN:
        if word in text:
            yield f'{name}: {word} is not allowed'
    if ICON_READER[1] in text and name != ICON_READER[0]:
        yield f'{name}: {ICON_READER[1]} is only allowed in {ICON_READER[0]}'
    for address in ADDRESS.findall(text):
        if not address.startswith(ALLOWED_ADDRESSES):
            yield f'{name}: address of another computer: {address}'
    if text.count('\n') > MOST_LINES:
        yield f'{name}: more than {MOST_LINES} lines'


def check_page(name, files):
    """Everything a page names exists, and it names every module it needs, so that the browser can ask for all at once."""
    text = files[name]
    for target in LOADED.findall(text):
        if target not in files:
            yield f'{name}: {target} does not exist'
    for address in UNVERSIONED.findall(text):
        yield f'{name}: {address} has to stand below /a/VERSION, or browsers keep an old file'
    if text.find('js/theme.js') > text.find('rel="stylesheet"'):
        yield f'{name}: the theme has to be set before the first style sheet'
    for module in MODULE.findall(text):
        if module not in files:
            continue
        needed, named = used_modules(files, module, set()), set(PRELOAD.findall(text))
        yield from (f'{name}: add <link rel="modulepreload" href="/a/VERSION/{path}">' for path in sorted(needed - named))
        yield from (f'{name}: modulepreload of {path} is not needed' for path in sorted(named - needed))


def check_colours(name, text):
    """Colours are named in style values (--name: ...); pictures inside a style sheet are the exception."""
    for number, line in enumerate(text.splitlines(), 1):
        if 'data:image' not in line and COLOUR.search(line) and not VALUE_LINE.match(line):
            yield f'{name}:{number}: colour without a name'


def check_switches(files):
    """A misspelt switch would count as off without a word, and a switch that nobody asks for would promise a fix that is not there."""
    switches = {name: bool(is_open) for name, is_open in SWITCH.findall(files[FIXES])}
    if len(switches) != len(re.findall('// (?:[BFD][0-9]|own check)', files[FIXES])):
        yield f'{FIXES}: every switch needs a line of the form "name: true, // B91"'
    asked = {switch: name for name, text in files.items() for switch in ASKED.findall(text)}
    yield from (f'{asked[switch]}: there is no switch {switch}' for switch in sorted(set(asked) - set(switches)))
    yield from (f'{FIXES}: nobody asks for {switch}; mark it "open"' for switch, is_open in switches.items() if switch not in asked and not is_open)
    yield from (f'{FIXES}: {switch} is in use, remove "open"' for switch, is_open in switches.items() if switch in asked and is_open)


def main():
    folder = Path(sys.argv[1])
    files, findings = texts(folder), []
    for name, text in files.items():
        findings += check_text(name, text)
        findings += [f'{name}: import({target}) names no file of ours' for target in ON_DEMAND.findall(text) if path_from(name, target.strip("'")) not in files]
        if name.endswith('.html') and MODULE.search(text):
            findings += check_page(name, files)
        if name.endswith('.css'):
            findings += check_colours(name, text)
    findings += check_switches(files)
    packed = sum(len(part) for _, part, _ in packed_files(folder))
    if packed > LARGEST_PACKED:
        findings.append(f'{packed} bytes packed, more than {LARGEST_PACKED}')
    print(*findings, sep='\n', end='\n' if findings else '')
    print(f'{len(files)} files, {sum(map(len, map(str.encode, files.values())))} bytes, {packed} packed without comments (limit {LARGEST_PACKED})')
    return 1 if findings else 0


if __name__ == '__main__':
    sys.exit(main())
