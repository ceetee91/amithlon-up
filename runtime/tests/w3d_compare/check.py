#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""check.py ORIGINAL KNOWN OURS: our results against the original's.

Each line is "name: result". KNOWN has the lines where ours differs on
purpose, with our result, under comments that say why; another result there
is a failure too, and so is a line that no longer differs.
"""
import sys


def results(path):
    table = {}
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        # the result has no ": " in it; a name may
        name, separator, result = line.rpartition(': ')
        if not separator or name in table:
            sys.exit(f'{path}: a bad or repeated line: {line}')
        table[name] = result
    return table


def main():
    original, known, ours = (results(path) for path in sys.argv[1:4])
    failures = []
    for name in [*original, *(n for n in ours if n not in original)]:
        expected = known.get(name, original.get(name))
        got = ours.get(name)
        if got != expected:
            failures.append(f'FAIL {name}\n     original: {original.get(name)}\n'
                            + (f'     known:    {known[name]}\n' if name in known else '') + f'     ours:     {got}')
        elif name in known and got == original.get(name):
            failures.append(f'FAIL {name}\n     as the original now: take it out of the known differences')
    failures += [f'FAIL {name}\n     a known difference of no case' for name in known if name not in original]
    print('\n'.join(failures + [f'w3d_compare: {len(original)} cases, {len(known)} known differences, '
                                f'{len(failures)} failures']))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
