"""Wrap an ESP32-S3 firmware image's segments in a minimal ELF32 (EM_XTENSA=94)
so Ghidra's ELF loader maps each segment at its real vaddr.

Parses the image's own segment table (works on any version), rather than hardcoding offsets.
    python build_elf.py firmware.bin out.elf
"""
import struct
import sys

fw = open(sys.argv[1], "rb").read()
if fw[0] != 0xE9:
    sys.exit("not an ESP32 image (first byte != 0xE9)")

# parse header + segment table
seg_count = fw[1]
off = 24                                   # esp_image_header_t
segs = []                                  # (vaddr, length, file_off, flags)
for _ in range(seg_count):
    vaddr, length = struct.unpack_from("<II", fw, off)
    off += 8
    region = vaddr >> 24
    flags = {0x3c: 4,        # DROM rodata  -> R
             0x3f: 6,        # DRAM data    -> RW
             0x40: 5,        # IRAM         -> RX
             0x42: 5}.get(region, 4)        # IROM code    -> RX
    segs.append((vaddr, length, off, flags))
    off += length

ENTRY = struct.unpack_from("<I", fw, 4)[0]
EHSIZE, PHSIZE = 52, 32
n = len(segs)
ph_off = EHSIZE
data_off = EHSIZE + n * PHSIZE

blobs, phs, cur = [], [], data_off
for vaddr, ln, fo, fl in segs:
    blobs.append(fw[fo:fo + ln])
    phs.append((1, cur, vaddr, vaddr, ln, ln, fl, 4))     # PT_LOAD
    cur += ln

e_ident = b"\x7fELF" + bytes([1, 1, 1, 0]) + b"\x00" * 8
eh = e_ident + struct.pack("<HHIIIIIHHHHHH",
                           2, 94, 1, ENTRY, ph_off, 0, 0, EHSIZE, PHSIZE, n, 0, 0, 0)
out = bytearray(eh)
for p in phs:
    out += struct.pack("<IIIIIIII", *p)
for b in blobs:
    out += b
open(sys.argv[2], "wb").write(out)
print(f"wrote {sys.argv[2]} {len(out)} bytes, {n} segments, entry {ENTRY:#x}, "
      f"vaddrs {[hex(s[0]) for s in segs]}")
