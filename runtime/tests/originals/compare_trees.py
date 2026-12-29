# SPDX-License-Identifier: GPL-2.0-only
# Compares two unpacked trees, for run_iso_lha.sh: the names after Unicode
# normalisation (the file system may have changed it), then the contents.
# An empty directory on the left may be an empty file on the right: bsdtar
# makes a file of the "NAME/" entries that Amiga LhA keeps empty
# directories as. With --ascii, names are compared without their letters
# beyond ASCII, which 7-Zip leaves out of the LHA names it unpacks. Prints
# the differences; exits 1 if there are any.
import os
import sys
import unicodedata


ascii_only = sys.argv[1] == "--ascii"
if ascii_only:
    del sys.argv[1]


def tree(root):
    found = {}
    for top, dirs, files in os.walk(root):
        for name in dirs + files:
            path = os.path.join(top, name)
            key = unicodedata.normalize("NFC", os.path.relpath(path, root))
            if ascii_only:
                key = "".join(c for c in key if ord(c) < 128)
            found[key] = path
    return found


left, right = tree(sys.argv[1]), tree(sys.argv[2])
differences = 0
for key in sorted(set(left) | set(right)):
    a, b = left.get(key), right.get(key)
    if a is None or b is None:
        print("only in", "right" if a is None else "left", key)
        differences += 1
        continue
    if os.path.isdir(a) and os.path.isdir(b):
        continue
    if os.path.isdir(a) and not os.listdir(a) and os.path.getsize(b) == 0:
        continue
    if os.path.isdir(a) or os.path.isdir(b):
        print("directory and file:", key)
        differences += 1
        continue
    with open(a, "rb") as fa, open(b, "rb") as fb:
        if fa.read() != fb.read():
            print("contents differ:", key)
            differences += 1
sys.exit(1 if differences else 0)
