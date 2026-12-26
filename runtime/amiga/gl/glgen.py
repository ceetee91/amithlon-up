#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generates the OpenGL glue of Amithlon's GL libraries from Khronos' gl.xml.

    glgen.py GL_XML

GL_XML is the OpenGL registry (Khronos' gl.xml, for example Mesa's
src/mapi/glapi/registry/gl.xml); it is read as data, for the function
prototypes and the sizes of their arrays. What comes out is ours, written
into this directory and userspace/gl:

  gl_functions.list        the GL functions the libraries pass on, one per line, in
                           the order of their numbers. Kept from run to run: new names
                           are added at the end, so that numbers never change.
  gl_ids.auto.h            the numbers (GLF_name)
  gl_encode.auto.c         the client's encoders (warp3d.elf, i386): each takes its
                           arguments as 64-bit values and writes an R3D_GL_CALL
  gl_encode.auto.h         their prototypes, with those of the hand-written ones
  agl_dispatch.auto.c      agl.library's entries as warp3d.elf receives them: the
                           arguments out of the registers the 68k stub saved
  agl_stubs.auto.s         the 68k stubs of agl.library's GL entries
  agl_table.auto.h         agl.library's jump table, in LVO order
  es_dispatch.auto.c       ogles2/ogles3.library's GL entries as warp3d.elf receives them: the
                           context and the arguments off the 68k stack
  es_stubs.auto.s          their 68k stubs
  es_table.auto.h          the libraries' dispatch table (ogles.order)
  mgl_call.auto.c          minigl.library's GL functions as warp3d.elf receives them: by
                           number (GLF_*), the context and the arguments off the 68k stack
  mgl_stubs.auto.s         their 68k stubs (mgl_<function>)
  mgl_table.auto.h         the stubs' prototypes and the dispatch table (minigl.order)
  ../../userspace/gl/gl_decode.auto.c
                           the renderer's side: GL's functions by eglGetProcAddress,
                           and an R3D_GL_CALL turned into the call
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
USERSPACE = os.path.join(HERE, '..', '..', 'userspace', 'gl')

# type: (C type, wire kind, bytes in memory)
TYPES = {
    'GLenum': ('GLenum', 'u32', 4), 'GLboolean': ('GLboolean', 'u8', 1), 'GLbitfield': ('GLbitfield', 'u32', 4),
    'GLbyte': ('GLbyte', 's8', 1), 'GLshort': ('GLshort', 's16', 2), 'GLint': ('GLint', 's32', 4),
    'GLsizei': ('GLsizei', 's32', 4), 'GLubyte': ('GLubyte', 'u8', 1), 'GLushort': ('GLushort', 'u16', 2),
    'GLuint': ('GLuint', 'u32', 4), 'GLfloat': ('GLfloat', 'f32', 4), 'GLclampf': ('GLclampf', 'f32', 4),
    'GLdouble': ('GLdouble', 'f64', 8), 'GLclampd': ('GLclampd', 'f64', 8), 'GLchar': ('GLchar', 's8', 1),
    'GLfixed': ('GLfixed', 's32', 4), 'GLhalf': ('GLhalf', 'u16', 2), 'GLint64': ('GLint64', 's64', 8),
    'GLuint64': ('GLuint64', 'u64', 8), 'GLsync': ('GLsync', 'sync', 4), 'GLintptr': ('GLintptr', 'sptr', 4), 'GLsizeiptr': ('GLsizeiptr', 'sptr', 4),
    'void': ('void', 'void', 1),
}

# Functions the client does by hand (gl_client.c): the generator only declares them.
HAND = {
    # client-side vertex arrays
    'glVertexPointer', 'glNormalPointer', 'glColorPointer', 'glIndexPointer', 'glTexCoordPointer',
    'glEdgeFlagPointer', 'glVertexPointerEXT', 'glNormalPointerEXT', 'glColorPointerEXT', 'glIndexPointerEXT',
    'glTexCoordPointerEXT', 'glEdgeFlagPointerEXT', 'glInterleavedArrays', 'glEnableClientState',
    'glDisableClientState', 'glArrayElement', 'glArrayElementEXT', 'glDrawArrays', 'glDrawArraysEXT',
    'glDrawElements', 'glDrawRangeElements', 'glGetPointerv', 'glGetPointervEXT', 'glClientActiveTexture',
    'glClientActiveTextureARB',
    # pixel storage: kept by the client too, for the sizes of images
    'glPixelStoref', 'glPixelStorei',
    # list numbers of several types, swapped by their type
    'glCallLists',
    # OpenGL ES: vertex attributes (client-side ones are copied at each draw),
    # the buffer bindings they depend on, shader sources (arrays of strings)
    'glVertexAttribPointer', 'glEnableVertexAttribArray', 'glDisableVertexAttribArray', 'glBindBuffer',
    'glGetVertexAttribPointerv', 'glShaderSource', 'glDrawElementsBaseVertexOES',
    # OpenGL ES 3: vertex array objects, instancing, integer attributes, the
    # other ways to draw, more arrays of strings
    'glVertexAttribIPointer', 'glVertexAttribDivisor', 'glVertexAttribDivisorEXT', 'glBindVertexArray',
    'glBindVertexArrayOES', 'glDeleteVertexArrays', 'glDeleteVertexArraysOES', 'glDrawArraysInstanced',
    'glDrawArraysInstancedEXT', 'glDrawElementsInstanced', 'glDrawElementsInstancedEXT',
    'glDrawRangeElementsBaseVertexOES', 'glDrawRangeElementsBaseVertexEXT', 'glDrawElementsInstancedBaseVertexOES',
    'glDrawElementsInstancedBaseVertexEXT', 'glDrawElementsBaseVertexEXT', 'glMultiDrawArraysEXT',
    'glMultiDrawElementsEXT', 'glMultiDrawElementsBaseVertexEXT', 'glTransformFeedbackVaryings',
    'glGetUniformIndices', 'glCreateShaderProgramv',
}

# ogles2/ogles3.library entries done in 68k code (ogles_library.c): strings in
# Amiga memory, mapped buffers in Amiga memory, callbacks and pointers of the
# program's that the PC cannot use
ES_68K = {'glGetString', 'glGetStringi', 'glMapBufferOES', 'glUnmapBufferOES', 'glGetBufferPointervOES',
          'glMapBufferRange', 'glMapBufferRangeEXT', 'glFlushMappedBufferRange', 'glFlushMappedBufferRangeEXT',
          'glUnmapBuffer', 'glGetBufferPointerv', 'glDebugMessageCallbackKHR', 'glGetPointervKHR',
          'glObjectPtrLabelKHR', 'glGetObjectPtrLabelKHR'}

# entries whose 68k code (es_<name>) calls warp3d.elf's after a look at the arguments
ES_WRAP = {'glGetIntegerv'}

# ogles2's entries that gl.xml has under another name
ES_ALIAS = {'glGetBufferParameterivOES': 'glGetBufferParameteriv'}

# Sizes gl.xml does not give
SIZES = {('glDebugMessageControlKHR', 'ids'): 'count', ('glGetObjectLabelKHR', 'length'): '1'}

# Pointer parameters that are offsets into a bound buffer, sent as numbers
OFFSETS = {('glDrawArraysIndirect', 'indirect'), ('glDrawElementsIndirect', 'indirect')}

# Functions that only the renderer side needs to know of (pseudo calls the
# client makes for the hand-written ones above). name: parameters as C
# declarations; the renderer does them in glstream.c.
PSEUDO = ['xDrawArrays', 'xDrawElements', 'xAttribDraw', 'xGetBufferData']

# The SGIS and EXT multitexture entries of StormMESA, done by the client
# with ARB multitexture; they are named here so that agl's table finds them.
OLD_MULTITEXTURE = re.compile(r'gl(MultiTexCoord\d[dfis]v?|MultiTexCoordPointer|SelectTexture|'
                              r'SelectTextureCoordSet|SelectTextureTransform|InterleavedTextureCoordSets)(SGIS|EXT)$')

# agl.library entries done in 68k code (agl_library.c): strings in Amiga
# memory, and presenting a single-buffered context when it is flushed.
AGL_68K = {'glGetString', 'glFlush', 'glFinish'}

# GL functions minigl.library's 68k code calls itself (minigl_library.c), past
# those of its table
MGL_INTERNAL = ['glEnable', 'glDisable', 'glIsEnabled', 'glHint', 'glTexImage2D', 'glTexSubImage2D', 'glDrawBuffer',
                'glReadBuffer', 'glGenerateMipmap', 'glVertex2f', 'glVertex3f', 'glTexCoord2f', 'glMultMatrixf']

# minigl.library's stub numbers: GLF_* and this (gl_client.c, gln_es)
MGL_NUMBER = 0x4000

FD_REGS = ['d0', 'd1', 'd2', 'd3', 'd4', 'd5', 'd6', 'd7', 'a0', 'a1', 'a2', 'a3', 'a4', 'a5', 'a6']


class Param:
    def __init__(self, node, command=''):
        self.name = node.find('name').text
        if self.name in ('near', 'far'):
            self.name += '_'
        ptype = node.find('ptype')
        text = ''.join(node.itertext())
        self.pointer = text.count('*')
        self.offset = (command, self.name) in OFFSETS
        self.const = text.strip().startswith('const')
        self.base = ptype.text if ptype is not None else 'void'
        if self.base not in TYPES:
            raise KeyError(self.base)
        self.len = node.get('len')

    @property
    def ctype(self):
        t = TYPES[self.base][0]
        if self.pointer:
            return ('const ' if self.const else '') + t + ' *' * self.pointer
        return t


class Command:
    def __init__(self, node):
        proto = node.find('proto')
        self.name = proto.find('name').text
        rtext = ''.join(proto.itertext()).replace(self.name, '').strip()
        self.ret = rtext
        self.params = [Param(p, self.name) for p in node.findall('param')]

    def returns(self):
        return self.ret != 'void'


def load_registry(path):
    root = ET.parse(path).getroot()
    commands = {}
    for node in root.iter('command'):
        proto = node.find('proto')
        if proto is None or proto.find('name') is None:
            continue
        try:
            c = Command(node)
        except KeyError:
            continue
        commands[c.name] = c
    return commands


def read_lvo(path):
    entries = []
    for line in open(path):
        if not line[:1].isdigit():
            continue
        lvo, name, regs = line.split()
        entries.append((int(lvo), name, [] if regs == '-' else regs.split('/')))
    return entries


def read_list(path):
    if not os.path.exists(path):
        return []
    return [l.strip() for l in open(path) if l.strip() and not l.startswith('#')]


def write(path, text):
    with open(path, 'w') as f:
        f.write(text)


def c_len(expr, params):
    """A len attribute of gl.xml as a C expression of the arguments a[]."""
    names = {p.name: i for i, p in enumerate(params)}
    out = expr
    for name, i in sorted(names.items(), key=lambda x: -len(x[0])):
        out = re.sub(r'\b%s\b' % re.escape(name.rstrip('_')), '(int32_t)a[%d]' % i, out)
    return out


ARRAY_UNIT = {'u8': 1, 's8': 1, 's16': 2, 'u16': 2, 's32': 4, 'u32': 4, 'f32': 4, 'f64': 8, 's64': 8, 'u64': 8,
              'sptr': 4, 'sync': 4, 'void': 0}


def encoder(c):
    """The client's encoder of a generated function."""
    lines = ['uint32_t gle_%s(const uint64_t *a)' % c.name, '{']
    size = ['0']
    arrays = []
    outputs = []
    for i, p in enumerate(c.params):
        kind = TYPES[p.base][1]
        if not p.pointer or p.offset:
            size.append('8' if kind in ('f64', 's64', 'u64') and not p.pointer else '4')
            continue
        unit = ARRAY_UNIT[kind]
        if (c.name, p.name) in SIZES:
            count = c_len(SIZES[(c.name, p.name)], c.params)
        elif p.base == 'GLchar' and p.const and p.pointer == 1 and (p.len is None or p.len.startswith('COMPSIZE')):
            count = 'gl_strlen((uint32_t)a[%d]) + 1' % i      # a C string, with its 0
        elif p.len is None:
            raise ValueError('%s: %s has no size' % (c.name, p.name))
        elif p.len.startswith('COMPSIZE'):
            count = 'cs_%s(a)' % c.name
        else:
            count = c_len(p.len, c.params)
        if unit:
            lines.append('    uint32_t b%d = (uint32_t)(%s) * %d;' % (i, count, unit))
        else:
            lines.append('    uint32_t b%d = (uint32_t)(%s);  /* bytes, as the program has them */' % (i, count))
        if p.const:
            size.append('glc_in_size((uint32_t)a[%d], b%d)' % (i, i))
            arrays.append(i)
        else:
            size.append('glc_out_size()')
            outputs.append(i)
    reply = 1 if (outputs or c.returns()) else 0
    lines.append('    uint8_t *p = glc_begin(GLF_%s, %s, %d);' % (c.name, ' + '.join(size), reply))
    for i in outputs:
        lines.append('    uint32_t o%d;' % i)
    lines.append('')
    lines.append('    if (!p)')
    lines.append('        return 0;')
    for i, p in enumerate(c.params):
        kind = TYPES[p.base][1]
        if p.offset:
            lines.append('    glc_put32(&p, (uint32_t)a[%d]);  /* an offset */' % i)
        elif not p.pointer:
            if kind in ('f64', 's64', 'u64'):
                lines.append('    glc_put64(&p, a[%d]);' % i)
            elif kind == 's16':
                lines.append('    glc_put32(&p, (uint32_t)(int32_t)(int16_t)a[%d]);' % i)
            elif kind == 'u16':
                lines.append('    glc_put32(&p, (uint32_t)(uint16_t)a[%d]);' % i)
            elif kind == 's8':
                lines.append('    glc_put32(&p, (uint32_t)(int32_t)(int8_t)a[%d]);' % i)
            elif kind == 'u8':
                lines.append('    glc_put32(&p, (uint32_t)(uint8_t)a[%d]);' % i)
            else:
                lines.append('    glc_put32(&p, (uint32_t)a[%d]);' % i)
        elif p.const:
            lines.append('    glc_in_array(&p, (uint32_t)a[%d], b%d, %d);' % (i, i, ARRAY_UNIT[kind]))
        else:
            lines.append('    o%d = glc_out_array(&p, (uint32_t)a[%d], b%d, %d);' % (i, i, i, ARRAY_UNIT[kind]))
    if not reply:
        lines.append('    return glc_end(0);')
    else:
        lines.append('    if (glc_end(1))')
        lines.append('        return 0;')
        for i in outputs:
            kind = TYPES[c.params[i].base][1]
            lines.append('    glc_copy_out((uint32_t)a[%d], o%d, b%d, %d);' % (i, i, i, ARRAY_UNIT[kind]))
        lines.append('    return glc_result();')
    lines.append('}')
    return '\n'.join(lines)


def host_arg(p, i):
    kind = TYPES[p.base][1]
    if p.offset:
        return '    %s a%d = (%s)(uintptr_t)take_u32(&p);' % (p.ctype, i, p.ctype)
    if p.pointer:
        if p.const:
            return '    %s a%d = (%s)in_array(s, &p);' % (p.ctype, i, p.ctype)
        return '    %s a%d = (%s)out_array(s, &p);' % (p.ctype, i, p.ctype)
    if kind == 'f32':
        return '    %s a%d = take_f32(&p);' % (p.ctype, i)
    if kind == 'f64':
        return '    %s a%d = take_f64(&p);' % (p.ctype, i)
    if kind in ('s64', 'u64'):
        return '    %s a%d = (%s)take_u64(&p);' % (p.ctype, i, p.ctype)
    if kind == 'sync':
        return '    GLsync a%d = sync_of(s, take_u32(&p));' % i
    return '    %s a%d = (%s)take_u32(&p);' % (p.ctype, i, p.ctype)


def decoder(c):
    lines = ['case GLF_%s: {' % c.name]
    for i, p in enumerate(c.params):
        lines.append(host_arg(p, i))
    args = ', '.join('a%d' % i for i in range(len(c.params)))
    if c.ret == 'GLsync':
        lines.append('    if (!gl.%s) break;' % c.name)
        lines.append('    result(s, sync_id(s, gl.%s(%s)));' % (c.name, args))
    elif c.returns():
        lines.append('    if (!gl.%s) break;' % c.name)
        lines.append('    result(s, (uint64_t)(uintptr_t)gl.%s(%s));' % (c.name, args))
    else:
        lines.append('    if (gl.%s) gl.%s(%s);' % (c.name, c.name, args))
    lines.append('    break;')
    lines.append('}')
    return '\n'.join('    ' + l for l in lines)


def frame_value(reg, p):
    """An argument out of the frame the 68k stub saved: fp0..fp5 as doubles at
    0..47, then d0..d7/a0..a6 as longwords."""
    kind = TYPES[p.base][1] if not p.pointer else 'u32'
    if reg.startswith('fp'):
        n = int(reg[2:])
        if kind == 'f32':
            return 'f32_bits((float)frame_double(frame, %d))' % n
        return 'f64_bits(frame_double(frame, %d))' % n
    return 'frame_long(frame, %d)' % FD_REGS.index(reg)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    commands = load_registry(sys.argv[1])
    agl = read_lvo(os.path.join(HERE, 'agl.lvo'))

    wanted = []
    for _, name, _ in agl:
        if name.startswith('gl') and not OLD_MULTITEXTURE.match(name):
            if name not in commands:
                raise SystemExit('agl.lvo: %s is not in gl.xml' % name)
            wanted.append(name)
    # what the hand-written client code calls in place of the old multitexture
    # entries and of client arrays
    # what the renderer calls itself (glstream.c)
    for name in ['glClientActiveTexture', 'glGenFramebuffers', 'glDeleteFramebuffers', 'glBindFramebuffer',
                 'glFramebufferRenderbuffer', 'glGenRenderbuffers', 'glDeleteRenderbuffers', 'glBindRenderbuffer',
                 'glRenderbufferStorage', 'glCheckFramebufferStatus', 'glMapBufferRange', 'glUnmapBuffer',
                 'glDrawElementsBaseVertex', 'glDrawElementsInstancedBaseVertex']:
        if name not in wanted:
            wanted.append(name)
    for name in ['glActiveTextureARB', 'glMultiTexCoord1dvARB', 'glMultiTexCoord2dvARB', 'glMultiTexCoord3dvARB',
                 'glMultiTexCoord4dvARB', 'glMultiTexCoord4fARB', 'glNormal3f', 'glColor4f', 'glIndexf',
                 'glEdgeFlag', 'glVertex4f', 'glTexCoord4f']:
        if name not in wanted:
            wanted.append(name)

    es = read_list(os.path.join(HERE, 'ogles.order'))
    for name in es:
        if name.startswith('agl') or name.startswith('-') or name in ES_68K:
            continue
        name = ES_ALIAS.get(name, name)
        if name not in commands:
            raise SystemExit('ogles.order: %s is not in gl.xml' % name)
        if name not in wanted:
            wanted.append(name)

    mgl = []
    for line in read_list(os.path.join(HERE, 'minigl.order')):
        entry, function = line.split()
        mgl.append((entry, None if function == '-' else function))
    mgl_functions = []
    for name in [f for _, f in mgl if f] + MGL_INTERNAL:
        if name not in commands:
            raise SystemExit('minigl.order: %s is not in gl.xml' % name)
        if name not in mgl_functions:
            mgl_functions.append(name)
        if name not in wanted:
            wanted.append(name)

    list_path = os.path.join(HERE, 'gl_functions.list')
    known = read_list(list_path)
    for name in wanted + PSEUDO:
        if name not in known:
            known.append(name)
    write(list_path, '# The GL functions of the 3D ring, numbered in this order from 1\n'
                     '# (amiga/gl/glgen.py). Only ever add names at the end.\n' + '\n'.join(known) + '\n')

    ids = ['/* Generated by glgen.py from gl_functions.list: do not edit. */',
           '#ifndef GL_IDS_AUTO_H', '#define GL_IDS_AUTO_H', 'enum gl_function {', '    GLF_NONE = 0,']
    for i, name in enumerate(known, 1):
        ids.append('    GLF_%s = %d,' % (name, i))
    ids += ['    GLF_COUNT', '};', '#endif', '']
    write(os.path.join(HERE, 'gl_ids.auto.h'), '\n'.join(ids))

    generated = [n for n in known if n in commands and n not in HAND]
    compsize = sorted(n for n in generated
                      if any(p.pointer and p.len and p.len.startswith('COMPSIZE') and
                             not (p.base == 'GLchar' and p.const) for p in commands[n].params))

    header = ['/* Generated by glgen.py: do not edit. */', '#ifndef GL_ENCODE_AUTO_H', '#define GL_ENCODE_AUTO_H',
              '#include <stdint.h>', '']
    for n in known:
        if n in commands:
            header.append('uint32_t gle_%s(const uint64_t *a);%s' % (n, '  /* by hand */' if n in HAND else ''))
    header.append('')
    header.append('/* the sizes of the arrays gl.xml calls COMPSIZE, by hand (gl_sizes.c) */')
    for n in compsize:
        header.append('uint32_t cs_%s(const uint64_t *a);' % n)
    header += ['', '#endif', '']
    write(os.path.join(HERE, 'gl_encode.auto.h'), '\n'.join(header))

    enc = ['/* Generated by glgen.py from gl.xml: do not edit. */', '#include "gl_client.h"', '']
    for n in generated:
        enc.append(encoder(commands[n]))
        enc.append('')
    write(os.path.join(HERE, 'gl_encode.auto.c'), '\n'.join(enc))

    # agl: the native side of the stubs, and the 68k side
    disp = ['/* Generated by glgen.py from agl.lvo and gl.xml: do not edit. */', '#include "gl_client.h"', '',
            '/* An agl.library entry, by its number (LVO = -30 - 6 * number), with the',
            ' * frame its 68k stub saved. */',
            'uint32_t agl_dispatch(uint32_t number, uint32_t frame)', '{', '    uint64_t a[12] = {0};', '',
            '    switch (number) {']
    stubs = ['| Generated by glgen.py from agl.lvo: do not edit.',
             '| The GL entries of agl.library: the registers into a frame on the stack, the',
             '| number of the entry into d0, then common_stub (agl_library.c) calls warp3d.elf.',
             '\t.text']
    table = ['/* Generated by glgen.py from agl.lvo: do not edit.',
             ' * agl.library\'s jump table after the four standard entries, in LVO order. */']
    for index, (lvo, name, regs) in enumerate(agl):
        if name == '-':
            table.append('    LibNull,')
            continue
        if not name.startswith('gl'):
            table.append('    %s,' % name)
            continue
        if name in AGL_68K:
            table.append('    agl_%s,' % name)
            continue
        table.append('    agl_stub_%d,      /* %s */' % (index, name))
        stubs.append('\t.globl\t_agl_stub_%d\n_agl_stub_%d:\n\tmovem.l\t%%d0-%%d7/%%a0-%%a6,-(%%sp)\n'
                     '\tmove.w\t#%d,%%d0\n\tbra.w\t_agl_common_stub' % (index, index, index))
        old = OLD_MULTITEXTURE.match(name)
        c = commands.get(name)
        disp.append('    case %d:  /* %s */' % (index, name))
        if old:
            # parameters as StormMESA's gl.h has them, by the registers
            fields = ['    a[%d] = frame_long(frame, %d);' % (i, FD_REGS.index(r)) if not r.startswith('fp')
                      else '    a[%d] = f64_bits(frame_double(frame, %s));' % (i, r[2:]) for i, r in enumerate(regs)]
            disp += ['    ' + f for f in fields]
            what = old.group(1)
            m = re.match(r'MultiTexCoord(\d)([dfis])(v?)$', what)
            if m:
                disp.append("        return old_texcoord(a, %s, '%s', %d);" % (m.group(1), m.group(2), m.group(3) == 'v'))
            elif what == 'MultiTexCoordPointer':
                disp.append('        return old_texcoord_pointer(a);')
            elif what == 'SelectTexture':
                disp.append('        return old_select_texture(a);')
            elif what == 'SelectTextureCoordSet':
                disp.append('        return old_select_coord_set(a);')
            else:   # SelectTextureTransform, InterleavedTextureCoordSets: not kept apart from the texture unit
                disp.append('        return 0;')
            continue
        for i, (p, r) in enumerate(zip(c.params, regs)):
            disp.append('        a[%d] = %s;' % (i, frame_value(r, p)))
        disp.append('        return gle_%s(a);' % name)
    disp += ['    }', '    return 0;', '}', '']
    write(os.path.join(HERE, 'agl_dispatch.auto.c'), '\n'.join(disp))
    write(os.path.join(HERE, 'agl_stubs.auto.s'), '\n'.join(stubs) + '\n')
    decl = ['#ifndef AGL_TABLE_DECLARATIONS', '#define AGL_TABLE_DECLARATIONS']
    for index, (lvo, name, regs) in enumerate(agl):
        if name.startswith('gl') and name not in AGL_68K:
            decl.append('void agl_stub_%d(void);' % index)
        if name in AGL_68K:
            decl.append('#define AGL_NUMBER_%s %d' % (name, index))
    decl.append('#else')
    write(os.path.join(HERE, 'agl_table.auto.h'), '\n'.join(decl + table) + '\n#endif\n')

    # ogles2/ogles3: the native side of the stubs, the 68k side, the table
    disp = ['/* Generated by glgen.py from ogles.order and gl.xml: do not edit. */', '#include "gl_client.h"', '',
            '/* An ogles2/ogles3.library GL entry, by its place in the dispatch table, with',
            ' * the address of its arguments on the 68k stack: the context, then a longword',
            ' * an argument (two for 64-bit ones). */',
            'uint32_t es_dispatch(uint32_t number, uint32_t args)', '{', '    uint64_t a[16] = {0};', '',
            '    if (!es_context(gl_be32(args)))', '        return 0;',
            '    switch (number) {']
    stubs = ['| Generated by glgen.py from ogles.order: do not edit.',
             '| ogles2/ogles3.library\'s GL entries: the number of the entry into d0, then',
             '| es_common_stub (ogles_library.c) gives warp3d.elf the arguments\' address.', '\t.text']
    table = ['/* Generated by glgen.py from ogles.order: do not edit.',
             ' * The libraries\' dispatch table after its header (first inclusion:',
             ' * declarations; second: the entries, as many as ES_TABLE_ENTRIES). */']
    es2_entries = es.index('glGetBufferParameterivOES') + 1
    decl = ['#ifndef ES_TABLE_DECLARATIONS', '#define ES_TABLE_DECLARATIONS',
            '#define ES_ENTRIES %d' % len(es), '#define ES2_ENTRIES %d     /* ogles2.library\'s */' % es2_entries]
    for index, name in enumerate(es):
        if index == es2_entries:
            table.append('#if ES_TABLE_ENTRIES > ES2_ENTRIES')
        if name.startswith('-'):
            table.append('    0,      /* retired: %s */' % name[1:])
            continue
        decl.append('#define ES_NUMBER_%s %d' % (name, index))
        if name.startswith('agl') or name in ES_68K or name in ES_WRAP:
            table.append('    (APTR)es_%s,' % name)
        else:
            table.append('    (APTR)es_stub_%d,      /* %s */' % (index, name))
            decl.append('void es_stub_%d(void);' % index)
            stubs.append('\t.globl\t_es_stub_%d\n_es_stub_%d:\n\tmove.w\t#%d,%%d0\n\tbra.w\t_es_common_stub'
                         % (index, index, index))
        if name.startswith('agl') or name in ES_68K:
            continue
        gname = ES_ALIAS.get(name, name)
        c = commands[gname]
        disp.append('    case %d:  /* %s */' % (index, name))
        offset = 4
        for i, p in enumerate(c.params):
            if not p.pointer and TYPES[p.base][1] in ('s64', 'u64'):
                disp.append('        a[%d] = (uint64_t)gl_be32(args + %d) << 32 | gl_be32(args + %d);'
                            % (i, offset, offset + 4))
                offset += 8
            else:
                disp.append('        a[%d] = gl_be32(args + %d);' % (i, offset))
                offset += 4
        disp.append('        return gle_%s(a);' % gname)
    table.append('#endif')
    disp += ['    }', '    return 0;', '}', '']
    decl.append('#else')
    write(os.path.join(HERE, 'es_dispatch.auto.c'), '\n'.join(disp))
    write(os.path.join(HERE, 'es_stubs.auto.s'), '\n'.join(stubs) + '\n')
    write(os.path.join(HERE, 'es_table.auto.h'), '\n'.join(decl + table) + '\n#endif\n')

    # minigl.library: the native side of the stubs, the stubs, the table
    mcall = ['/* Generated by glgen.py from minigl.order and gl.xml: do not edit. */', '#include "gl_client.h"', '',
             '/* A GL function of minigl.library\'s, by its number (GLF_*), with the address',
             ' * of its arguments on the 68k stack: the context, then the arguments as a C',
             ' * compiler for the 68k passes them (doubles and 64-bit numbers in two',
             ' * longwords, everything else in one). */',
             'uint32_t mgl_call(uint32_t function, uint32_t args)', '{', '    uint64_t a[16] = {0};', '',
             '    switch (function) {']
    mstubs = ['| Generated by glgen.py from minigl.order: do not edit.',
              '| minigl.library\'s GL functions: their number into d0, then mgl_common_stub',
              '| (minigl_library.c) gives warp3d.elf the arguments\' address.', '\t.text']
    mdecl = ['/* Generated by glgen.py from minigl.order and gl.xml: do not edit.',
             ' * First inclusion: the stubs, with the C types of their arguments; second:',
             ' * minigl.library\'s dispatch table after its header. */',
             '#ifndef MGL_TABLE_DECLARATIONS', '#define MGL_TABLE_DECLARATIONS',
             '#define MGL_ENTRIES %d' % len(mgl)]

    def mgl_ctype(p):
        if p.pointer:
            return 'const void *' if p.const else 'void *'
        kind = TYPES[p.base][1]
        return {'f32': 'float', 'f64': 'double', 's64': 'long long', 'u64': 'unsigned long long'}.get(kind, 'ULONG')

    for name in mgl_functions:
        c = commands[name]
        number = MGL_NUMBER + known.index(name) + 1
        params = ', '.join(['APTR context'] + ['%s %s' % (mgl_ctype(p), p.name.rstrip('_')) for p in c.params])
        mdecl.append('%s mgl_%s(%s);' % ('ULONG' if c.returns() else 'void', name, params))
        mstubs.append('\t.globl\t_mgl_%s\n_mgl_%s:\n\tmove.w\t#%d,%%d0\n\tbra.w\t_mgl_common_stub'
                      % (name, name, number))
        mcall.append('    case GLF_%s:' % name)
        offset = 4
        for i, p in enumerate(c.params):
            if not p.pointer and TYPES[p.base][1] in ('s64', 'u64', 'f64'):
                mcall.append('        a[%d] = (uint64_t)gl_be32(args + %d) << 32 | gl_be32(args + %d);'
                             % (i, offset, offset + 4))
                offset += 8
            else:
                mcall.append('        a[%d] = gl_be32(args + %d);' % (i, offset))
                offset += 4
        mcall.append('        return gle_%s(a);' % name)
    mcall += ['    }', '    return 0;', '}', '']
    mdecl.append('#else')
    for entry, function in mgl:
        mdecl.append('    (APTR)mgl_%s,' % (function or entry))
    write(os.path.join(HERE, 'mgl_call.auto.c'), '\n'.join(mcall))
    write(os.path.join(HERE, 'mgl_stubs.auto.s'), '\n'.join(mstubs) + '\n')
    write(os.path.join(HERE, 'mgl_table.auto.h'), '\n'.join(mdecl) + '\n#endif\n')

    # the renderer
    host = ['/* Generated by glgen.py from gl.xml: do not edit. */',
            '/* SPDX-License-Identifier: GPL-2.0-only */',
            '#include "glstream_internal.h"', '',
            'struct gl_functions gl;', '',
            'void gl_load(void *(*get)(const char *))', '{']
    fns = ['/* Generated by glgen.py from gl.xml: do not edit. */', '#ifndef GL_FUNCTIONS_AUTO_H',
           '#define GL_FUNCTIONS_AUTO_H', 'struct gl_functions {']
    hostnames = [n for n in known if n in commands]
    for n in hostnames:
        c = commands[n]
        params = ', '.join(p.ctype for p in c.params) or 'void'
        fns.append('    %s (*%s)(%s);' % (c.ret, n, params))
        host.append('    gl.%s = (%s (*)(%s))get("%s");' % (n, c.ret, params, n))
    fns += ['};', 'extern struct gl_functions gl;', '#endif', '']
    host += ['}', '', '/* The names, by number (GLF_*), for logs */', 'const char *const gl_function_names[GLF_COUNT] = {',
             '    "none",'] + ['    "%s",' % n for n in known] + ['};']
    host += ['', '/* One generated call; 1 if the function is not one of the generated ones. */',
             'int gl_decode(struct glstream_call *s, uint32_t function, const uint8_t *p)', '{',
             '    switch (function) {']
    for n in hostnames:
        host.append(decoder(commands[n]))
    host += ['    default:', '        return 1;', '    }', '    return 0;', '}', '']
    write(os.path.join(USERSPACE, 'gl_functions.auto.h'), '\n'.join(fns))
    write(os.path.join(USERSPACE, 'gl_decode.auto.c'), '\n'.join(host))
    print('%d functions, %d generated encoders, %d with sizes by hand, agl: %d entries, ogles: %d entries, '
          'minigl: %d entries' % (len(known), len(generated), len(compsize), len(agl), len(es), len(mgl)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
