"""Image files only: the check that every script here makes before it opens
a disk, a CD or an output for a virtual machine or a build.

No script of this project reads, writes or hands to QEMU a real device: not
a disk, a stick or a CD-ROM drive, on any host. A path that turns out to be
one, also through a link, stops the script. There is no option to switch
this off. Whoever wants an image on a real stick or disk copies it there
by hand (docs/REAL_HARDWARE.md, section 3).
"""
import os
import re
import stat
import sys

# QEMU's ways to a device of the host. Matched anywhere in an argument.
HOST_DEVICE = re.compile(
    r'\b(host_device|host_cdrom|usb-host|vfio(-\w+)*|scsi-block|scsi-generic|vhost-(scsi|user)[\w-]*|'
    r'ivshmem[\w-]*|virtio-9p[\w-]*|virtfs|pci-assign|nvme://|iscsi://|nbd:|nbd\+?\w*://|ssh://)', re.I)
# Host devices that are not storage and that running a machine needs.
HARMLESS = ('/dev/kvm', '/dev/null', '/dev/urandom')


def problem(path):
    """Why this path must not be opened as a disk or an image, or None."""
    real = os.path.realpath(path)
    for name in (os.path.abspath(path), real):
        if name == '/dev' or name.startswith('/dev/'):
            return '%s is under /dev' % name
    try:
        mode = os.stat(real).st_mode
    except FileNotFoundError:
        return None
    if stat.S_ISREG(mode):
        return None
    return '%s is a %s, not a file' % (real, 'block device' if stat.S_ISBLK(mode) else
                                       'character device' if stat.S_ISCHR(mode) else
                                       'directory' if stat.S_ISDIR(mode) else 'special file')


def image(path):
    """Returns the path if it is an ordinary file, or nothing yet; ends the
    program otherwise."""
    why = problem(path)
    if why:
        sys.exit('refused: %s. This project only works on image files' % why)
    return path


def qemu(arguments):
    """Returns QEMU's arguments if none of them reaches a device of the
    host; ends the program otherwise."""
    for argument in arguments:
        found = HOST_DEVICE.search(argument)
        if found:
            sys.exit('refused: QEMU argument "%s" (%s) reaches a device of this computer' % (argument, found.group(0)))
        # Paths stand alone, or behind a = or : in a list of options (a
        # comma in a file name is written twice).
        for part in re.split(r'(?<!,),(?!,)', argument):
            for path in {part, part.split('=', 1)[-1], part.split(':', 1)[-1], part.split('=', 1)[-1].split(':', 1)[-1]}:
                path = path.replace(',,', ',')
                if path.startswith('/dev/') and path in HARMLESS:
                    continue
                if os.path.isabs(path) or os.path.exists(path):
                    real = os.path.realpath(path)
                    if real.startswith('/dev/') or (os.path.exists(real) and
                                                    stat.S_IFMT(os.stat(real).st_mode) in (stat.S_IFBLK, stat.S_IFCHR)):
                        sys.exit('refused: QEMU argument "%s" names the device %s' % (argument, real))
    return arguments
