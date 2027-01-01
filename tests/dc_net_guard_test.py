#!/usr/bin/env python3
"""Runs the real code of dc_net_guard.c with the way in and out of KOS, in a
small SH4, and puts an interrupt that cannot be at each step, and another at
each step of that one. All the registers must come out as they were."""
import random, struct, subprocess, sys

elf = sys.argv[1] if len(sys.argv) > 1 else 'build/aoe2dc.elf'
nm = sys.argv[2] if len(sys.argv) > 2 else 'sh-elf-nm'
sym = {}
for line in subprocess.run([nm, elf], capture_output=True, text=True, check=True).stdout.split('\n'):
    p = line.split()
    if len(p) == 3:
        sym[p[2]] = int(p[0], 16)
data = open(elf, 'rb').read()
image = {}
off, size, count = struct.unpack_from('<I', data, 28)[0], *struct.unpack_from('<HH', data, 42)
base, ram = 0x8c000000, bytearray(16 << 20)
for i in range(count):
    kind, at, va, _, fs = struct.unpack_from('<IIIII', data, off + i * size)
    if kind == 1 and base <= va < base + len(ram):
        ram[va - base:va - base + fs] = data[at:at + fs]
CTX, STACK = 0x8cf00000, 0x8cf80000
TABLE, HDL = sym['_dc_net_guard_table'], sym['_irq_handle_exception']
MASK = 0xffffffff
BL, RB = 1 << 28, 1 << 29


class Cpu:
    def __init__(s):
        s.ram = bytearray(ram)
        s.r = [0] * 16
        s.bank = [0] * 8           # the other R0-R7
        s.c = dict(sr=0x40000000, ssr=0, spc=0, sgr=0, dbr=0, gbr=0, vbr=TABLE, pr=0, mach=0, macl=0, fpul=0)
        s.f = [[0] * 16, [0] * 16]
        s.fpscr = 0x40001
        s.pc = 0
        s.jumped = True

    def set_sr(s, v):
        if (v ^ s.c['sr']) & RB:
            s.r[:8], s.bank = s.bank, s.r[:8]
        s.c['sr'] = v

    def rd(s, a):
        assert a % 4 == 0 and base <= a < base + len(ram), 'read %x at %x' % (a, s.pc)
        return struct.unpack_from('<I', s.ram, a - base)[0]

    def wr(s, a, v):
        assert a % 4 == 0 and base <= a < base + len(ram), 'write %x at %x' % (a, s.pc)
        struct.pack_into('<I', s.ram, a - base, v & MASK)

    def accept(s, code=0x3a0):
        c = s.c
        c['ssr'], c['spc'], c['sgr'] = c['sr'], s.pc, s.r[15]
        s.set_sr(c['sr'] | BL | RB | 0x40000000)
        s.pc = c['vbr'] + 0x600
        s.jumped = False

    def step(s):
        op = struct.unpack_from('<H', s.ram, s.pc - base)[0]
        nxt, slot = s.pc + 2, None
        r, c = s.r, s.c
        n, m, lo, imm = op >> 8 & 15, op >> 4 & 15, op & 15, op & 255
        si = imm - 256 if imm > 127 else imm
        h = op >> 12
        T = c['sr'] & 1
        s.jumped = False

        def t(v):
            s.c['sr'] = s.c['sr'] & ~1 | (1 if v else 0)
        if op == 9: pass
        elif h == 13: r[n] = s.rd((s.pc & ~3) + 4 + imm * 4)
        elif h == 14: r[n] = si & MASK
        elif h == 7: r[n] = r[n] + si & MASK
        elif h == 1: s.wr(r[n] + lo * 4 & MASK, r[m])
        elif h == 5: r[n] = s.rd(r[m] + lo * 4 & MASK)
        elif h == 2 and lo == 2: s.wr(r[n], r[m])
        elif h == 2 and lo == 6: v = r[m]; r[n] = r[n] - 4 & MASK; s.wr(r[n], v)
        elif h == 2 and lo == 9: r[n] &= r[m]
        elif h == 2 and lo == 11: r[n] |= r[m]
        elif h == 2 and lo == 8: t(r[n] & r[m] == 0)
        elif h == 3 and lo == 0: t(r[n] == r[m])
        elif h == 3 and lo == 8: r[n] = r[n] - r[m] & MASK
        elif h == 3 and lo == 12: r[n] = r[n] + r[m] & MASK
        elif h == 6 and lo == 2: r[n] = s.rd(r[m])
        elif h == 6 and lo == 3: r[n] = r[m]
        elif h == 6 and lo == 6: v = s.rd(r[m]); r[m] = r[m] + 4 & MASK; r[n] = v
        elif op >> 8 == 0xc9: r[0] &= imm
        elif op >> 8 == 0x88: t(r[0] == si & MASK)
        elif op >> 8 == 0x89: nxt = s.pc + 4 + si * 2 if T else nxt; s.jumped = True
        elif op >> 8 == 0x8b: nxt = s.pc + 4 + si * 2 if not T else nxt; s.jumped = True
        elif op >> 8 == 0x8f: slot = s.pc + 4 + si * 2 if not T else s.pc + 4
        elif h == 10: d = op & 4095; slot = s.pc + 4 + (d - 4096 if d > 2047 else d) * 2
        elif h == 0 and lo == 2 and m < 8: r[n] = c[['sr', 'gbr', 'vbr', 'ssr', 'spc'][m]]
        elif h == 0 and op & 255 == 0x3a: r[n] = c['sgr']
        elif h == 0 and op & 255 == 0xfa: r[n] = c['dbr']
        elif h == 0 and op & 255 == 0xc3: s.wr(r[n], r[0])
        elif op == 0x2b: slot = 'rte'
        elif op == 0x0b: slot = c['pr']
        elif h == 4 and op & 255 == 0x2b: slot = r[n]
        elif h == 4 and op & 255 == 0x0b: slot = r[n]; c['pr'] = s.pc + 4
        elif h == 4 and op & 255 == 0x10: r[n] = r[n] - 1 & MASK; t(r[n] == 0)
        elif h == 4 and op & 255 == 0x00: t(r[n] >> 31); r[n] = r[n] << 1 & MASK
        elif h == 4 and op & 255 == 0x01: t(r[n] & 1); r[n] >>= 1
        elif h == 4 and op & 255 in (0x08, 0x18, 0x28): r[n] = r[n] << {0: 2, 1: 8, 2: 16}[m] & MASK
        elif h == 4 and op & 255 in (0x09, 0x19, 0x29): r[n] >>= {0: 2, 1: 8, 2: 16}[m]
        elif h == 4 and lo == 14 and m < 8:
            if m == 0: s.set_sr(r[n]); s.jumped = True
            else: c[['sr', 'gbr', 'vbr', 'ssr', 'spc'][m]] = r[n]
        elif h == 4 and op & 255 == 0xfa: c['dbr'] = r[n]
        elif h == 4 and lo == 3 and m >= 8: r[n] = r[n] - 4 & MASK; s.wr(r[n], s.bank[m - 8])
        elif h == 4 and lo == 7 and m >= 8: s.bank[m - 8] = s.rd(r[n]); r[n] += 4
        elif h == 4 and op & 255 == 0x32: r[n] = r[n] - 4 & MASK; s.wr(r[n], c['sgr'])
        elif h == 4 and lo == 3: r[n] = r[n] - 4 & MASK; s.wr(r[n], c[['sr', 'gbr', 'vbr', 'ssr', 'spc'][m]])
        elif h == 4 and lo == 7: v = s.rd(r[n]); r[n] += 4; c[['sr', 'gbr', 'vbr', 'ssr', 'spc'][m]] = v
        elif h == 4 and lo == 2: r[n] = r[n] - 4 & MASK; s.wr(r[n], s.fpscr if m == 6 else c[{0: 'mach', 1: 'macl', 2: 'pr', 5: 'fpul'}[m]])
        elif h == 4 and lo == 6:
            v = s.rd(r[n]); r[n] += 4
            if m == 6: s.fpscr = v
            else: c[{0: 'mach', 1: 'macl', 2: 'pr', 5: 'fpul'}[m]] = v
        elif h == 4 and op & 255 == 0x6a: s.fpscr = r[n]
        elif op == 0xfbfd: s.fpscr ^= 1 << 21
        elif op == 0xf3fd: s.fpscr ^= 1 << 20
        elif h == 15 and lo in (9, 11):
            assert s.fpscr >> 20 & 1, 'fmov of 32 bits at %x' % s.pc
            f = s.f[s.fpscr >> 21 & 1]
            if lo == 11:
                assert not m & 1
                r[n] -= 8; s.wr(r[n], f[m]); s.wr(r[n] + 4, f[m + 1])
            else:
                assert not n & 1
                f[n], f[n + 1] = s.rd(r[m]), s.rd(r[m] + 4); r[m] += 8
        else:
            raise AssertionError('unknown %04x at %x' % (op, s.pc))
        if slot is not None:
            at = s.pc
            s.pc += 2
            s.step()
            if slot == 'rte':
                s.set_sr(c['ssr']); slot = c['spc']
            nxt = slot
            s.jumped = True
        s.pc = nxt

    def state(s):
        return (s.r[:], [x for x in s.bank] if not s.c['sr'] & RB else s.r[:8], {k: s.c[k] for k in ('sr', 'gbr', 'pr', 'mach', 'macl', 'fpul')},
                [f[:] for f in s.f], s.fpscr, s.pc)


rng = random.Random(1)


def thread(sr, pc=0x8c001000):
    s = Cpu()
    s.r = [rng.getrandbits(32) for _ in range(16)]
    s.r[15] = STACK
    s.bank = [rng.getrandbits(32) for _ in range(8)]
    for k in ('gbr', 'pr', 'mach', 'macl', 'fpul'):
        s.c[k] = rng.getrandbits(32) & ~3
    s.f = [[rng.getrandbits(32) for _ in range(16)] for _ in range(2)]
    s.c['sr'] = sr
    s.pc = pc
    s.wr(sym['_irq_srt_addr'], CTX)
    return s


def view(s):
    # the registers of the thread; bank 1 is nobody's outside an interrupt
    v = s.state()
    return v[0], v[2], v[3], v[4], v[5]


def allowed(s):
    mine = TABLE + 0x600 <= s.pc < TABLE + 0x800
    return s.jumped if mine else s.pc != sym['_irq_vma_table'] + 0x600 or s.jumped


def run(one, two=None, every=False):
    """One true interrupt; a false one at step `one`, and another `two` steps after."""
    s = thread(0x40000001)
    want, calls = view(s), 0
    s.accept()
    n, since = 0, None
    while s.pc != 0x8c001000:
        if n == one:
            if not allowed(s): return None
            s.accept(); since = 0
        elif since is not None and two is not None and since == two:
            if not allowed(s): return None
            s.accept()
        if s.pc == HDL:
            calls += 1
            assert s.r[4] == 3, 'the code of the exception is %d' % s.r[4]
            assert s.fpscr >> 19 & 3 == 0, 'fpscr %x in the handler' % s.fpscr
            for k in range(8): s.r[k] = rng.getrandbits(32)
            s.pc = s.c['pr']
        else:
            s.step()
        n += 1
        if since is not None: since += 1
        assert n < 4000, 'it does not end'
    assert calls == 1, '%d calls' % calls
    assert view(s) == want, 'another state'
    assert s.rd(sym['_dc_net_guard_back']) + s.rd(sym['_dc_net_guard_nested']) == (one is not None) + (two is not None and since is not None and since > two)
    return n


def off(two=None):
    """A false one over a thread with the interrupts off, and another over it."""
    s = thread(0x400000f0)
    want, bank, n = view(s), None, 0
    s.accept()
    while s.pc != 0x8c001000:
        if two is not None and n == two:
            if not allowed(s): return None
            s.accept()
        s.step(); n += 1
        assert n < 2000
    assert view(s) == want, 'another state'
    return n


for name, at in sym.items():
    if TABLE <= at < TABLE + 0x800 and 'guard' not in name:
        sys.exit('net guard: FAILED, %s is inside what the guard takes for its own' % name)
# two with nothing in between: the program is lost, and the guard must know
s = thread(0x40000001)
s.accept(); s.accept()
for _ in range(100):
    if s.pc == sym['_dc_net_guard_lost']: break
    s.step()
else:
    sys.exit('net guard: FAILED, a program that is lost goes on')
s = thread(0x40000001, TABLE + 0x800) # what comes right after the guard is not its own
s.accept()
for _ in range(200):
    if s.pc == sym['_irq_vma_table'] + 0x600: break
    s.step()
else:
    sys.exit('net guard: FAILED, one that is true does not reach KOS')
total = run(None)
done = bad = 0
seen = set()
for one in range(total):
    twos = [None] + list(range(1, 90))
    for two in twos:
        try:
            if run(one, two) is not None: done += 1
        except (AssertionError, struct.error) as e:
            bad += 1
            if (one, str(e)) not in seen and len(seen) < 12:
                seen.add((one, str(e))); print('net guard: step', one, 'and', two, ':', e)
for two in [None] + list(range(90)):
    if off(two) is not None: done += 1
print('net guard: %s, %d steps, %d cases, %d wrong' % ('FAILED' if bad else 'ok', total, done, bad))
sys.exit(bad != 0)
