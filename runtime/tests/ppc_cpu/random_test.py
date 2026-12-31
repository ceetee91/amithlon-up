#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Random PowerPC instructions, for comparing our CPU with qemu-powerpc.

    random_test.py generate SEED COUNT out.S out.list
    random_test.py compare out.list reference.bin ours.bin

Each case loads r3-r12, CR, XER and f1-f8 from a record of random values
(FPSCR cleared), runs one random instruction, and stores the registers and
FPSCR; the program writes all of it to stdout at the end.
"""
import random
import struct
import sys

GPRS = list(range(3, 13))
IN_SIZE = 4 * 10 + 8 + 8 * 8
OUT_SIZE = 4 * 10 + 8 + 8 * 8 + 8

INTERESTING = [0.0, -0.0, 1.0, -1.0, 0.5, 3.0, -7.25, 1e300, -1e300, 1e-310, -1e-310, 2.5e-320,
               float('inf'), float('-inf'), 3.141592653589793, 2147483647.5, -2147483648.75,
               1.0e10, 4294967296.0, 65536.25, 1.401298464324817e-45, 3.4028234663852886e38,
               3.5e38, 1.1754943508222875e-38, 0.1, 1 / 3]
QNAN = 0x7ff8000000001234
SNAN = 0x7ff0000000005678
NQNAN = 0xfff8000000000042


def fbits(rng):
    k = rng.random()
    if k < 0.05:
        return QNAN
    if k < 0.08:
        return SNAN
    if k < 0.1:
        return NQNAN
    if k < 0.55:
        v = rng.choice(INTERESTING)
    elif k < 0.75:
        v = float(rng.randint(-100000, 100000)) / rng.choice([1, 2, 3, 7, 1024])
    else:
        v = rng.uniform(-1e6, 1e6) * 10 ** rng.randint(-40, 40)
    return struct.unpack('>Q', struct.pack('>d', v))[0]


def gvalue(rng):
    k = rng.random()
    if k < 0.15:
        return rng.choice([0, 1, 0xffffffff, 0x80000000, 0x7fffffff, 0xfffffffe, 0x8000, 0xffff, 0x10000])
    if k < 0.3:
        return rng.randint(0, 255)
    return rng.getrandbits(32)


def r(rng):
    return rng.choice(GPRS)


def instruction(rng):
    d, a, b = r(rng), r(rng), r(rng)
    dot = rng.choice(['', '.'])
    o = rng.choice(['', 'o'])
    kind = rng.random()
    if kind < 0.3:
        op = rng.choice(['add', 'addc', 'adde', 'subf', 'subfc', 'subfe', 'mullw'])
        return f'{op}{o}{dot} {d},{a},{b}'
    if kind < 0.36:
        op = rng.choice(['addme', 'addze', 'subfme', 'subfze', 'neg'])
        return f'{op}{o}{dot} {d},{a}'
    if kind < 0.40:
        op = rng.choice(['mulhw', 'mulhwu'])
        return f'{op}{dot} {d},{a},{b}'
    if kind < 0.44:
        op = rng.choice(['divw', 'divwu'])
        return f'{op}{o}{dot} {d},{a},12'
    if kind < 0.54:
        op = rng.choice(['and', 'andc', 'or', 'orc', 'xor', 'nand', 'nor', 'eqv', 'slw', 'srw', 'sraw'])
        return f'{op}{dot} {a},{d},{b}'
    if kind < 0.58:
        op = rng.choice(['extsb', 'extsh', 'cntlzw'])
        return f'{op}{dot} {a},{d}'
    if kind < 0.66:
        sh, mb, me = rng.randrange(32), rng.randrange(32), rng.randrange(32)
        op = rng.choice(['rlwinm', 'rlwimi', 'rlwnm', 'srawi'])
        if op == 'rlwnm':
            return f'rlwnm{dot} {a},{d},{b},{mb},{me}'
        if op == 'srawi':
            return f'srawi{dot} {a},{d},{sh}'
        return f'{op}{dot} {a},{d},{sh},{mb},{me}'
    if kind < 0.74:
        op = rng.choice(['addi', 'addis', 'addic', 'addic.', 'subfic', 'mulli'])
        imm = rng.randint(-32768, 32767)
        if op in ('addi', 'addis') and rng.random() < 0.2:
            return f'{op} {d},0,{imm}'
        return f'{op} {d},{a},{imm}'
    if kind < 0.78:
        op = rng.choice(['andi.', 'andis.', 'ori', 'oris', 'xori', 'xoris'])
        return f'{op} {a},{d},{rng.randrange(65536)}'
    if kind < 0.83:
        crf = rng.randrange(8)
        op = rng.choice(['cmpw', 'cmplw', 'cmpwi', 'cmplwi'])
        if op == 'cmpwi':
            return f'cmpwi {crf},{a},{rng.randint(-32768, 32767)}'
        if op == 'cmplwi':
            return f'cmplwi {crf},{a},{rng.randrange(65536)}'
        return f'{op} {crf},{a},{b}'
    if kind < 0.87:
        op = rng.choice(['crand', 'cror', 'crxor', 'crnand', 'crnor', 'creqv', 'crandc', 'crorc'])
        bits = [rng.randrange(32) for _ in range(3)]
        if rng.random() < 0.3:      # crxor x,x,x, creqv x,x,x, cror x,x,x: clear, set, nothing
            bits = [bits[0]] * 3
        return '%s %d,%d,%d' % (op, *bits)
    if kind < 0.89:
        op = rng.choice(['mcrf', 'mtcrf', 'mcrxr', 'cache'])
        if op == 'cache':           # hints: any address will do
            return f'{rng.choice(["dcbt", "dcbtst"])} {a},{b}'
        if op == 'mcrf':
            return f'mcrf {rng.randrange(8)},{rng.randrange(8)}'
        if op == 'mcrxr':
            return f'mcrxr {rng.randrange(8)}'
        return f'mtcrf {rng.randrange(256)},{d}'
    fd, fa, fb, fc = (rng.randint(1, 8) for _ in range(4))
    if kind < 0.95:
        op = rng.choice(['fadd', 'fsub', 'fdiv', 'fadds', 'fsubs', 'fdivs'])
        return f'{op}{dot} {fd},{fa},{fb}'
    if kind < 0.97:
        op = rng.choice(['fmul', 'fmuls'])
        return f'{op}{dot} {fd},{fa},{fc}'
    if kind < 0.98:
        op = rng.choice(['fmadd', 'fmsub', 'fnmadd', 'fnmsub', 'fmadds', 'fmsubs', 'fnmadds', 'fnmsubs', 'fsel'])
        return f'{op}{dot} {fd},{fa},{fc},{fb}'
    if kind < 0.996:
        op = rng.choice(['fabs', 'fneg', 'fnabs', 'fmr', 'frsp', 'fctiw', 'fctiwz'])
        return f'{op}{dot} {fd},{fb}'
    op = rng.choice(['fcmpu', 'fcmpo'])
    return f'{op} {rng.randrange(8)},{fa},{fb}'


def generate(seed, count, asm_path, list_path):
    rng = random.Random(seed)
    lines = ['\t.data', '\t.balign 8', 'inputs:']
    cases = []
    for _ in range(count):
        g = [gvalue(rng) for _ in GPRS]
        g[GPRS.index(12)] = rng.choice([rng.randint(1, 0x7ffffffe), rng.randint(2, 1000),
                                        rng.randint(0x80000001, 0xfffffffe)])
        cr = rng.getrandbits(32)
        xer = rng.choice([0, 0x20000000, 0x80000000, 0xe0000000, 0x40000000]) | rng.randrange(128)
        f = [fbits(rng) for _ in range(8)]
        lines.append('\t.long ' + ','.join(f'0x{v:08x}' for v in g + [cr, xer]))
        lines.append('\t.quad ' + ','.join(f'0x{v:016x}' for v in f))
        cases.append(instruction(rng))
    lines += ['\t.balign 8', 'zero:', '\t.quad 0', 'outputs:', f'\t.space {OUT_SIZE * count}', 'saved_lr:',
              '\t.long 0', '\t.text', '\t.globl main', 'main:', '\tmflr 0', '\tlis 31,saved_lr@ha',
              '\tstw 0,saved_lr@l(31)', '\tlis 31,inputs@ha', '\taddi 31,31,inputs@l', '\tlis 30,outputs@ha',
              '\taddi 30,30,outputs@l', '\tlis 29,zero@ha', '\taddi 29,29,zero@l']
    for case in cases:
        for n, reg in enumerate(GPRS):
            lines.append(f'\tlwz {reg},{4 * n}(31)')
        lines += ['\tlwz 0,40(31)', '\tmtcr 0', '\tlwz 0,44(31)', '\tmtxer 0']
        lines += [f'\tlfd {n + 1},{48 + 8 * n}(31)' for n in range(8)]
        lines += ['\tlfd 0,0(29)', '\tmtfsf 255,0']
        if case.startswith('mcrxr'):
            lines.append('\t.long 0x%08x' % (0x7c000400 | int(case.split()[1]) << 23))
        else:
            lines.append('\t' + case)
        lines += [f'\tstw {reg},{4 * n}(30)' for n, reg in enumerate(GPRS)]
        lines += ['\tmfcr 0', '\tstw 0,40(30)', '\tmfxer 0', '\tstw 0,44(30)']
        lines += [f'\tstfd {n + 1},{48 + 8 * n}(30)' for n in range(8)]
        lines += ['\tmffs 0', '\tstfd 0,112(30)', f'\taddi 31,31,{IN_SIZE}', f'\taddi 30,30,{OUT_SIZE}']
    lines += ['\tli 0,4', '\tli 3,1', '\tlis 4,outputs@ha', '\taddi 4,4,outputs@l', f'\tlis 5,{(OUT_SIZE * count) >> 16}',
              f'\tori 5,5,{(OUT_SIZE * count) & 0xffff}', '\tsc', '\tlis 31,saved_lr@ha', '\tlwz 0,saved_lr@l(31)',
              '\tmtlr 0', '\tli 3,0', '\tblr', '']
    with open(asm_path, 'w') as fh:
        fh.write('\n'.join(lines))
    with open(list_path, 'w') as fh:
        fh.write('\n'.join(cases) + '\n')


def single_class_only(case, x, y):
    """qemu classifies single precision results (FPRF) as doubles; the
    architecture, and we, as singles. Only the C bit of FPRF differs then,
    for a result in the single denormal range."""
    op = case.split()[0].rstrip('.')
    if not (op.endswith('s') or op == 'frsp') or x[:112] != y[:112]:
        return False
    u, v = struct.unpack('>Q', x[112:])[0], struct.unpack('>Q', y[112:])[0]
    return (u ^ v) == 0x10000 and ((v >> 12) & 0x1f) in (0x18, 0x14)


def compare(list_path, reference, ours, show=25):
    cases = open(list_path).read().split('\n')[:-1]
    a, b = open(reference, 'rb').read(), open(ours, 'rb').read()
    if len(a) != len(b) or len(a) != OUT_SIZE * len(cases):
        print(f'sizes differ: reference {len(a)}, ours {len(b)}, expected {OUT_SIZE * len(cases)}')
    names = [f'r{x}' for x in GPRS] + ['cr', 'xer']
    bad = 0
    by_op = {}
    for n, case in enumerate(cases):
        x, y = a[n * OUT_SIZE:(n + 1) * OUT_SIZE], b[n * OUT_SIZE:(n + 1) * OUT_SIZE]
        if x == y or single_class_only(case, x, y):
            continue
        bad += 1
        op = case.split()[0]
        by_op[op] = by_op.get(op, 0) + 1
        if bad <= show:
            diffs = []
            for i, name in enumerate(names):
                u, v = struct.unpack('>I', x[4 * i:4 * i + 4])[0], struct.unpack('>I', y[4 * i:4 * i + 4])[0]
                if u != v:
                    diffs.append(f'{name} qemu {u:08x} ours {v:08x}')
            for i in range(9):
                u = struct.unpack('>Q', x[48 + 8 * i:56 + 8 * i])[0]
                v = struct.unpack('>Q', y[48 + 8 * i:56 + 8 * i])[0]
                if u != v:
                    diffs.append(f'{"f%d" % (i + 1) if i < 8 else "fpscr"} qemu {u:016x} ours {v:016x}')
            print(f'case {n}: {case}: ' + '; '.join(diffs))
    print(f'{bad} of {len(cases)} cases differ' + (': ' + ', '.join(f'{k} {v}' for k, v in sorted(by_op.items()))
                                                   if by_op else ''))
    return bad


if __name__ == '__main__':
    if sys.argv[1] == 'generate':
        generate(int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5])
    else:
        sys.exit(1 if compare(sys.argv[2], sys.argv[3], sys.argv[4]) else 0)
