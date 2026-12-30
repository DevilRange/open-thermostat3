"""A thermostat that lives in memory, with everything that the steps need of the real one (unit_link.Unit). For the tests and for `check`."""
import hashlib

from firmware_file import Revision

BLOCK = 0x10000


class PowerCut(BaseException):
    """No error that a step could catch by mistake."""


class MemoryUnit:
    def __init__(self, flash, mac, chip=Revision(3), block=Revision(0)):
        self.flash = bytearray(flash)
        self.flash_bytes = len(self.flash)
        self.mac, self.chip, self.block = mac, chip, block
        self.written = []           # (at, size) of every block, in order
        self.blocks_left = None     # so many blocks until the power fails
        self.torn_bytes = 0         # so much of the block that is hit is written by then; the rest of it is erased

    def read(self, at, size):
        return bytes(self.flash[at:at + size])

    def digest(self, at, size):
        return hashlib.md5(self.flash[at:at + size]).digest()

    def write(self, at, content):
        for start in range(0, len(content), BLOCK):
            block = content[start:start + BLOCK]
            if self.flash[at + start:at + start + len(block)] == block:
                continue
            if self.blocks_left == 0:
                self.flash[at + start:at + start + len(block)] = block[:self.torn_bytes].ljust(len(block), b'\xff')
                raise PowerCut
            if self.blocks_left is not None:
                self.blocks_left -= 1
            self.flash[at + start:at + start + len(block)] = block
            self.written.append((at + start, len(block)))

    def leave(self):
        pass
