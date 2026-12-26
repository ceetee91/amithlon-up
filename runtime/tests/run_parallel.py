#!/usr/bin/env python3
"""Runs many tests/amiga_run.py jobs at the same time, each its own machine.

A job file has one job per line:

    NAME [FILE ...] : COMMAND ; COMMAND ...

FILEs are copied to SYS:Test (PATH or PATH:NAME as amiga_run.py takes them),
after the --file list that every job gets. A job ends when its commands are
done (rundone), or at --seconds when one of them hangs. Lines starting with #
are comments. Each job's results are in OUT/NAME; a summary is printed.

    tests/run_parallel.py --jobs 4 --seconds 300 --out build/many \\
        --file build/ppc/powerpc.library:LIBS/powerpc.library \\
        --file build/ppc/powerpc.elf:LIBS/powerpc.elf \\
        jobs.txt -- --accel tcg --memory 1536
"""
import argparse
import concurrent.futures
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def parse(path):
    jobs = []
    for line in open(path):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        head, _, commands = line.partition(' : ')
        words = head.split()
        jobs.append((words[0], words[1:], [c.strip() for c in commands.split(';') if c.strip()]))
    return jobs


def run(job, a):
    name, files, commands = job
    out = os.path.join(a.out, name)
    argv = [sys.executable, os.path.join(HERE, 'amiga_run.py'), '--out', out, '--seconds', str(a.seconds),
            '--done', a.done]
    for f in a.file + files:
        argv += ['--file', f]
    for c in commands:
        argv += ['--run', c]
    argv += ['--'] + a.boot
    start = time.time()
    with open(out + '.log', 'w') as log:
        subprocess.run(argv, stdout=log, stderr=subprocess.STDOUT)
    took = time.time() - start
    text = open(out + '.log', 'rb').read().decode('latin-1')
    if 'amiga_run: end' in text:
        verdict = 'done'
    elif '(not there' in text:
        verdict = 'no output'
    else:
        last = [l for l in text.splitlines() if l.startswith('amiga_run: ') and not l.startswith('amiga_run: /')]
        verdict = 'stuck in: ' + (last[-1][11:] if last else '?')
    serial = os.path.join(out, 'serial.log')
    if os.path.exists(serial):
        s = open(serial, 'rb').read().decode('latin-1')
        if 'signal 11' in s or 'SIGSEGV' in s:
            verdict += ', emulator signal 11'
    return name, verdict, took


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('jobs_file')
    p.add_argument('--out', required=True)
    p.add_argument('--jobs', type=int, default=4, help='machines at the same time (default 4)')
    p.add_argument('--seconds', type=int, default=300, help='the longest one job may run (default 300)')
    p.add_argument('--file', action='append', default=[], help='for every job')
    p.add_argument('--done', default=os.path.join(HERE, '..', 'build', 'ppc', 'rundone'))
    p.add_argument('boot', nargs='*', help='options for boot.py, after --')
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    jobs = parse(a.jobs_file)
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for name, verdict, took in pool.map(lambda j: run(j, a), jobs):
            print('%-24s %5.0f s  %s' % (name, took, verdict), flush=True)


if __name__ == '__main__':
    main()
