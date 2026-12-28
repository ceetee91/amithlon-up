#!/usr/bin/env python3
"""Runs Amiga programs under ppc_host, many at the same time.

A job file has one job per line, as tests/run_parallel.py takes them:

    NAME [FILE ...] : COMMAND ; COMMAND ...

where a FILE is a host path, PATH:TARGET to put it at SYS:TARGET, or
ENV:NAME=VALUE for an environment variable, or SECONDS=N for a job that
needs longer than --seconds (AFlopsWOS takes about 250 s on the
interpreter).

Every job gets its own SYS: (OUT/NAME/sys: LIBS with powerpc.library and
ppc.library, the job's FILEs and those of --file) and RAM:, and runs its
commands one after the other, each a ppc_host of its own with --timeout.
A command is a program and its arguments; "<FILE" and ">FILE" as the last
words give the console's input and output (Amiga names, as SYS:x or RAM:x).

    tests/ppc_host/run_jobs.py --out build/host-jobs tests/ppc_host/jobs_aminet.txt
"""
import argparse
import concurrent.futures
import os
import shlex
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
RUNTIME = os.path.normpath(os.path.join(HERE, '..', '..'))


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


def host_path(name, sys_dir, ram_dir):
    upper = name.upper()
    if upper.startswith('RAM:'):
        return os.path.join(ram_dir, name[4:])
    if upper.startswith('SYS:'):
        return os.path.join(sys_dir, name[4:])
    return os.path.join(sys_dir, name)


def run(job, a):
    name, files, commands = job
    out = os.path.join(a.out, name)
    shutil.rmtree(out, ignore_errors=True)
    sys_dir, ram_dir = os.path.join(out, 'sys'), os.path.join(out, 'ram')
    os.makedirs(os.path.join(sys_dir, 'LIBS'))
    os.makedirs(ram_dir)
    for lib in ('powerpc.library', 'ppc.library', 'Warp3DPPC.library'):
        source = os.path.join(a.ppc, lib)
        if os.path.exists(source):
            shutil.copy(source, os.path.join(sys_dir, 'LIBS', lib))
    os.makedirs(os.path.join(ram_dir, 'ENV'))
    seconds = a.seconds
    for f in a.file + files:
        if f.startswith('SECONDS='):        # SECONDS=N, this job's limit
            seconds = max(seconds, int(f[8:]))
            continue
        if f.startswith('ENV:'):            # ENV:NAME=VALUE, a variable
            variable, _, value = f[4:].partition('=')
            open(os.path.join(ram_dir, 'ENV', variable), 'w').write(value)
            continue
        path, _, target = f.partition(':')
        target = os.path.join(sys_dir, target or os.path.basename(path))
        os.makedirs(os.path.dirname(target), exist_ok=True)
        if os.path.isdir(path):
            shutil.copytree(path, target)
        else:
            shutil.copy(path, target)
    log = open(os.path.join(out, 'log.txt'), 'w')
    verdicts, start = [], time.time()
    for n, command in enumerate(commands):
        words = shlex.split(command)
        argv = [a.host, '--root', sys_dir, '--ram', ram_dir, '--timeout', str(seconds)] + a.host_option
        while words and words[-1][0] in '<>':
            redirect = words.pop()
            argv += ['--input' if redirect[0] == '<' else '--output', host_path(redirect[1:], sys_dir, ram_dir)]
        stdout = os.path.join(out, 'out-%d.txt' % n)
        log.write('=== %s\n' % command)
        log.flush()
        t = time.time()
        with open(stdout, 'w') as so:
            try:
                # stdin: empty. A program whose Input() is not interactive may read
                # it (lha reads names from it), and run_jobs's own stdin may never
                # end (an ssh session): lha then hung in about one run of two.
                p = subprocess.run(argv + words, stdin=subprocess.DEVNULL, stdout=so, stderr=subprocess.PIPE,
                                   cwd=sys_dir, timeout=seconds + 30)
                status, err = p.returncode, p.stderr.decode('latin-1')
            except subprocess.TimeoutExpired as e:
                status, err = 124, (e.stderr or b'').decode('latin-1') + 'killed: its watchdog did not stop it\n'
        log.write(open(stdout, 'rb').read().decode('latin-1'))
        log.write('--- stderr\n' + err)
        log.write('--- status %d after %.1f s\n' % (status, time.time() - t))
        log.flush()
        if status == 124:
            verdicts.append('%s: HANGS' % words[0])
        elif status < 0:
            verdicts.append('%s: CRASH (signal %d)' % (words[0], -status))
        elif status == 70:
            verdicts.append('%s: harness stopped (%s)' % (words[0], err.strip().splitlines()[-1][:80]))
        else:
            missing = sorted(set(l.split(' is not there')[0].split('host: ')[-1]
                                 for l in err.splitlines() if 'is not there' in l))
            verdicts.append('%s: %d%s' % (words[0], status, (' missing ' + ', '.join(missing)) if missing else ''))
    log.close()
    return name, verdicts, time.time() - start


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('jobs_file')
    p.add_argument('--out', required=True)
    p.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    p.add_argument('--seconds', type=int, default=120, help='the longest one command may run (default 120)')
    p.add_argument('--file', action='append', default=[], help='for every job')
    p.add_argument('--host', default=os.path.join(RUNTIME, 'build', 'ppc_host', 'ppc_host'))
    p.add_argument('--ppc', default=os.path.join(RUNTIME, 'build', 'ppc'), help='where the 68k libraries are')
    p.add_argument('--host-option', action='append', default=[], help='for ppc_host, as --host-option=--nojit')
    a = p.parse_args()
    a.out = os.path.abspath(a.out)
    a.host = os.path.abspath(a.host)
    os.makedirs(a.out, exist_ok=True)
    jobs = parse(a.jobs_file)
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for name, verdicts, took in pool.map(lambda j: run(j, a), jobs):
            print('%-20s %6.1f s  %s' % (name, took, '; '.join(verdicts)), flush=True)


if __name__ == '__main__':
    main()
