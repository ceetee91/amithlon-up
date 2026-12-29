#!/usr/bin/env python3
"""Fetch pfs3aio, the PFS3 file system for the Amiga, into extra/pfs3aio.

    python3 getpfs3.py                      # from Aminet
    python3 getpfs3.py --archive pfs3aio.lha

pfs3aio (Toni Wilen; from Michiel Pelt's PFS3, BSD licence with four
clauses) is what mkdisk.py --fs pfs3 and the installer store on a disk. It
is not in git. Archive and program must have the checksums below. Unpacking
an .lha takes 7z, bsdtar, lha or unar, whichever is there and can.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
URL = 'https://aminet.net/disk/misc/pfs3aio.lha'
ARCHIVE = '4837919cfebd78a4ce70206e4e5acb5430ca35d958bfbdab524ac2d14febf104'
PROGRAM = '185fae785d0f6e15a1936ecb44e4cb18a21b6f701094c57edbd331e5f9a16047'     # version 3.1, 2.10.2018
OUTPUT = os.path.join(HERE, 'extra', 'pfs3aio')


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('--archive', help='pfs3aio.lha, if it is here already')
    a = p.parse_args()
    if a.archive:
        with open(a.archive, 'rb') as f:
            data = f.read()
    else:
        with urllib.request.urlopen(URL, timeout=60) as reply:
            data = reply.read(1 << 22)
    if hashlib.sha256(data).hexdigest() != ARCHIVE:
        sys.exit('this is not the pfs3aio.lha that was tried here (3.1); its checksum differs')
    with tempfile.TemporaryDirectory() as directory:
        archive, program = os.path.join(directory, 'a.lha'), os.path.join(directory, 'pfs3aio')
        with open(archive, 'wb') as f:
            f.write(data)
        for command in (['7z', 'x', '-y', 'a.lha', 'pfs3aio'], ['bsdtar', '-xf', 'a.lha', 'pfs3aio'],
                        ['lha', 'xq', 'a.lha', 'pfs3aio'], ['unar', '-q', '-D', 'a.lha', 'pfs3aio']):
            if shutil.which(command[0]):
                subprocess.run(command, cwd=directory, capture_output=True)
                if os.path.exists(program):
                    with open(program, 'rb') as f:
                        if hashlib.sha256(f.read()).hexdigest() == PROGRAM:
                            break
        else:
            sys.exit('the archive could not be unpacked: install 7z, lha or unar')
        os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
        shutil.copyfile(program, OUTPUT + '.tmp')
        os.replace(OUTPUT + '.tmp', OUTPUT)
    print(OUTPUT)


if __name__ == '__main__':
    main()
