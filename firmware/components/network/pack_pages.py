#!/usr/bin/env python3
"""Packs the web page into the image. Usage: pack_pages.py FOLDER VERSION OUTPUT_FOLDER

Writes page_data.bin, all files one behind the other, and page_table.inc, one line for each: name, type, zipped, place, length.
In the HTML files /a/VERSION/ becomes the address of this version, so browsers may keep the files.
In .js and .css, lines that are nothing but a comment become empty, except comments about a licence. The lines stay, so an error message names the
right one. What this program cannot read for certain it refuses, with file and line. tests/web/packed.test.js compares the programs before and after."""
import gzip
import pathlib
import re
import sys

TYPES = {'.html': 'text/html', '.css': 'text/css', '.js': 'text/javascript', '.svg': 'image/svg+xml', '.png': 'image/png', '.ico': 'image/x-icon'}
READY_ZIPPED = ('.png', '.ico')
PLACEHOLDER = b'/a/VERSION/'
LICENCE = re.compile(r'licen[cs]e|copyright|\(c\)', re.IGNORECASE)   # MIT, ISC and CC BY ask for these lines
COMMENT_START = re.compile(r'[ \t]*/[/*]')
BLOCK = r'(?P<block>/\*.*?\*/)'
QUOTED = r"""(?P<quoted>'(?:\\[^\n]|[^'\\\n])*'|"(?:\\[^\n]|[^"\\\n])*")"""
CSS_PART = re.compile(rf"""{BLOCK}|{QUOTED}|(?P<address>\burl\([^)'"]*\))|(?P<sign>.)""", re.DOTALL)
JS_PART = re.compile(rf'(?P<space>\s+)|(?P<line>//[^\n]*)|{BLOCK}|{QUOTED}|(?P<word>\.?[\w$]+)|(?P<sign>\+\+|--|.)', re.DOTALL)
TEMPLATE_TEXT = re.compile(r'(?:\\.|\$(?!\{)|[^\\`$])*', re.DOTALL)
PATTERN = re.compile(r'/(?:\\[^\n]|\[(?:\\[^\n]|[^\]\\\n])*\]|[^/\\\[\n])+/')
# After these words a "/" starts a pattern; after any other word it divides. After ")" it divides, except behind the condition of one of these.
WITH_CONDITION = {'if', 'while', 'for', 'with'}
CONDITION, TEXT = '<condition>', '<text>'
BEFORE_PATTERN = {'return', 'typeof', 'case', 'in', 'of', 'delete', 'void', 'throw', 'new', 'else', 'do', 'instanceof', 'yield', 'await'}


class NotCertain(Exception):
    """A place that cannot be read for certain: its position and why."""


def css_comments(text):
    """Start and end of every comment."""
    for part in CSS_PART.finditer(text):
        if part.lastgroup == 'block':
            yield part.span()
        elif part.lastgroup == 'sign' and (part[0] in '\'"' or text.startswith('/*', part.start())):
            raise NotCertain(part.start(), 'has no end')


def end_of_pattern(text, at, before):
    """Where the pattern ends that starts at this "/", or just behind the "/" if it divides. before: the word or sign in front of it."""
    if before == '}' and '/' in text[at + 1:].split('\n', 1)[0]:   # behind a block a pattern, behind an object a division
        raise NotCertain(at, 'a pattern or a division? Write it in another way')
    if before in (')', ']', '}', '++', '--', TEXT) or (re.match(r'\.?[\w$]', before) and before not in BEFORE_PATTERN):
        return at + 1
    if pattern := PATTERN.match(text, at):
        return pattern.end()
    raise NotCertain(at, 'a pattern without an end')


def end_of_template(text, at):
    """The end of the text in backticks that goes on here, and whether a value comes there. A line in it that looks like a comment is refused."""
    end = TEMPLATE_TEXT.match(text, at).end()
    for line in re.finditer(r'\n', text[at:end]):
        if COMMENT_START.match(text, at + line.end()):
            raise NotCertain(at + line.end(), 'looks like a comment, but belongs to a text')
    if end == len(text):
        raise NotCertain(at, 'a text in backticks without an end')
    return (end + 1, False) if text[end] == '`' else (end + 2, True)


def js_comments(text):
    """Start and end of every comment."""
    at, before = 0, ''
    values = []     # open braces in each value of a text in backticks that is not finished yet
    brackets = []   # for each open one: does it hold a condition?
    while at < len(text):
        part = JS_PART.match(text, at)
        kind, sign, start, at = part.lastgroup, part[0], at, part.end()
        if kind in ('line', 'block'):
            if values:
                raise NotCertain(start, 'a comment inside a text in backticks')
            yield start, at
        if kind in ('line', 'block', 'space'):
            continue
        if kind == 'sign':
            if sign in '\'"' or text.startswith('/*', start):
                raise NotCertain(start, 'has no end')
            if sign == '(':
                brackets.append(before in WITH_CONDITION)
            elif sign == ')' and brackets and brackets.pop():
                sign = CONDITION
            elif sign == '/':
                at = end_of_pattern(text, start, before)
                sign = '/' if at == start + 1 else TEXT
            elif values and sign in '{}':
                values[-1] += 1 if sign == '{' else -1
            value_ends = bool(values) and values[-1] < 0
            if value_ends:
                values.pop()
            if sign == '`' or value_ends:
                at, value_comes = end_of_template(text, at)
                sign = '{' if value_comes else TEXT
                if value_comes:
                    values.append(0)
        before = TEXT if kind == 'quoted' else sign


def stands_alone(text, start, end):
    """Is there nothing else on the lines of this comment?"""
    return not (text[text.rfind('\n', 0, start) + 1:start] + text[end:].split('\n', 1)[0]).strip()


def without_comments(text, comments):
    """Comments that follow each other line by line are one: all of it stays if one of its lines is about a licence."""
    groups = []
    for start, end in comments:
        if stands_alone(text, start, end):
            if groups and not text[groups[-1][-1][1]:start].strip(' \t').replace('\n', '', 1):
                groups[-1].append((start, end))
            else:
                groups.append([(start, end)])
    kept, at = [], 0
    for group in groups:
        start, end = group[0][0], group[-1][1]
        if not LICENCE.search(text, start, end):
            kept += [text[at:start].rstrip(' \t'), '\n' * text.count('\n', start, end)]
            at = end
    return ''.join(kept) + text[at:]


def contents(file, version):
    """What the thermostat sends for this file, before it is zipped."""
    data = file.read_bytes()
    if file.suffix == '.html':
        return data.replace(PLACEHOLDER, f'/a/{version}/'.encode())
    if file.suffix not in ('.js', '.css'):
        return data
    text = data.decode()
    try:
        return without_comments(text, js_comments(text) if file.suffix == '.js' else css_comments(text)).encode()
    except NotCertain as fault:
        at, reason = fault.args
        sys.exit(f'{file}, line {text.count(chr(10), 0, at) + 1}: {reason}')


def packed(file, version):
    data = contents(file, version)
    return data if file.suffix in READY_ZIPPED else gzip.compress(data, 9, mtime=0)


def main(folder, version, output):
    if not re.fullmatch(r'[\w.+-]+', version):
        sys.exit(f'version "{version}" cannot stand in an address')
    version = version[:31]  # the firmware knows no more of it (esp_app_desc_t)
    folder, output = pathlib.Path(folder), pathlib.Path(output)
    data, lines = b'', []
    for file in sorted(path for path in folder.rglob('*') if path.is_file()):
        if file.suffix not in TYPES:
            sys.exit(f'{file}: unknown type of file')
        content = packed(file, version)
        zipped = str(file.suffix not in READY_ZIPPED).lower()
        lines.append(f'{{"{file.relative_to(folder).as_posix()}", "{TYPES[file.suffix]}", {zipped}, {len(data)}, {len(content)}}},\n')
        data += content
    output.mkdir(parents=True, exist_ok=True)
    (output / 'page_data.bin').write_bytes(data)
    (output / 'page_table.inc').write_text(''.join(lines))


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
