#!/usr/bin/env python3
"""Find functions of one firmware image in another: same machine code except call targets, L32R literal addresses; literal values are compared.
Usage: python3 tools/re/funcmatch.py FROM.bin TO.bin ADDR:SIZE ...      (hex address, decimal size as in index.tsv)
Prints per function: address in TO, or 'no match' (changed or removed), and literals whose value differs (pointers usually do)."""
import re, struct, sys
def segs(b):
    n = b[1]; p = 24; r = []
    for _ in range(n): a, l = struct.unpack_from('<II', b, p); r.append((a, b[p + 8:p + 8 + l])); p += 8 + l
    return r
def at(S, a, n):
    for s, d in S:
        if s <= a < s + len(d): return d[a - s:a - s + n]
def target(w, i):
    """branch target of the instruction w at offset i, or None"""
    sx = lambda v, n: v - (1 << n) if v >> (n - 1) else v
    if len(w) == 2: return i + 4 + (w[1] >> 4 | (w[0] >> 4 & 3) << 4) if w[0] & 15 == 12 and w[0] & 0x80 else None      # beqz.n, bnez.n
    op, n, m, r = w[0] & 15, w[0] >> 4 & 3, w[0] >> 6, w[1] >> 4
    if op == 7: return i + 4 + sx(w[2], 8)
    if op != 6: return None
    if n == 0: return i + 4 + sx((w[0] | w[1] << 8 | w[2] << 16) >> 6, 18)
    if n == 1: return i + 4 + sx((w[1] | w[2] << 8) >> 4, 12)
    if n == 3 and m == 0: return None                                       # entry
    if n == 3 and m == 1: return i + 4 + (w[2] if r >= 8 else sx(w[2], 8))  # loop..., bt, bf
    return i + 4 + sx(w[2], 8)
def pattern(code):
    """regex and list of (offset, kind) of the masked instructions; follows the control flow, filler bytes are ignored"""
    N = len(code); mask = [b'.'] * N; lit = []; todo = [0]; seen = set()
    while todo:
        i = todo.pop()
        while 0 <= i < N and i not in seen:
            seen.add(i); op = code[i] & 15; n = 2 if op >= 8 else 3; w = code[i:i + n]
            if len(w) < n: break
            if op == 1: mask[i] = re.escape(w[:1]); lit.append((i, 'l'))
            elif op == 5: mask[i] = b'[' + b''.join(b'\\x%02x' % ((w[0] & 0x3f) | k << 6) for k in range(4)) + b']'; lit.append((i, 'c'))
            else:
                for k in range(n): mask[i + k] = re.escape(w[k:k + 1])
            t = target(w, i)
            if t is not None: todo.append(t)
            if (op == 6 and w[0] >> 4 & 3 == 0) or w in (b'\x1d\xf0', b'\x0d\xf0', b'\x90\x00\x00', b'\x80\x00\x00') or (n == 3 and op == 0 and w[0] & 0xf0 == 0xa0 and w[1:] == b'\x0f\x00' or w[1:] == b'\x08\x00' and w[0] == 0xa0): break
            i += n
    return b''.join(mask), sorted(lit)
def value(S, pc, w): a = ((pc + 3) & ~3) + ((struct.unpack('<H', w)[0] | 0xffff0000) << 2); v = at(S, a & 0xffffffff, 4); return struct.unpack('<I', v)[0] if v else None
def find(A, B, a, n):
    code = at(A, a, n); pat, lit = pattern(code); hits = [s + m.start() for s, d in B if s >= 0x40370000 for m in re.finditer(pat, d, re.S)]; r = []
    for h in hits:
        c = at(B, h, n); d = [(hex(a + i), x, y) for i, k in lit if k == 'l' for x, y in [(value(A, a + i, code[i + 1:i + 3]), value(B, h + i, c[i + 1:i + 3]))] if x != y]; r.append((h, d))
    return r
if __name__ == '__main__':
    A, B = (segs(open(f, 'rb').read()) for f in sys.argv[1:3])
    for x in sys.argv[3:]:
        a, n = x.split(':'); r = find(A, B, int(a, 16), int(n)); print(a, 'no match' if not r else ' | '.join(hex(h) + (' literals: ' + ', '.join(f'{p}:{v:#x}->{w:#x}' for p, v, w in d if v is not None and w is not None) if d else ' same literals') for h, d in r[:3]))
