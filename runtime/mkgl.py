#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Gather the GPU presenter, /gl/amithlon-gl, and everything it loads into
a directory that mkinitramfs.py --gl puts into the image as /gl:

  gl/amithlon-gl            the program (userspace/gl/amithlon_gl.c)
  gl/lib/                   the libraries it needs, the dynamic loader,
                            Mesa's EGL and GBM, and what those need
  gl/lib/dri/NAME_dri.so    Mesa's drivers for the chips of the image
  gl/lib/gbm/dri_gbm.so     Mesa's GBM backend
  gl/share/50_mesa.json     the EGL vendor file, naming /gl/lib/libEGL_mesa.so.0

The supervisor starts it as /gl/lib/ld-linux-x86-64.so.2 --library-path
/gl/lib /gl/amithlon-gl, with Mesa told where its parts are (presenter.h).

The libraries are taken from a Debian-style multiarch tree of x86-64
packages (libgbm-dev:amd64, libegl-dev:amd64, libgles-dev:amd64,
libdrm-dev:amd64, libegl-mesa0:amd64, mesa-libgallium:amd64), so this also
works on a non-x86 build host. Their licences are those of Mesa (MIT),
libdrm (MIT), glibc (LGPL), LLVM (Apache-2.0 with LLVM exception) and
their dependencies: the copyright files of their packages go into
gl/share/copyright/.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

# Mesa's drivers for the chips coreinit has a kernel driver for, and the
# software renderer for cards without one of their own (QEMU's).
DRI_DRIVERS = ['iris', 'crocus', 'i915', 'radeonsi', 'r600', 'nouveau', 'virtio_gpu', 'kms_swrast', 'swrast']
LOADER = 'ld-linux-x86-64.so.2'


def needed(objdump, path):
    """The sonames an ELF file asks for (DT_NEEDED)."""
    out = subprocess.run([objdump, '-p', path], check=True, capture_output=True, text=True).stdout
    return re.findall(r'^\s+NEEDED\s+(\S+)$', out, re.M)


def find(name, directories):
    for directory in directories:
        path = os.path.join(directory, name)
        if os.path.exists(path):
            return path
    sys.exit('mkgl.py: %s is not in %s (install the x86-64 packages named in mkgl.py)'
             % (name, ', '.join(directories)))


def package_of(path):
    """The Debian package that has a file, for its copyright file."""
    result = subprocess.run(['dpkg', '-S', path], capture_output=True, text=True)
    if result.returncode:
        return None
    return result.stdout.split(':', 1)[0] + (':amd64' if ':amd64' in result.stdout.split(' ', 1)[0] else '')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--binary', default=os.path.join(HERE, 'build', 'amithlon-gl'))
    p.add_argument('--libdir', action='append',
                   help='where the x86-64 libraries are (default /usr/lib/x86_64-linux-gnu, '
                        '/lib/x86_64-linux-gnu, /lib64)')
    p.add_argument('--objdump', default=os.environ.get('OBJDUMP', 'objdump'))
    p.add_argument('--drivers', default=','.join(DRI_DRIVERS), help='Mesa drivers to take')
    p.add_argument('-o', '--output', default=os.path.join(HERE, 'build', 'gl'))
    a = p.parse_args()
    libdirs = a.libdir or ['/usr/lib/x86_64-linux-gnu', '/lib/x86_64-linux-gnu', '/lib64']
    main_libdir = libdirs[0]

    if os.path.exists(a.output):
        shutil.rmtree(a.output)
    lib = os.path.join(a.output, 'lib')
    for sub in ('lib/dri', 'lib/gbm', 'share/copyright'):
        os.makedirs(os.path.join(a.output, sub))
    shutil.copy2(a.binary, os.path.join(a.output, 'amithlon-gl'))

    # What Mesa opens itself, besides what is linked.
    roots = [os.path.join(a.output, 'amithlon-gl')]
    extra = {'libEGL_mesa.so.0': find('libEGL_mesa.so.0', libdirs)}
    stub = find('dri/libdril_dri.so', [main_libdir])
    for driver in [d for d in a.drivers.split(',') if d]:
        find('dri/%s_dri.so' % driver, [main_libdir])
        shutil.copyfile(stub, os.path.join(lib, 'dri', '%s_dri.so' % driver))
    roots.append(os.path.join(lib, 'dri', 'libdril_dri.so'))
    shutil.copyfile(stub, roots[-1])
    shutil.copyfile(find('gbm/dri_gbm.so', [main_libdir]), os.path.join(lib, 'gbm', 'dri_gbm.so'))
    roots.append(os.path.join(lib, 'gbm', 'dri_gbm.so'))
    for name, path in extra.items():
        shutil.copyfile(path, os.path.join(lib, name))
        roots.append(os.path.join(lib, name))

    # Everything they need, and what that needs.
    done, todo, sources = set(), list(roots), []
    while todo:
        path = todo.pop()
        for name in needed(a.objdump, path):
            if name in done:
                continue
            done.add(name)
            source = find(name, libdirs)
            sources.append(source)
            target = os.path.join(lib, name)
            if not os.path.exists(target):
                shutil.copyfile(source, target)
            todo.append(target)
    if LOADER not in done:
        sources.append(find(LOADER, libdirs))
        shutil.copyfile(sources[-1], os.path.join(lib, LOADER))
    os.chmod(os.path.join(lib, LOADER), 0o755)

    with open(os.path.join(a.output, 'share', '50_mesa.json'), 'w') as f:
        f.write('{\n    "file_format_version" : "1.0.0",\n    "ICD" : {\n'
                '        "library_path" : "/gl/lib/libEGL_mesa.so.0"\n    }\n}\n')

    # The licences.
    packages = set()
    for source in sources + [stub, extra['libEGL_mesa.so.0']]:
        package = package_of(os.path.realpath(source)) or package_of(source)
        if package:
            packages.add(package.split(':')[0])
    for package in sorted(packages):
        copyright_file = '/usr/share/doc/%s/copyright' % package
        if os.path.exists(copyright_file):
            shutil.copyfile(copyright_file, os.path.join(a.output, 'share', 'copyright', package))

    total = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(a.output) for f in fs)
    print('mkgl.py: %s: amithlon-gl, %d libraries, %d Mesa drivers, %.1f MB, licences of %d packages'
          % (a.output, len(done) + 1, len([d for d in a.drivers.split(',') if d]), total / 1e6, len(packages)))


if __name__ == '__main__':
    main()
