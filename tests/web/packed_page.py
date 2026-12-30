#!/usr/bin/env python3
"""The page as the thermostat sends it: packed by the program that fills the image, and unpacked again.

    packed_page.py FOLDER TARGET

Writes the files of FOLDER to TARGET. The browser tests use these files, not those of the repository.
"""

import gzip
import re
import subprocess
import sys
from contextlib import contextmanager
from pathlib import Path
from tempfile import TemporaryDirectory

PACKER = Path(__file__).resolve().parents[2] / 'firmware/components/network/pack_pages.py'
LINE = re.compile(r'\{"([^"]+)", "[^"]+", (true|false), (\d+), (\d+)\},')
VERSION = 'VERSION'  # leaves /a/VERSION/ in the HTML files as it is


def packed_files(folder):
    """The parts of the image: name, bytes, are they zipped? Ends with the packer's message if it refuses a file."""
    with TemporaryDirectory() as output:
        done = subprocess.run([sys.executable, '-I', PACKER, folder, VERSION, output], stderr=subprocess.PIPE, text=True, check=False)
        if done.returncode:
            sys.exit(done.stderr.strip())
        data, table = (Path(output, name).read_bytes() for name in ('page_data.bin', 'page_table.inc'))
    files = [(name, data[int(start):int(start) + int(length)], zipped == 'true') for name, zipped, start, length in LINE.findall(table.decode())]
    assert sum(len(part) for _, part, _ in files) == len(data), 'every byte of the image belongs to a file'
    return files


def unpack(folder, target):
    for name, part, is_zipped in packed_files(folder):
        file = Path(target, name)
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(gzip.decompress(part) if is_zipped else part)


@contextmanager
def page_as_sent(folder):
    """A folder with the files as the thermostat sends them, for as long as it is needed."""
    with TemporaryDirectory(prefix='ot3-page-') as target:
        unpack(folder, target)
        yield Path(target)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    unpack(*sys.argv[1:])
