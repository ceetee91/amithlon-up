#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Builds the PPC half of warpos_test (warpos_ppc.c, warpos_ppc_stack.S)
with clang and ld.lld, linked at 0, and writes it as a C header for the
68k half: the code as an array of longs, and each function's offset.

    make_code.py OUT_DIR

The code must run wherever the 68k program is loaded, so only
PC-relative branches are allowed: there must be no data sections and no
absolute relocations."""
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CLANG = os.environ.get('CLANG', 'clang')
LLD = os.environ.get('LLD', 'ld.lld')
FLAGS = ['--target=powerpc-unknown-linux-gnu', '-mcpu=604e', '-O2', '-ffreestanding', '-fno-builtin',
         '-fno-pic', '-fno-stack-protector', '-fno-jump-tables', '-Wall', '-Werror',
         '-Wno-int-to-pointer-cast', '-Wno-pointer-to-int-cast', '-Wno-int-to-void-pointer-cast']


def run(*command):
    subprocess.run(command, check=True)


def sections(path):
    """name -> (offset, address, size) of an ELF32 big-endian file"""
    data = open(path, 'rb').read()
    shoff, = struct.unpack_from('>I', data, 32)
    shentsize, shnum, shstrndx = struct.unpack_from('>HHH', data, 46)
    headers = [struct.unpack_from('>IIIIIIIIII', data, shoff + i * shentsize) for i in range(shnum)]
    names = headers[shstrndx]
    result = {}
    for h in headers:
        name = data[names[4] + h[0]:].split(b'\0', 1)[0].decode()
        result[name] = (h[1], h[3], h[4], h[5])     # type, address, offset, size
    return data, result


def symbols(data, found):
    _, _, offset, size = found['.symtab']
    _, _, stroff, _ = found['.strtab']
    result = {}
    for i in range(size // 16):
        name, value, _, info, _, _ = struct.unpack_from('>IIIBBH', data, offset + 16 * i)
        if info & 0xf == 2:     # STT_FUNC
            result[data[stroff + name:].split(b'\0', 1)[0].decode()] = value
    return result


def check_relocations(path):
    """Only PC-relative branches (R_PPC_REL24, R_PPC_REL14) in the object:
    linking at 0 would resolve anything else to a wrong address quietly."""
    data, found = sections(path)
    for name, (kind, _, offset, size) in found.items():
        if kind != 4:   # SHT_RELA
            continue
        for i in range(size // 12):
            _, info, _ = struct.unpack_from('>IIi', data, offset + 12 * i)
            if info & 0xff not in (10, 11):
                sys.exit(f'make_code.py: {path}: relocation type {info & 0xff} in {name}: '
                         'the code must be position independent')


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    c_object = os.path.join(out, 'warpos_ppc.o')
    s_object = os.path.join(out, 'warpos_ppc_stack.o')
    linked = os.path.join(out, 'warpos_ppc.elf')
    run(CLANG, *FLAGS, '-c', '-o', c_object, os.path.join(HERE, 'warpos_ppc.c'))
    run(CLANG, '--target=powerpc-unknown-linux-gnu', '-c', '-o', s_object, os.path.join(HERE, 'warpos_ppc_stack.S'))
    check_relocations(c_object)
    check_relocations(s_object)
    script = os.path.join(out, 'warpos_ppc.ld')
    with open(script, 'w') as f:
        f.write('SECTIONS { . = 0; .text : { *(.text .text.*) } .data : { *(.data* .rodata* .sdata* .bss* .sbss*) }'
                ' /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }\n')
    run(LLD, '-m', 'elf32ppc', '-static', '-e', '0', '-T', script, '-o', linked, c_object, s_object)
    data, found = sections(linked)
    for name, (kind, address, offset, size) in found.items():
        if size and name not in ('.text', '.symtab', '.strtab', '.shstrtab', '.comment') and kind != 8:
            sys.exit(f'make_code.py: section {name} ({size} bytes): the code must be all there is')
        if kind == 8 and size:
            sys.exit(f'make_code.py: section {name}: no data allowed')
    for name in ('.rela.text', '.rel.text', '.rela.dyn'):
        if name in found and found[name][3]:
            sys.exit(f'make_code.py: {name}: the code must not need relocation')
    _, address, offset, size = found['.text']
    if address:
        sys.exit('make_code.py: .text is not at 0')
    code = data[offset:offset + size]
    code += b'\0' * (-len(code) % 4)
    functions = symbols(data, found)
    with open(os.path.join(out, 'warpos_ppc_code.h'), 'w') as f:
        f.write('/* made by tests/ppc/make_code.py from warpos_ppc.c: do not edit */\n')
        for name, value in sorted(functions.items(), key=lambda x: x[1]):
            f.write(f'#define PPC_{name} 0x{value:x}\n')
        f.write('static const unsigned long ppc_code[] __attribute__((aligned(4))) = {\n')
        words = struct.unpack(f'>{len(code) // 4}I', code)
        for i in range(0, len(words), 6):
            f.write('    ' + ' '.join(f'0x{w:08x},' for w in words[i:i + 6]) + '\n')
        f.write('};\n')
    print(f'make_code.py: {len(code)} bytes of PPC code, {len(functions)} functions')


if __name__ == '__main__':
    main()
