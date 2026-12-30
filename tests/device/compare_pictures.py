#!/usr/bin/env python3
"""Compares two pictures of the screen, pixel by pixel. Usage: compare_pictures.py OURS OTHER [--png FILE]

A picture is a frame buffer (480 lines of 480 pixels of 16 bits, high byte first) from firmware/debug_emulator.sh or device_picture, or a PNG file from
screen_states. --png writes OURS as a picture to look at. Exit status 0: identical."""
import argparse
import struct
import sys
import zlib

SIZE = 480


def spread(pixel):
    """As write_png() in tests/screen/png.cpp."""
    return bytes(((pixel >> 11) * 255 // 31, (pixel >> 5 & 63) * 255 // 63, (pixel & 31) * 255 // 31))


def load(path):
    with open(path, 'rb') as file:
        content = file.read()
    if not content.startswith(b'\x89PNG'):
        if len(content) != SIZE * SIZE * 2:
            sys.exit(f'{path}: {len(content)} bytes are not a picture')
        return [spread(pixel) for pixel, in struct.iter_unpack('>H', content)]
    packed, at = b'', 8
    while at < len(content):
        length, kind = struct.unpack_from('>I4s', content, at)
        packed += content[at + 8:at + 8 + length] if kind == b'IDAT' else b''
        at += length + 12
    rows, stride = zlib.decompress(packed), SIZE * 3 + 1
    if len(rows) != SIZE * stride or any(rows[::stride]):
        sys.exit(f'{path}: not a PNG file of tests/screen')
    return [rows[line * stride + 1 + x * 3:line * stride + 4 + x * 3] for line in range(SIZE) for x in range(SIZE)]


def write_png(path, pixels):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\0' + b''.join(pixels[line * SIZE:(line + 1) * SIZE]) for line in range(SIZE))
    with open(path, 'wb') as file:
        file.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', SIZE, SIZE, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows, 9)) +
                   chunk(b'IEND', b''))


def main():
    arguments = argparse.ArgumentParser()
    arguments.add_argument('ours')
    arguments.add_argument('other')
    arguments.add_argument('--png')
    options = arguments.parse_args()
    ours, other = load(options.ours), load(options.other)
    if options.png:
        write_png(options.png, ours)
    different = [at for at, (a, b) in enumerate(zip(ours, other)) if a != b]
    print(f'{len(different)} of {SIZE * SIZE} pixels differ; {len(set(ours))} colours, {sum(pixel != ours[0] for pixel in ours)} pixels are not background')
    if different:
        columns = [at % SIZE for at in different]
        print(f'between x {min(columns)} and {max(columns)}, y {different[0] // SIZE} and {different[-1] // SIZE}')
    return 1 if different else 0


if __name__ == '__main__':
    sys.exit(main())
