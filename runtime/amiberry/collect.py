#!/usr/bin/env python3
"""Collects Amiberry, the libraries it and SDL3 load (also those opened at
run time) and Mesa into a cpio archive that goes after the initramfs, with
the launcher as /supervisor. Runs inside the build container (build.sh), so
that every library is the generic x86-64 one of the container's packages,
not the host's. Paths are kept as the container has them, so neither the
loader nor Mesa needs to be told where anything is."""
import argparse, gzip, os, re, subprocess, sys

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--mkinitramfs', required=True, help='directory with mkinitramfs.py (for its cpio writer)')
p.add_argument('--amiberry', required=True, help="Amiberry's build directory")
p.add_argument('--sdl3', required=True, help='the patched libSDL3.so.0')
p.add_argument('--launcher', required=True)
p.add_argument('--segv', required=True, help='libsegv.so')
p.add_argument('--kick', required=True, help='the Kickstart ROM')
p.add_argument('--evdev', required=True, help='evdev.ko of the stick\'s kernel')
p.add_argument('--args', required=True, help="Amiberry's options, one a line")
p.add_argument('--asound', required=True, help='asound.conf')
p.add_argument('--gdb', action='store_true', help='add gdb, which the launcher then runs Amiberry under')
p.add_argument('-o', '--output', required=True)
a = p.parse_args()
sys.path.insert(0, a.mkinitramfs)
from mkinitramfs import newc  # noqa: E402

# Loaded with dlopen by SDL3 (KMSDRM, EGL, GL, ALSA) and by glvnd and GBM.
DLOPENED = ['libasound.so.2', 'libdrm.so.2', 'libEGL.so.1', 'libgbm.so.1', 'libGLESv2.so.2',
            'libGL.so.1', 'libOpenGL.so.0', 'libEGL_mesa.so.0', 'libudev.so.1']
EXTRA = ['/usr/lib/gbm/dri_gbm.so', '/usr/share/glvnd/egl_vendor.d/50_mesa.json']
EXTRA += [os.path.join('/usr/lib', n) for n in os.listdir('/usr/lib') if n.startswith('libgallium-')]


def needed(path):
    out = subprocess.run(['ldd', path], capture_output=True, text=True).stdout
    for line in out.splitlines():
        m = re.search(r'=> (/\S+)', line) or re.match(r'\s*(/\S+)', line)
        if m:
            yield m.group(1)


def read(path):
    with open(path, 'rb') as f:
        return f.read()


files = {}            # path in the image -> path here
todo = [os.path.join(a.amiberry, 'amiberry')] + ['/usr/lib/' + n for n in DLOPENED] + EXTRA
files['/usr/bin/amiberry'] = todo[0]
if a.gdb:
    todo.append('/usr/bin/gdb')
seen = set()
while todo:
    path = todo.pop()
    if path in seen:
        continue
    seen.add(path)
    if not path.startswith(a.amiberry):
        files[path] = path
    if path.endswith('.json'):
        continue
    todo.extend(needed(path))
files['/usr/lib/libSDL3.so.0'] = a.sdl3

entries = []
dirs = set()


def add_dirs(path):
    parts = path.strip('/').split('/')[:-1]
    for i in range(1, len(parts) + 1):
        d = '/'.join(parts[:i])
        if d not in dirs:
            dirs.add(d)
            entries.append((d, 0o40755, b''))


def add(dest, data, mode=0o100644):
    add_dirs(dest)
    entries.append((dest.lstrip('/'), mode, data))


total = 0
for dest, src in sorted(files.items()):
    # The name the loader asks for may be a link to a versioned file: the
    # file is stored under the name asked for, which is all the loader needs.
    data = read(os.path.realpath(src))
    total += len(data)
    add(dest, data, 0o100755)
# Amiberry's data directory: fonts and pictures of its menu.
for top, _, names in [w for d in ('data', 'roms', 'controllers') for w in os.walk(os.path.join(a.amiberry, d))]:
    for n in names:
        src = os.path.join(top, n)
        data = read(src)
        total += len(data)
        add('/usr/share/amiberry/' + os.path.relpath(src, a.amiberry), data)
# ALSA's configuration, which libasound reads before it opens a card.
for top, _, names in [w for d in ('/usr/share/alsa', '/usr/lib/gconv', '/usr/lib/locale/C.utf8') for w in os.walk(d)]:
    for n in names:
        src = os.path.join(top, n)
        if not os.path.islink(src) and os.path.isfile(src):
            add(src, read(src))
# The names of services and protocols, which bsdsocket.library's
# getservbyname() and getprotobyname() look up here, and localhost.
for name in ('/etc/services', '/etc/protocols'):
    add(name, read(name))
add('/etc/hosts', b'127.0.0.1 localhost\n')
entries.append(('supervisor', 0o100755, read(a.launcher)))
add('/etc/asound.conf', read(a.asound))
add('/usr/share/amiberry/kick/shape.rom', read(a.kick))
add('/lib/modules/evdev.ko', read(a.evdev))
add('/usr/lib/libsegv.so', read(a.segv), 0o100755)
entries.append(('uae.args', 0o100644, read(a.args)))
if '/lib64' not in files and 'lib64' not in dirs:
    entries.append(('lib64', 0o40755, b''))
    entries.append(('lib64/ld-linux-x86-64.so.2', 0o100755, read('/usr/lib/ld-linux-x86-64.so.2')))

archive = gzip.compress(newc([e + ((0, 0),) for e in entries]), 6)
with open(a.output + '.tmp', 'wb') as f:
    f.write(archive)
os.replace(a.output + '.tmp', a.output)
print('collect: %d files, %.1f MB uncompressed, %.1f MB compressed' % (len(entries), total / 2**20,
                                                                      len(archive) / 2**20))
