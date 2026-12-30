#!/usr/bin/env python3
"""Reads the texts in a released image: nothing private may be in it, and every text that could print a password, a key or an address of the unit must have been
read by somebody. Usage: image_texts.py IMAGE [list]
Those that were read are in image_texts.txt beside this file, most of them ESP-IDF's own; a new one makes the check fail until somebody has read where the program
uses it and added the line. `list` prints all of them in that form. What really reaches the console is searched by secrets_check.py. Exit code 1 if something is wrong."""
import os
import re
import sys
from pathlib import Path

READ = Path(__file__).with_suffix('.txt')
TEXT = re.compile(rb'[\t\n\x1b -~]{5,}')
LOG_LINE = re.compile(r'^(\x1b\[[0-9;]*m)?[EWIDV] \(%\w+\) (%s: )?|\x1b\[0m|\s+$')   # what ESP-IDF puts around a message
SECRET = re.compile(r'pass(?!es|ed|ive)|key|token|secret|cookie|credential|psk|pmk|\bmac\b|bssid|%02x:%02x', re.IGNORECASE)
VALUE = re.compile(r'%[-0-9.*]*[a-zA-Z]')
PRIVATE = {
    'a folder of the computer that built it': re.compile(re.escape(os.path.expanduser('~')) + r'|/home/\w'),
    'an address of a home network': re.compile(r'\b(192\.168\.(?!4\.)|10\.(?!0\.0\.)|172\.(1[6-9]|2\d|3[01])\.)\d{1,3}\.?\d*\b'),   # 192.168.4.1 is the set-up page
    'a private key': re.compile(r'-----BEGIN [A-Z ]*PRIVATE KEY-----\s*\w'),
}


def texts_of(image):
    for found in TEXT.finditer(image):
        yield found.group().decode('ascii')


def main(path, *options):
    every = list(texts_of(Path(path).read_bytes()))
    lines = {LOG_LINE.sub('', LOG_LINE.sub('', text)).replace('\n', '\\n').strip() for text in every}
    secret = sorted(line for line in lines if SECRET.search(line) and VALUE.search(line))
    if options:
        print(*secret, sep='\n')
        return 0
    private = [f'{what}: {text.strip()[:80]!r}' for text in every for what, pattern in PRIVATE.items() if pattern.search(text)]
    read = set(READ.read_text(encoding='ascii').splitlines())
    unread = [line for line in secret if line not in read]
    print(*private, *(f'not read yet: {line!r}' for line in unread), sep='\n')
    print(f'{len(every)} texts, {len(private)} private, {len(secret)} about secrets, {len(unread)} of them not read yet')
    return 1 if private or unread or not every else 0


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3) or sys.argv[2:] not in ([], ['list']):
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
