#!/usr/bin/env python3
"""Stands in for the STM32 and the boiler while the real image runs in the emulator: answers every word as the boiler of the recordings did.

Usage: emulator_boiler.py SOCKET LOG [ID=DATA,...]. SOCKET is the second serial line of the emulator (UART 1 of the chip). Words and answers come from
specs/vectors/05e-*.json; ID=DATA (hexadecimal data) replaces the answer to reads of that ID, e.g. 0=000a for a burning flame. An ID that is in neither gets
UNKNOWN-DATAID. The boiler answers after 100 ms of real time. LOG gets a line per word: real time since the first one in ms, the word, the answer."""
import json
import pathlib
import socket
import sys
import time

VECTORS = pathlib.Path(__file__).resolve().parent.parent.parent / 'specs/vectors'
START, STOP = 0xA0, 0x60
STATUS, WORD, ANSWER = 1, 4, 5
WRITE, READ_ACK, WRITE_ACK, UNKNOWN_ID = 1, 4, 5, 7
VERSION = bytes.fromhex('a000020001000100010e050001000000000000000060')
BOILER_DELAY_S = 0.1


def word_in(frame):
    """Every half byte has a byte of its own, the lowest byte of the word first."""
    halves = frame[3:11]
    return sum((halves[2 * byte] << 4 | halves[2 * byte + 1]) << 8 * byte for byte in range(4))


def answer_frame(word):
    halves = [half for byte in range(4) for half in (word >> 8 * byte + 4 & 15, word >> 8 * byte & 15)]
    return bytes([START, 0, ANSWER, *halves, 0, 1, 0, 0, 0, 0, STOP])


def recorded_values():
    """Data that the recorded boiler gave for each ID it knows."""
    values = {}
    for path in sorted(VECTORS.glob('05e-*.json')):
        for calls in json.loads(path.read_text(encoding='utf-8'))['tasks'].values():
            for call in calls:
                data = call[2].get('data') if len(call) > 2 and call[1] == 'uart_read_bytes' else None
                frame = bytes.fromhex(data) if isinstance(data, str) else b''
                if len(frame) == 18 and frame[2] == ANSWER:
                    word = word_in(frame)
                    if word >> 28 & 7 in (READ_ACK, WRITE_ACK):
                        values[word >> 16 & 255] = word & 0xFFFF
    return values


def answer_to(word, values):
    data_id = word >> 16 & 255
    if data_id not in values:
        answer = UNKNOWN_ID << 28 | word & 0xFFFFFF
    elif word >> 28 & 7 == WRITE:
        answer = WRITE_ACK << 28 | word & 0xFFFFFF
    else:
        answer = READ_ACK << 28 | data_id << 16 | values[data_id]
    return answer | (answer.bit_count() & 1) << 31


def connect(path):
    for _ in range(300):
        line = socket.socket(socket.AF_UNIX)
        try:
            line.connect(path)
            return line
        except OSError:
            line.close()
            time.sleep(0.1)
    sys.exit(f'no emulator at {path}')


def main():
    values = recorded_values()
    for entry in filter(None, (sys.argv[3] if len(sys.argv) > 3 else '').split(',')):
        data_id, data = entry.split('=')
        values[int(data_id)] = int(data, 16)
    line = connect(sys.argv[1])
    first, received = None, b''
    with open(sys.argv[2], 'w', encoding='utf-8') as log:
        while block := line.recv(256):
            received += block
            while STOP in received:
                frame, received = received[:received.index(STOP) + 1], received[received.index(STOP) + 1:]
                frame = frame[max(frame.rfind(START), 0):]
                if len(frame) > 3 and frame[2] == STATUS:
                    line.sendall(VERSION)
                elif len(frame) > 11 and frame[2] == WORD:
                    now = time.monotonic()
                    first = first or now
                    answer = answer_to(word_in(frame), values)
                    time.sleep(BOILER_DELAY_S)
                    line.sendall(answer_frame(answer))
                    log.write(f'{(now - first) * 1000:8.0f} {word_in(frame):08x} {answer:08x}\n')
                    log.flush()


if __name__ == '__main__':
    main()
