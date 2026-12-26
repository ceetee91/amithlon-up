/* SPDX-License-Identifier: MIT */
/* ppc.library for Amithlon: phase5's PowerUp (V46) without a PowerPC
 * card, on powerpc.library and amithlon-ppc. A new implementation from
 * the PowerUp headers (fd, protos, ppclib/ headers) as collected in
 * work/docs/PPC_API_RESEARCH.md, not derived from ppc.library or ppclibemu.
 *
 * PowerUp programs are relocatable ELF objects (ld -r). The loader here
 * puts all their sections, their common symbols and one trampoline for
 * each kernel function they import into one block, relocates it, and
 * resolves the imports by name: a trampoline is a native call with the
 * function's number in include/amithlon_powerup.h, which amithlon-ppc
 * carries out (userspace/ppc/ppc_powerup.c), and blr.
 *
 * A PowerUp task runs through powerpc.library's RunPPC, in a 68k task
 * that is its mirror: the caller's for PPCRunObject and for PPCCreateTask
 * with PPCTASKTAG_WAITFINISH, a new process otherwise. Its 68k calls
 * (PPCCallOS, PPCCallM68k, dos) run in that task.
 *
 * Not here yet: the 68k side of PowerUp's message ports (the PPC side has
 * them), the ELF LoadSeg patch, exception and task hooks.
 *
 * Built with bebbo's m68k-amigaos-gcc, without startup code.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <exec/semaphores.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "../../include/amithlon_ppc.h"
#include "../../include/amithlon_powerup.h"

#define VERSION 46
#define REVISION 39
#define R(reg) __asm(#reg)

int start(void)
{
    return -1;
}

static const char name[] = "ppc.library";
static const char id[] = "ppc.library 46.39 (26.12.2026) Amithlon, PowerUp on amithlon-ppc\r\n";

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
static struct Library *PowerPCBase;

struct PPCLibBase {
    struct Library library;
    BPTR segments;
};
static struct PPCLibBase *base;

/* --- powerpc.library ---------------------------------------------------------------- */

struct PPCArgs {
    APTR PP_Code;
    LONG PP_Offset;
    ULONG PP_Flags;
    APTR PP_Stack;
    ULONG PP_StackSize;
    ULONG PP_Regs[15];
    double PP_FRegs[8];
};

static ULONG RunPPC(struct PPCArgs *args)
{
    register ULONG result __asm("d0");
    register struct PPCArgs *a0 __asm("a0") = args;
    register struct Library *a6 __asm("a6") = PowerPCBase;

    __asm volatile("jsr -30(%%a6)" : "=r"(result), "+r"(a0) : "r"(a6) : "d1", "a1", "fp0", "fp1", "cc", "memory");
    return result;
}

static APTR AllocVec32(ULONG size, ULONG attributes)
{
    register APTR result __asm("d0");
    register ULONG d0 __asm("d0") = size;
    register ULONG d1 __asm("d1") = attributes;
    register struct Library *a6 __asm("a6") = PowerPCBase;

    __asm volatile("jsr -54(%%a6)" : "=r"(result), "+r"(d1) : "0"(d0), "r"(a6) : "a0", "a1", "fp0", "fp1", "cc", "memory");
    return result;
}

static void FreeVec32(APTR block)
{
    register APTR a1 __asm("a1") = block;
    register struct Library *a6 __asm("a6") = PowerPCBase;

    __asm volatile("jsr -60(%%a6)" : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "fp0", "fp1", "cc", "memory");
}

static void SignalPPC(APTR task, ULONG mask)
{
    register APTR a0 __asm("a0") = task;
    register ULONG d0 __asm("d0") = mask;
    register struct Library *a6 __asm("a6") = PowerPCBase;

    __asm volatile("jsr -114(%%a6)" : "+r"(a0), "+r"(d0) : "r"(a6) : "d1", "a1", "fp0", "fp1", "cc", "memory");
}

/* powerpc.library's private AmithlonKernel at -120: a PowerUp kernel call */
static void amithlon_kernel(volatile struct amithlon_ppc_kernel *k)
{
    register volatile struct amithlon_ppc_kernel *a0 __asm("a0") = k;
    register struct Library *a6 __asm("a6") = PowerPCBase;

    __asm volatile("jsr -120(%%a6)" : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "fp0", "fp1", "cc", "memory");
}

static ULONG kernel(ULONG function, ULONG a, ULONG b, ULONG c, ULONG d, ULONG e, ULONG *result2)
{
    struct amithlon_ppc_kernel k = {function, {a, b, c, d, e, 0}, 0, 0, 0, 0, 0};

    if (!PowerPCBase)
        return 0;
    amithlon_kernel(&k);
    if (result2)
        *result2 = k.result2;
    return k.result;
}

/* --- tags of the ppclib headers ------------------------------------------------------------ */

#define PPCINFOTAG_CPU 0x8001f001ul
#define PPCINFOTAG_CPUCOUNT 0x8001f002ul
#define PPCINFOTAG_CPUCLOCK 0x8001f003ul
#define PPCINFOTAG_CPUREV 0x8001f004ul
#define PPCINFOTAG_CPUPLL 0x8001f008ul
#define PPCINFOTAG_CPUBUSCLOCK 0x8001f009ul

#define PPCTASKTAG_DUMMY 0x80020000ul
#define PPCTASKTAG_ELFOBJECT (PPCTASKTAG_DUMMY + 0x01)
#define PPCTASKTAG_NAME (PPCTASKTAG_DUMMY + 0x02)
#define PPCTASKTAG_ARG1 (PPCTASKTAG_DUMMY + 0x03)
#define PPCTASKTAG_ERROR (PPCTASKTAG_DUMMY + 0x0c)
#define PPCTASKTAG_STACKSIZE (PPCTASKTAG_DUMMY + 0x0d)
#define PPCTASKTAG_PRIORITY (PPCTASKTAG_DUMMY + 0x0e)
#define PPCTASKTAG_WAITFINISH (PPCTASKTAG_DUMMY + 0x31)

#define PPCTASKINFOTAG_NAME 0x80021001ul
#define PPCTASKINFOTAG_PRIORITY 0x80021002ul
#define PPCTASKINFOTAG_STACKSIZE 0x80021004ul
#define PPCTASKINFOTAG_STATE 0x80021005ul
#define PPCTASKINFOTAG_TASK 0x80021006ul
#define PPCTASKINFOTAG_ELFOBJECT 0x80021010ul

#define PPCELFLOADTAG_ELFNAME 0x80023300ul
#define PPCELFLOADTAG_ELFADDRESS 0x80023301ul
#define PPCELFLOADTAG_ELFLENGTH 0x80023302ul
#define PPCELFLOADTAG_FILE 0x80023305ul

#define ERROR_OK 0
#define ERROR_MEMORY 1
#define ERROR_NOPC 2

/* PPCGetObjectAttrs: TAG_USER + 0x23000 + n (objattr_demo of ppclibemu
 * passes SCANSYMBOLHOOK as 0x80023003) */
#define PPCELFINFOTAG_NAME 0x80023000ul
#define PPCELFINFOTAG_RELOC 0x80023001ul
#define PPCELFINFOTAG_GLOBAL 0x80023002ul
#define PPCELFINFOTAG_SCANSYMBOLHOOK 0x80023003ul

#define PPCELFINFOTYPE_SECTION 0
#define PPCELFINFOTYPE_SYMBOL 1
#define PPCELFINFOTYPE_COMSYMBOL 2

#define STT_SECTION 3
#define STT_FILE 4

/* struct Hook of utility/hooks.h: h_Entry is called with a0 the hook,
 * a2 the object and a1 the message */
struct PPCHook {
    struct MinNode h_MinNode;
    ULONG (*h_Entry)(void);
    ULONG (*h_SubEntry)(void);
    APTR h_Data;
};

/* struct ModuleArgs */
struct ModuleArgs {
    ULONG M68kCacheMode;
    APTR M68kStart;
    ULONG M68kLength;
    ULONG PPCCacheMode;
    APTR PPCStart;
    ULONG PPCLength;
    ULONG Arg[8];
    double FArg[8];
};

/* struct PPCObjectInfo */
struct PPCObjectInfo {
    ULONG Address;
    char *Name;
    ULONG Type, SubType, Binding, Size;
};

static struct TagItem *next_tag(struct TagItem **list)
{
    struct TagItem *t = *list;

    while (t) {
        switch (t->ti_Tag) {
        case TAG_DONE:
            t = 0;
            break;
        case TAG_IGNORE:
            ++t;
            break;
        case TAG_MORE:
            t = (struct TagItem *)t->ti_Data;
            break;
        case TAG_SKIP:
            t += t->ti_Data + 1;
            break;
        default:
            *list = t + 1;
            return t;
        }
    }
    *list = 0;
    return 0;
}

static ULONG tag_data(ULONG tag, ULONG fallback, struct TagItem *list)
{
    struct TagItem *t;

    while ((t = next_tag(&list)))
        if (t->ti_Tag == tag)
            return t->ti_Data;
    return fallback;
}

static int tag_present(ULONG tag, struct TagItem *list)
{
    struct TagItem *t;

    while ((t = next_tag(&list)))
        if (t->ti_Tag == tag)
            return 1;
    return 0;
}

/* --- ELF objects ---------------------------------------------------------------------- */

struct elf_header {
    UBYTE ident[16];
    UWORD type, machine;
    ULONG version, entry, phoff, shoff, flags;
    UWORD ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct elf_section {
    ULONG name, type, flags, addr, offset, size, link, info, addralign, entsize;
};
struct elf_symbol {
    ULONG name, value, size;
    UBYTE info, other;
    UWORD shndx;
};
struct elf_rela {
    ULONG offset, info;
    LONG addend;
};

#define SHT_SYMTAB 2
#define SHT_RELA 4
#define SHT_NOBITS 8
#define SHT_REL 9
#define SHF_ALLOC 2
#define SHF_EXECINSTR 4
#define SHN_UNDEF 0
#define SHN_LORESERVE 0xff00
#define SHN_ABS 0xfff1
#define SHN_COMMON 0xfff2
#define STB_LOCAL 0

struct ElfObject {
    struct MinNode node;
    char name[64];
    UBYTE *image;               /* AllocVec32: sections, commons, trampolines */
    ULONG image_size;
    ULONG entry, sda_base;
    /* kept for the symbol functions */
    UBYTE *file;
    ULONG file_size;
    struct elf_symbol *symbols;
    ULONG symbol_count;
    const char *strings;
    ULONG *addresses;           /* of the sections */
    ULONG *commons;             /* of the common symbols, by symbol */
    UWORD opens;                /* PPCOpenLibrary */
};

static struct MinList objects;
static struct SignalSemaphore lock;

static const char *const kernel_names[] = {
#define NAME(n) #n,
    AMITHLON_POWERUP_FUNCTIONS(NAME)
#undef NAME
};

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        ++a, ++b;
    return *a == *b;
}

static void copy_name(char *to, const char *from, ULONG size)
{
    ULONG i;

    for (i = 0; from && from[i] && i + 1 < size; ++i)
        to[i] = from[i];
    to[i] = 0;
}

static ULONG kernel_function(const char *symbol)
{
    ULONG i;

    for (i = 0; i < POWERUP_COUNT; ++i)
        if (same(kernel_names[i], symbol))
            return i;
    /* SAS/C and vbcc may put an underscore before C names */
    if (*symbol == '_')
        for (i = 0; i < POWERUP_COUNT; ++i)
            if (same(kernel_names[i], symbol + 1))
                return i;
    return (ULONG)-1;
}

static struct elf_section *section(struct ElfObject *o, ULONG i)
{
    struct elf_header *h = (struct elf_header *)o->file;

    return (struct elf_section *)(o->file + h->shoff + i * h->shentsize);
}

static const char *symbol_name(struct ElfObject *o, struct elf_symbol *s)
{
    return o->strings + s->name;
}

/* A symbol's address, or 0 */
static ULONG symbol_value(struct ElfObject *o, ULONG i)
{
    struct elf_symbol *s = &o->symbols[i];

    if (s->shndx == SHN_ABS)
        return s->value;
    if (s->shndx == SHN_COMMON)
        return o->commons[i];
    if (s->shndx == SHN_UNDEF || s->shndx >= SHN_LORESERVE)
        return 0;
    return o->addresses[s->shndx] ? o->addresses[s->shndx] + s->value : 0;
}

static LONG find_symbol(struct ElfObject *o, const char *wanted)
{
    ULONG i;

    for (i = 1; i < o->symbol_count; ++i)
        if (o->symbols[i].shndx != SHN_UNDEF && same(symbol_name(o, &o->symbols[i]), wanted))
            return (LONG)i;
    return -1;
}

static void free_object(struct ElfObject *o)
{
    if (!o)
        return;
    if (o->image)
        FreeVec32(o->image);
    FreeVec(o->file);
    FreeVec(o->addresses);
    FreeVec(o->commons);
    FreeVec(o);
}

static ULONG align_to(ULONG x, ULONG a)
{
    if (a < 4)
        a = 4;
    return (x + a - 1) & ~(a - 1);
}

#define PATCH_HALF(at, v) (*(UWORD *)(at) = (UWORD)(v))

/* One relocation; 0 if it is not one we know */
static int relocate(UBYTE *at, ULONG type, ULONG s, LONG a, ULONG p, ULONG sda_base)
{
    ULONG v = s + (ULONG)a;
    LONG d;

    switch (type) {
    case 0:                     /* R_PPC_NONE */
        return 1;
    case 1:                     /* ADDR32 */
        *(ULONG *)at = v;
        return 1;
    case 2:                     /* ADDR24 */
        *(ULONG *)at = (*(ULONG *)at & 0xfc000003ul) | (v & 0x03fffffcul);
        return 1;
    case 3:                     /* ADDR16 */
    case 4:                     /* ADDR16_LO */
        PATCH_HALF(at, v);
        return 1;
    case 5:                     /* ADDR16_HI */
        PATCH_HALF(at, v >> 16);
        return 1;
    case 6:                     /* ADDR16_HA */
        PATCH_HALF(at, (v + 0x8000) >> 16);
        return 1;
    case 7:                     /* ADDR14 */
    case 8:
    case 9:
        *(ULONG *)at = (*(ULONG *)at & 0xffff0003ul) | (v & 0xfffcul);
        return 1;
    case 10:                    /* REL24 */
        d = (LONG)(v - p);
        if (d < -0x2000000l || d >= 0x2000000l)
            return 0;
        *(ULONG *)at = (*(ULONG *)at & 0xfc000003ul) | ((ULONG)d & 0x03fffffcul);
        return 1;
    case 11:                    /* REL14 */
    case 12:
    case 13:
        d = (LONG)(v - p);
        if (d < -0x8000l || d >= 0x8000l)
            return 0;
        *(ULONG *)at = (*(ULONG *)at & 0xffff0003ul) | ((ULONG)d & 0xfffcul);
        return 1;
    case 26:                    /* REL32 */
        *(ULONG *)at = v - p;
        return 1;
    case 32:                    /* SDAREL16 */
        PATCH_HALF(at, v - sda_base);
        return 1;
    }
    return 0;
}

/* The ELF file in memory (copied into "file", which the object keeps) */
static struct ElfObject *load(UBYTE *file, ULONG file_size, const char *object_name)
{
    struct elf_header *h = (struct elf_header *)file;
    struct ElfObject *o;
    ULONG i, size = 0, imports = 0, trampolines, sda_section = 0, text = 0;
    LONG found;

    if (file_size < sizeof(*h) || h->ident[0] != 0x7f || h->ident[1] != 'E' || h->ident[2] != 'L' ||
        h->ident[3] != 'F' || h->ident[4] != 1 || h->ident[5] != 2 || h->machine != 20 ||
        (h->type != 1 && h->type != 2) || !h->shoff || h->shentsize < sizeof(struct elf_section) ||
        h->shoff + (ULONG)h->shnum * h->shentsize > file_size)
        return 0;
    o = AllocVec(sizeof(*o), MEMF_PUBLIC | MEMF_CLEAR);
    if (!o)
        return 0;
    o->file = file;
    o->file_size = file_size;
    copy_name(o->name, object_name, sizeof(o->name));
    o->addresses = AllocVec(4 * h->shnum, MEMF_PUBLIC | MEMF_CLEAR);
    if (!o->addresses)
        goto fail;

    /* the symbol table */
    for (i = 0; i < h->shnum; ++i) {
        struct elf_section *sh = section(o, i);

        if (sh->type == SHT_SYMTAB && sh->offset + sh->size <= file_size && sh->link < h->shnum) {
            o->symbols = (struct elf_symbol *)(file + sh->offset);
            o->symbol_count = sh->size / sizeof(struct elf_symbol);
            o->strings = (const char *)file + section(o, sh->link)->offset;
            break;
        }
    }
    o->commons = AllocVec(4 * (o->symbol_count + 1), MEMF_PUBLIC | MEMF_CLEAR);
    if (!o->commons)
        goto fail;

    /* the layout: sections, then commons, then the trampolines */
    for (i = 1; i < h->shnum; ++i) {
        struct elf_section *sh = section(o, i);

        if (!(sh->flags & SHF_ALLOC) || !sh->size)
            continue;
        size = align_to(size, sh->addralign);
        o->addresses[i] = size;     /* an offset for now */
        size += sh->size;
    }
    for (i = 1; i < o->symbol_count; ++i) {
        struct elf_symbol *s = &o->symbols[i];

        if (s->shndx == SHN_COMMON) {
            size = align_to(size, s->value);
            o->commons[i] = size;
            size += s->size ? s->size : 4;
        } else if (s->shndx == SHN_UNDEF && s->name) {
            ++imports;
        }
    }
    size = align_to(size, 32);
    trampolines = size;
    size += 8 * imports + 32;
    o->image_size = size;
    o->image = AllocVec32(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!o->image)
        goto fail;

    /* the sections' contents, and their addresses */
    for (i = 1; i < h->shnum; ++i) {
        struct elf_section *sh = section(o, i);

        if (!(sh->flags & SHF_ALLOC) || !sh->size)
            continue;
        if (sh->type != SHT_NOBITS) {
            if (sh->offset + sh->size > file_size)
                goto fail;
            CopyMem(file + sh->offset, o->image + o->addresses[i], sh->size);
        }
        o->addresses[i] += (ULONG)o->image;
        if (!text && (sh->flags & SHF_EXECINSTR))
            text = o->addresses[i];
        if (!sda_section && h->shstrndx && h->shstrndx < h->shnum &&
            same((const char *)file + section(o, h->shstrndx)->offset + sh->name, ".sdata"))
            sda_section = o->addresses[i];
    }
    for (i = 1; i < o->symbol_count; ++i)
        if (o->symbols[i].shndx == SHN_COMMON)
            o->commons[i] += (ULONG)o->image;

    /* the small data base: _SDA_BASE_ if it has it, .sdata + 32 KB otherwise */
    found = find_symbol(o, "_SDA_BASE_");
    o->sda_base = found > 0 ? symbol_value(o, (ULONG)found) : sda_section ? sda_section + 0x8000 : 0;

    /* the imports: a trampoline each, written into the symbol's value */
    {
        ULONG *code = (ULONG *)(o->image + trampolines);

        for (i = 1; i < o->symbol_count; ++i) {
            struct elf_symbol *s = &o->symbols[i];
            const char *n;
            ULONG f;

            if (s->shndx != SHN_UNDEF || !s->name)
                continue;
            n = symbol_name(o, s);
            if (same(n, "_SDA_BASE_") || same(n, "_LinkerDB") || same(n, "__r13_init")) {
                o->commons[i] = o->sda_base;
                continue;
            }
            f = kernel_function(n);
            code[0] = 0x04000000ul | (AMITHLON_POWERUP_NATIVE + (f == (ULONG)-1 ? AMITHLON_POWERUP_UNKNOWN - AMITHLON_POWERUP_NATIVE : f));
            code[1] = 0x4e800020ul;
            o->commons[i] = (ULONG)code;
            code += 2;
        }
    }

    /* the relocations */
    for (i = 1; i < h->shnum; ++i) {
        struct elf_section *sh = section(o, i), *target;
        ULONG n, count, entry;

        if ((sh->type != SHT_RELA && sh->type != SHT_REL) || sh->info >= h->shnum)
            continue;
        target = section(o, sh->info);
        if (!(target->flags & SHF_ALLOC) || !o->addresses[sh->info])
            continue;
        entry = sh->type == SHT_RELA ? 12 : 8;
        count = sh->size / entry;
        for (n = 0; n < count; ++n) {
            struct elf_rela *r = (struct elf_rela *)(file + sh->offset + n * entry);
            ULONG symbol = r->info >> 8, type = r->info & 0xff, s = 0;
            UBYTE *at = (UBYTE *)o->addresses[sh->info] + r->offset;
            LONG addend;

            if (r->offset + 2 > target->size)
                goto fail;
            if (symbol >= o->symbol_count)
                goto fail;
            if (symbol) {
                struct elf_symbol *sy = &o->symbols[symbol];

                s = sy->shndx == SHN_UNDEF ? o->commons[symbol] : symbol_value(o, symbol);
            }
            if (sh->type == SHT_RELA)
                addend = r->addend;
            else if (type == 1 || type == 26)
                addend = *(LONG *)at;
            else
                addend = 0;
            if (!relocate(at, type, s, addend, (ULONG)at, o->sda_base))
                goto fail;
        }
    }
    CacheClearU();

    /* where it starts */
    found = find_symbol(o, "_start");
    if (found < 0)
        found = find_symbol(o, "__start");
    o->entry = found > 0 ? symbol_value(o, (ULONG)found) : text;
    if (!o->entry)
        goto fail;
    return o;

fail:
    o->file = 0;                /* the caller frees it */
    free_object(o);
    return 0;
}

static struct ElfObject *load_file(BPTR fh, const char *object_name)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, 0);
    struct ElfObject *o = 0;
    UBYTE *file = 0;
    LONG size = -1;

    if (fib && ExamineFH(fh, fib))
        size = fib->fib_Size;
    if (fib)
        FreeDosObject(DOS_FIB, fib);
    if (size <= 0)
        return 0;
    file = AllocVec((ULONG)size, MEMF_PUBLIC);
    if (file && Read(fh, file, size) == size)
        o = load(file, (ULONG)size, object_name);
    if (!o)
        FreeVec(file);
    return o;
}

static struct ElfObject *load_named(const char *path)
{
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    struct ElfObject *o;

    if (!fh)
        return 0;
    o = load_file(fh, (const char *)FilePart((STRPTR)path));
    Close(fh);
    return o;
}

static struct ElfObject *add_object(struct ElfObject *o)
{
    if (o) {
        ObtainSemaphore(&lock);
        AddTail((struct List *)&objects, (struct Node *)o);
        ReleaseSemaphore(&lock);
    }
    return o;
}

static APTR PPCLoadObject(const char *path R(a0))
{
    return add_object(load_named(path));
}

static APTR PPCLoadObjectTagList(struct TagItem *tags R(a0))
{
    const char *path = (const char *)tag_data(PPCELFLOADTAG_ELFNAME, 0, tags);
    UBYTE *address = (UBYTE *)tag_data(PPCELFLOADTAG_ELFADDRESS, 0, tags);
    ULONG length = tag_data(PPCELFLOADTAG_ELFLENGTH, 0, tags);
    BPTR fh = (BPTR)tag_data(PPCELFLOADTAG_FILE, 0, tags);
    struct ElfObject *o = 0;

    if (address && length) {
        UBYTE *copy = AllocVec(length, MEMF_PUBLIC);

        if (copy) {
            CopyMem(address, copy, length);
            o = load(copy, length, path ? path : "memory");
            if (!o)
                FreeVec(copy);
        }
    } else if (fh) {
        o = load_file(fh, path ? path : "file");
    } else if (path) {
        o = load_named(path);
    }
    return add_object(o);
}

static void PPCUnLoadObject(struct ElfObject *o R(a0))
{
    if (!o)
        return;
    ObtainSemaphore(&lock);
    Remove((struct Node *)o);
    ReleaseSemaphore(&lock);
    free_object(o);
}

/* --- running -------------------------------------------------------------------------- */

/* The object's entry with r3-r10 and f1-f8; f1 back in *f. */
/* Runs code of an object on the PPC: at its entry, or (a thread, from the PPC's
 * PPCCreateTask with a pc) at "pc" with the small data base "sda". */
static ULONG run_at(ULONG pc, ULONG sda, const ULONG *arg, const double *farg, double *f, const ULONG *startup,
                    BOOL msgport)
{
    struct PPCArgs *args = AllocVec32(sizeof(*args), MEMF_PUBLIC | MEMF_CLEAR);
    ULONG result, i;

    if (!args || !pc) {
        if (args)
            FreeVec32(args);
        return 0;
    }
    args->PP_Code = (APTR)pc;
    args->PP_Flags = PPF_LINEAR | AMITHLON_PPF_R13 | (msgport ? AMITHLON_PPF_MSGPORT : 0);
    for (i = 0; i < 8; ++i)
        args->PP_Regs[i] = arg ? arg[i] : 0;
    args->PP_Regs[8] = sda;
    if (startup) {
        /* the startup message, data, length, ID: see AMITHLON_PPF_STARTUP */
        args->PP_Flags |= AMITHLON_PPF_STARTUP;
        for (i = 0; i < 4; ++i)
            args->PP_Regs[9 + i] = startup[i];
    }
    for (i = 0; i < 8; ++i)
        args->PP_FRegs[i] = farg ? farg[i] : 0;
    if (RunPPC(args) != PPERR_SUCCESS)
        result = 0;
    else
        result = args->PP_Regs[0];
    if (f)
        *f = args->PP_FRegs[0];
    FreeVec32(args);
    return result;
}

static ULONG run(struct ElfObject *o, const ULONG *arg, const double *farg, double *f, const ULONG *startup)
{
    return o ? run_at(o->entry, o->sda_base, arg, farg, f, startup, FALSE) : 0;
}

static ULONG PPCRunObject(struct ElfObject *o R(a0), APTR message R(a1))
{
    ULONG arg[8] = {(ULONG)message};

    return run(o, arg, 0, 0, 0);
}

static ULONG PPCRunKernelObject(struct ElfObject *o R(a0), struct ModuleArgs *m R(a1))
{
    return m ? run(o, m->Arg, m->FArg, 0, 0) : run(o, 0, 0, 0, 0);
}

/* PPCRunKernelObjectFPU returns a DOUBLE in d0:d1: the C half returns the
 * high long and leaves the low one in fpu_low. */
static ULONG fpu_low;

ULONG run_kernel_fpu(struct ElfObject *o R(a0), struct ModuleArgs *m R(a1))
{
    union {
        double d;
        ULONG l[2];
    } f;

    f.d = 0;
    run(o, m ? m->Arg : 0, m ? m->FArg : 0, &f.d, 0);
    fpu_low = f.l[1];
    return f.l[0];
}

ULONG PPCRunKernelObjectFPU(struct ElfObject *o R(a0), struct ModuleArgs *m R(a1));
__asm__(
    "    .text\n"
    "    .even\n"
    "_PPCRunKernelObjectFPU:\n"
    "    jsr     _run_kernel_fpu\n"
    "    move.l  _fpu_low,%d1\n"
    "    rts\n");

/* A PowerUp task, as PPCCreateTask makes it: its "TaskObject" */
struct powerup_task {
    struct MinNode node;
    char name[64];
    struct ElfObject *object;
    struct Process *process;    /* its 68k mirror */
    struct Task *parent;
    ULONG arg[8];
    ULONG startup[4];           /* PPCTASKTAG_STARTUP_MSG, _MSGDATA, _MSGLENGTH, _MSGID */
    BOOL msgport;               /* PPCTASKTAG_MSGPORT */
    ULONG result;
    BYTE started_signal;
    volatile UBYTE done;
    LONG priority;
    ULONG stack_size;
    ULONG pc, sda;              /* where it starts: the object's entry, or a thread's */
};

/* From amithlon-ppc, in a2 of PPCCreateTask, when the PPC's PPCCreateTask has a
 * pc: a thread of the calling task's object (as ppclibemu's struct PPCThread) */
#define THREAD_MAGIC 0x54485244ul      /* 'THRD' */
struct thread_start {
    ULONG magic, pc, sda;
};
static struct MinList tasks;
static struct powerup_task *starting;     /* for task_main; under create_lock */
static struct SignalSemaphore create_lock;

static void task_main(void)
{
    struct powerup_task *t;

    t = starting;
    Signal(t->parent, 1ul << t->started_signal);
    t->result = run_at(t->pc, t->sda, t->arg, 0, 0, t->startup[0] || t->startup[1] ? t->startup : 0, t->msgport);
    /* PowerUp: the startup message goes back to its reply port when the task ends;
     * that is how its creator learns of the end (ppclibemu's threadtest, msgtest) */
    if (t->startup[0])
        kernel(POWERUP_PPCReplyMessage, t->startup[0], 0, 0, 0, 0, 0);
    Forbid();
    t->done = 1;
    t->process = 0;
    Permit();
}

static APTR PPCCreateTask(struct ElfObject *o R(a0), struct TagItem *tags R(a1),
                          const struct thread_start *thread R(a2))
{
    struct powerup_task *t;
    ULONG *error = (ULONG *)tag_data(PPCTASKTAG_ERROR, 0, tags);
    struct TagItem *list = tags, *tag;
    ULONG i;

    if (thread && thread->magic != THREAD_MAGIC)
        thread = 0;     /* a 68k caller: a2 is nothing */
    if (!o)
        o = (struct ElfObject *)tag_data(PPCTASKTAG_ELFOBJECT, 0, tags);
    if (!o && !thread) {
        if (error)
            *error = ERROR_NOPC;
        return 0;
    }
    t = AllocVec(sizeof(*t), MEMF_PUBLIC | MEMF_CLEAR);
    if (!t) {
        if (error)
            *error = ERROR_MEMORY;
        return 0;
    }
    t->object = o;
    t->pc = thread ? thread->pc : o->entry;
    t->sda = thread ? thread->sda : o->sda_base;
    copy_name(t->name, (const char *)tag_data(PPCTASKTAG_NAME, o ? (ULONG)o->name : (ULONG)"thread", tags),
              sizeof(t->name));
    while ((tag = next_tag(&list)))
        if (tag->ti_Tag >= PPCTASKTAG_ARG1 && tag->ti_Tag < PPCTASKTAG_ARG1 + 8)
            t->arg[tag->ti_Tag - PPCTASKTAG_ARG1] = tag->ti_Data;
    t->priority = (LONG)tag_data(PPCTASKTAG_PRIORITY, 0, tags);
    t->stack_size = tag_data(PPCTASKTAG_STACKSIZE, 8192, tags);
    for (i = 0; i < 4; ++i)
        t->startup[i] = tag_data(0x80020015ul + i, 0, tags);   /* PPCTASKTAG_STARTUP_MSG... */
    t->msgport = tag_data(0x80020014ul, 0, tags) != 0;         /* PPCTASKTAG_MSGPORT */
    if (error)
        *error = ERROR_OK;

    if (tag_present(PPCTASKTAG_WAITFINISH, tags) && tag_data(PPCTASKTAG_WAITFINISH, 0, tags)) {
        ULONG result;

        t->process = (struct Process *)FindTask(0);
        ObtainSemaphore(&lock);
        AddTail((struct List *)&tasks, (struct Node *)t);
        ReleaseSemaphore(&lock);
        result = run_at(t->pc, t->sda, t->arg, 0, 0, t->startup[0] || t->startup[1] ? t->startup : 0, t->msgport);
        ObtainSemaphore(&lock);
        Remove((struct Node *)t);
        ReleaseSemaphore(&lock);
        FreeVec(t);
        return (APTR)result;
    }

    t->parent = FindTask(0);
    t->started_signal = AllocSignal(-1);
    if (t->started_signal < 0) {
        FreeVec(t);
        return 0;
    }
    SetSignal(0, 1ul << t->started_signal);
    ObtainSemaphore(&lock);
    AddTail((struct List *)&tasks, (struct Node *)t);
    ReleaseSemaphore(&lock);
    ObtainSemaphore(&create_lock);
    starting = t;
    t->process = CreateNewProcTags(NP_Entry, (ULONG)task_main, NP_Name, (ULONG)t->name, NP_Priority,
                                   t->priority, NP_StackSize, 16384, NP_Output, (ULONG)Output(),
                                   NP_CloseOutput, FALSE, NP_Input, (ULONG)Input(), NP_CloseInput, FALSE, TAG_DONE);
    if (t->process)
        Wait(1ul << t->started_signal);
    ReleaseSemaphore(&create_lock);
    FreeSignal(t->started_signal);
    if (!t->process && !t->done) {
        ObtainSemaphore(&lock);
        Remove((struct Node *)t);
        ReleaseSemaphore(&lock);
        FreeVec(t);
        if (error)
            *error = ERROR_MEMORY;
        return 0;
    }
    return t;
}

static struct powerup_task *known_task(APTR task)
{
    struct powerup_task *t;

    for (t = (struct powerup_task *)tasks.mlh_Head; t->node.mln_Succ; t = (struct powerup_task *)t->node.mln_Succ)
        if (t == task)
            return t;
    return 0;
}

/* Ends a task object; a task that still runs is asked to stop (CTRL-C) */
static BOOL PPCDeleteTask(APTR task R(a0))
{
    struct powerup_task *t;

    ObtainSemaphore(&lock);
    t = known_task(task);
    if (t && !t->done) {
        if (t->process)
            SignalPPC(t->process, SIGBREAKF_CTRL_C);
        ReleaseSemaphore(&lock);
        return FALSE;
    }
    if (t)
        Remove((struct Node *)t);
    ReleaseSemaphore(&lock);
    FreeVec(t);
    return t != 0;
}

static void PPCSignalTask(APTR task R(a0), ULONG signals R(d0))
{
    struct powerup_task *t;

    ObtainSemaphore(&lock);
    t = known_task(task);
    if (t && t->process)
        SignalPPC(t->process, signals);
    ReleaseSemaphore(&lock);
}

static APTR PPCFindTask(const char *wanted R(a0))
{
    struct powerup_task *t, *found = 0;

    ObtainSemaphore(&lock);
    for (t = (struct powerup_task *)tasks.mlh_Head; t->node.mln_Succ; t = (struct powerup_task *)t->node.mln_Succ)
        /* a task is named after its object, which keeps the file part of the
         * path it was loaded from; ppclibemu names it with the whole path */
        if (!wanted || same(t->name, wanted) || same(t->name, (const char *)FilePart((STRPTR)wanted))) {
            found = t;
            break;
        }
    ReleaseSemaphore(&lock);
    return found;
}

static APTR PPCFindTaskObject(APTR task R(a0))
{
    struct powerup_task *t;

    ObtainSemaphore(&lock);
    t = known_task(task);
    ReleaseSemaphore(&lock);
    return t ? t->object : 0;
}

static ULONG PPCGetTaskAttrs(APTR task R(a0), struct TagItem *tags R(a1))
{
    struct powerup_task *t;
    struct TagItem *tag;
    ULONG result = 0;

    ObtainSemaphore(&lock);
    t = known_task(task);
    if (t && (tag = next_tag(&tags))) {
        switch (tag->ti_Tag) {
        case PPCTASKINFOTAG_NAME: result = (ULONG)t->name; break;
        case PPCTASKINFOTAG_PRIORITY: result = (ULONG)t->priority; break;
        case PPCTASKINFOTAG_STACKSIZE: result = t->stack_size; break;
        case PPCTASKINFOTAG_STATE: result = t->done ? 0 : 1; break;
        case PPCTASKINFOTAG_TASK: result = (ULONG)t; break;
        case PPCTASKINFOTAG_ELFOBJECT: result = (ULONG)t->object; break;
        }
    }
    ReleaseSemaphore(&lock);
    return result;
}

static ULONG PPCSetTaskAttrs(APTR task R(a0), struct TagItem *tags R(a1))
{
    return 0;
}

static ULONG info(ULONG tag)
{
    switch (tag) {
    case PPCINFOTAG_CPU: return 9;                 /* CPU_604E */
    case PPCINFOTAG_CPUCOUNT: return 1;
    case PPCINFOTAG_CPUCLOCK: return 200;          /* in MHz, as PowerUp reports it */
    case PPCINFOTAG_CPUREV: return 0x0202;
    case PPCINFOTAG_CPUPLL: return 0;
    case PPCINFOTAG_CPUBUSCLOCK: return 66;
    }
    return 0;
}

static ULONG PPCGetAttrs(struct TagItem *tags R(a0))
{
    struct TagItem *tag = next_tag(&tags);

    return tag ? info(tag->ti_Tag) : 0;
}

static ULONG PPCSetAttrs(struct TagItem *tags R(a0))
{
    return 0;
}

/* --- memory ----------------------------------------------------------------------------- */

static APTR PPCAllocMem(ULONG size R(d0), ULONG attributes R(d1))
{
    return AllocVec32(size, attributes);
}

static void PPCFreeMem(APTR memory R(a1), ULONG size R(d0))
{
    FreeVec32(memory);
}

static APTR PPCAllocVec(ULONG size R(d0), ULONG attributes R(d1))
{
    return AllocVec32(size, attributes);
}

static void PPCFreeVec(APTR memory R(a1))
{
    FreeVec32(memory);
}

static APTR PPCCreatePool(ULONG flags R(d0), ULONG puddle R(d1), ULONG threshold R(d2))
{
    return CreatePool(flags, puddle, threshold);
}

static void PPCDeletePool(APTR pool R(a0))
{
    if (pool)
        DeletePool(pool);
}

static APTR PPCAllocPooled(APTR pool R(a0), ULONG size R(d0))
{
    return AllocPooled(pool, size);
}

static void PPCFreePooled(APTR pool R(a0), APTR memory R(a1), ULONG size R(d0))
{
    FreePooled(pool, memory, size);
}

static APTR PPCAllocVecPooled(APTR pool R(a0), ULONG size R(d0))
{
    ULONG *m = AllocPooled(pool, size + 8);

    if (!m)
        return 0;
    m[0] = size + 8;
    return m + 2;
}

static void PPCFreeVecPooled(APTR pool R(a0), APTR memory R(a1))
{
    if (memory)
        FreePooled(pool, (ULONG *)memory - 2, ((ULONG *)memory)[-2]);
}

static ULONG PPCReadLong(ULONG *address R(a0)) { return *(volatile ULONG *)address; }
static void PPCWriteLong(ULONG *address R(a0), ULONG value R(d0)) { *(volatile ULONG *)address = value; }
static ULONG PPCReadWord(UWORD *address R(a0)) { return *(volatile UWORD *)address; }
static void PPCWriteWord(UWORD *address R(a0), ULONG value R(d0)) { *(volatile UWORD *)address = (UWORD)value; }
static ULONG PPCReadByte(UBYTE *address R(a0)) { return *(volatile UBYTE *)address; }
static void PPCWriteByte(UBYTE *address R(a0), ULONG value R(d0)) { *(volatile UBYTE *)address = (UBYTE)value; }

/* One memory: only the 68k's caches matter. */
static void PPCCacheClearE(APTR address R(a0), ULONG length R(d0), ULONG caches R(d1))
{
    CacheClearE(address, length, caches);
}

/* --- symbols and libraries --------------------------------------------------------------- */

static ULONG call_hook(struct PPCHook *h, APTR object, APTR message)
{
    register ULONG result __asm("d0");
    register struct PPCHook *a0 __asm("a0") = h;
    register APTR a2 __asm("a2") = object;
    register APTR a1 __asm("a1") = message;
    register ULONG (*entry)(void) __asm("a3") = h->h_Entry;

    __asm volatile("jsr (%4)"
                   : "=r"(result), "+r"(a0), "+r"(a1)
                   : "r"(a2), "r"(entry)
                   : "d1", "cc", "memory");
    return result;
}

/* A symbol's description, as ppclibemu gives it (section and file
 * symbols included, not those of types from STT_FILE on). */
static BOOL symbol_info(struct ElfObject *o, ULONG k, struct PPCObjectInfo *i)
{
    struct elf_symbol *s = &o->symbols[k];
    ULONG type = s->info & 15;

    if (type >= STT_FILE)
        return FALSE;
    i->Type = type == STT_SECTION ? PPCELFINFOTYPE_SECTION : PPCELFINFOTYPE_SYMBOL;
    if (s->shndx == SHN_COMMON)
        i->Type = PPCELFINFOTYPE_COMSYMBOL;
    i->Address = s->shndx == SHN_UNDEF ? s->value : symbol_value(o, k);
    i->Name = (char *)symbol_name(o, s);
    i->SubType = type;
    i->Binding = s->info >> 4;
    i->Size = s->size;
    return TRUE;
}

/* One object: with a hook, every symbol to it; without, the symbol of the
 * name in Name, or (Name 0) the one whose range holds Address. */
static BOOL scan_object(struct ElfObject *o, struct PPCObjectInfo *i, struct PPCHook *hook)
{
    ULONG address = i->Address, k;
    const char *name = i->Name;

    if (!o->symbols)
        return FALSE;
    for (k = 1; k < o->symbol_count; ++k) {
        if (!symbol_info(o, k, i))
            continue;
        if (hook) {
            call_hook(hook, o, i);
            continue;
        }
        if (name ? same(i->Name, name)
                 : i->Size ? address >= i->Address && address < i->Address + i->Size : address == i->Address)
            return TRUE;
    }
    if (!hook) {
        i->Address = address;
        i->Name = (char *)name;
    }
    return FALSE;
}

/* PPCELFINFOTAG_NAME gives the object's name; GLOBAL searches every
 * object; SCANSYMBOLHOOK gives every symbol to a hook. RELOC (the
 * relocations, as symbols) is not kept after loading: nothing is found. */
static ULONG PPCGetObjectAttrs(struct ElfObject *o R(a0), struct PPCObjectInfo *i R(a1), struct TagItem *tags R(a2))
{
    struct TagItem *list = tags, *t;
    struct PPCHook *hook = 0;
    BOOL global = FALSE, reloc = FALSE, found = FALSE;

    while ((t = next_tag(&list)) != 0) {
        if (t->ti_Tag == PPCELFINFOTAG_NAME && o)
            return (ULONG)o->name;
        if (t->ti_Tag == PPCELFINFOTAG_GLOBAL)
            global = t->ti_Data != 0;
        else if (t->ti_Tag == PPCELFINFOTAG_RELOC)
            reloc = t->ti_Data != 0;
        else if (t->ti_Tag == PPCELFINFOTAG_SCANSYMBOLHOOK)
            hook = (struct PPCHook *)t->ti_Data;
    }
    if (!i || reloc)
        return hook != 0;
    if (o && !global)
        found = scan_object(o, i, hook);
    else {
        struct ElfObject *each;

        ObtainSemaphore(&lock);
        for (each = (struct ElfObject *)objects.mlh_Head; each->node.mln_Succ && (hook || !found);
             each = (struct ElfObject *)each->node.mln_Succ)
            found = scan_object(each, i, hook);
        ReleaseSemaphore(&lock);
    }
    return hook ? TRUE : found;
}

static APTR PPCOpenLibrary(const char *path R(a0), struct TagItem *tags R(a1))
{
    struct ElfObject *o;
    const char *file = (const char *)FilePart((STRPTR)path);

    ObtainSemaphore(&lock);
    for (o = (struct ElfObject *)objects.mlh_Head; o->node.mln_Succ; o = (struct ElfObject *)o->node.mln_Succ)
        if (o->opens && same(o->name, file)) {
            o->opens++;
            ReleaseSemaphore(&lock);
            return o;
        }
    ReleaseSemaphore(&lock);
    o = load_named(path);
    if (!o) {
        char libs[128] = "LIBS:";

        copy_name(libs + 5, path, sizeof(libs) - 5);
        o = load_named(libs);
    }
    if (o)
        o->opens = 1;
    return add_object(o);
}

static void PPCCloseLibrary(struct ElfObject *o R(a0))
{
    if (o && o->opens && --o->opens == 0)
        PPCUnLoadObject(o);
}

static APTR PPCGetLibSymbol(struct ElfObject *o R(a0), const char *symbol R(a1))
{
    LONG n = o && o->symbols ? find_symbol(o, symbol) : -1;

    return n < 0 ? 0 : (APTR)symbol_value(o, (ULONG)n);
}

/* --- the library ------------------------------------------------------------------------- */

static ULONG LibNull(void)
{
    return 0;
}

static struct Library *LibOpen(struct PPCLibBase *b R(a6))
{
    if (!PowerPCBase) {
        PowerPCBase = OpenLibrary("powerpc.library", 15);
        if (!PowerPCBase)
            return 0;
        DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
        /* amithlon-ppc finds us there, for PPCCreateTask and the loader on the PPC side */
        *(struct Library **)((UBYTE *)PowerPCBase + AMITHLON_PPC_BASE_PPCLIB) = &b->library;
    }
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static BPTR expunge(struct PPCLibBase *b)
{
    BPTR segments = b->segments;

    b->library.lib_Flags |= LIBF_DELEXP;
    if (b->library.lib_OpenCnt || objects.mlh_TailPred != (struct MinNode *)&objects ||
        tasks.mlh_TailPred != (struct MinNode *)&tasks)
        return 0;
    Remove(&b->library.lib_Node);
    if (PowerPCBase) {
        *(struct Library **)((UBYTE *)PowerPCBase + AMITHLON_PPC_BASE_PPCLIB) = 0;
        CloseLibrary(PowerPCBase);
    }
    if (DOSBase)
        CloseLibrary(&DOSBase->dl_lib);
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct PPCLibBase *b R(a6))
{
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct PPCLibBase *b R(a6))
{
    return expunge(b);
}

/* --- ports and messages, on the 68k side ------------------------------------------------- */

/* The ports are amithlon-ppc's, shared with the PPC side; a port made
 * here belongs to the calling task, which gets a signal of its own for
 * it. The structures: include/amithlon_ppc.h (AMITHLON_PU_*). */

static APTR PPCCreatePort(struct TagItem *tags R(a0))
{
    BYTE s = AllocSignal(-1);
    ULONG port;

    if (s < 0) {
        ULONG *error = (ULONG *)tag_data(0x80024001ul, 0, tags);

        if (error)
            *error = 2;     /* PPCPORTERROR_SIGNAL */
        return 0;
    }
    port = kernel(POWERUP_PPCCreatePort, (ULONG)tags, (ULONG)s, 0, 0, 0, 0);
    if (!port)
        FreeSignal(s);
    return (APTR)port;
}

static ULONG PPCDeletePort(APTR port R(a0))
{
    ULONG signal, owner;

    if (!port)
        return 0;
    owner = *(volatile ULONG *)((UBYTE *)port + AMITHLON_PU_PORT_OWNER68K);
    signal = *(volatile ULONG *)((UBYTE *)port + AMITHLON_PU_PORT_SIGNAL);
    if (!kernel(POWERUP_PPCDeletePort, (ULONG)port, 0, 0, 0, 0, 0))
        return 0;
    if (owner == (ULONG)FindTask(0))
        FreeSignal((BYTE)signal);
    return 1;
}

static APTR PPCObtainPort(struct TagItem *tags R(a0))
{
    return (APTR)kernel(POWERUP_PPCObtainPort, (ULONG)tags, 0, 0, 0, 0, 0);
}

static ULONG PPCReleasePort(APTR port R(a0))
{
    return kernel(POWERUP_PPCReleasePort, (ULONG)port, 0, 0, 0, 0, 0);
}

static APTR PPCCreateMessage(APTR reply_port R(a0), ULONG length R(d0))
{
    return (APTR)kernel(POWERUP_PPCCreateMessage, (ULONG)reply_port, length, 0, 0, 0, 0);
}

static void PPCDeleteMessage(APTR message R(a0))
{
    kernel(POWERUP_PPCDeleteMessage, (ULONG)message, 0, 0, 0, 0, 0);
}

static ULONG PPCGetMessageAttr(APTR message R(a0), ULONG attribute R(d0))
{
    return kernel(POWERUP_PPCGetMessageAttr, (ULONG)message, attribute, 0, 0, 0, 0);
}

static APTR PPCGetMessage(APTR port R(a0))
{
    return (APTR)kernel(POWERUP_PPCGetMessage, (ULONG)port, 0, 0, 0, 0, 0);
}

static ULONG PPCReplyMessage(APTR message R(a0))
{
    return kernel(POWERUP_PPCReplyMessage, (ULONG)message, 0, 0, 0, 0, 0);
}

static ULONG PPCSendMessage(APTR port R(a0), APTR message R(a1), APTR data R(a2), ULONG length R(d0),
                            ULONG id R(d1))
{
    return kernel(POWERUP_PPCSendMessage, (ULONG)port, (ULONG)message, (ULONG)data, length, id, 0);
}

static int port_empty(APTR port)
{
    struct List *list = port;

    return ((volatile struct Node *)list->lh_Head)->ln_Succ == 0;
}

/* Until there is a message; it stays in the port. Only the owner waits. */
static APTR PPCWaitPort(APTR port R(a0))
{
    ULONG signal;

    if (!port)
        return 0;
    signal = *(volatile ULONG *)((UBYTE *)port + AMITHLON_PU_PORT_SIGNAL);
    while (port_empty(port))
        Wait(1ul << signal);
    return ((struct List *)port)->lh_Head;
}

static APTR PPCCreatePortList(APTR *ports R(a0), ULONG signals R(d0))
{
    return (APTR)kernel(POWERUP_PPCCreatePortList, (ULONG)ports, signals, 0, 0, 0, 0);
}

static void PPCDeletePortList(APTR list R(a0))
{
    kernel(POWERUP_PPCDeletePortList, (ULONG)list, 0, 0, 0, 0, 0);
}

static ULONG PPCAddPortList(APTR list R(a0), APTR port R(a1))
{
    return kernel(POWERUP_PPCAddPortList, (ULONG)list, (ULONG)port, 0, 0, 0, 0);
}

static void PPCRemPortList(APTR list R(a0), APTR port R(a1))
{
    kernel(POWERUP_PPCRemPortList, (ULONG)list, (ULONG)port, 0, 0, 0, 0);
}

/* A port of the list with a message, or 0 when only one of the extended
 * signals came. RECEIVEDSIGNALS (list[31]) is what came during this wait,
 * the signal bits of the ports with a message included, as ppclibemu has it:
 * it starts at 0 for every wait. */
static APTR PPCWaitPortList(ULONG *list R(a0))
{
    ULONG mask, port, got;

    list[31] = 0;
    for (;;) {
        port = kernel(POWERUP_PPCWaitPortList, (ULONG)list, 0, 0, 0, 0, &mask);
        if (port) {
            list[31] |= 1ul << *(ULONG *)(port + AMITHLON_PU_PORT_SIGNAL);
            return (APTR)port;
        }
        got = Wait(mask | list[32]);
        list[31] |= got;
        if (got & list[32]) {
            port = kernel(POWERUP_PPCWaitPortList, (ULONG)list, 0, 0, 0, 0, &mask);
            if (port)
                list[31] |= 1ul << *(ULONG *)(port + AMITHLON_PU_PORT_SIGNAL);
            return (APTR)port;
        }
    }
}

static ULONG PPCGetPortListAttr(APTR list R(a0), ULONG attribute R(d0))
{
    return kernel(POWERUP_PPCGetPortListAttr, (ULONG)list, attribute, 0, 0, 0, 0);
}

static void PPCSetPortListAttr(APTR list R(a0), ULONG attribute R(d0), ULONG value R(d1))
{
    kernel(POWERUP_PPCSetPortListAttr, (ULONG)list, attribute, value, 0, 0, 0);
}

static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull,
    PPCLoadObject,          /*  -30 */
    PPCUnLoadObject,        /*  -36 */
    PPCRunObject,           /*  -42 */
    PPCAllocMem,            /*  -48 */
    PPCFreeMem,             /*  -54 */
    PPCAllocVec,            /*  -60 */
    PPCFreeVec,             /*  -66 */
    LibNull,                /*  -72 private1 */
    LibNull,                /*  -78 private2 */
    PPCCreateTask,          /*  -84 */
    PPCDeleteTask,          /*  -90 */
    PPCSignalTask,          /*  -96 */
    PPCFindTask,            /* -102 */
    LibNull,                /* -108 private3 */
    PPCRunKernelObject,     /* -114 */
    LibNull,                /* -120 private4 */
    LibNull,                /* -126 private5 */
    PPCGetTaskAttrs,        /* -132 */
    PPCGetAttrs,            /* -138 */
    PPCFindTaskObject,      /* -144 */
    PPCRunKernelObjectFPU,  /* -150 */
    PPCReadLong,            /* -156 */
    PPCWriteLong,           /* -162 */
    LibNull,                /* -168 private6 */
    LibNull,                /* -174 private7 */
    LibNull,                /* -180 PPCStartTask: tasks start at once here */
    LibNull,                /* -186 PPCStopTask */
    PPCSetTaskAttrs,        /* -192 */
    PPCGetObjectAttrs,      /* -198 */
    PPCWriteLong,           /* -204 PPCWriteLongFlush */
    PPCReadWord,            /* -210 */
    PPCWriteWord,           /* -216 */
    PPCReadByte,            /* -222 */
    PPCWriteByte,           /* -228 */
    PPCCreatePool,          /* -234 */
    PPCDeletePool,          /* -240 */
    PPCAllocPooled,         /* -246 */
    PPCFreePooled,          /* -252 */
    PPCAllocVecPooled,      /* -258 */
    PPCFreeVecPooled,       /* -264 */
    PPCCreatePort,          /* -270 */
    PPCDeletePort,          /* -276 */
    PPCObtainPort,          /* -282 */
    PPCReleasePort,         /* -288 */
    PPCCreateMessage,       /* -294 */
    PPCDeleteMessage,       /* -300 */
    PPCGetMessageAttr,      /* -306 */
    PPCGetMessage,          /* -312 */
    LibNull,                /* -318 private8 */
    PPCReplyMessage,        /* -324 */
    PPCSendMessage,         /* -330 */
    PPCWaitPort,            /* -336 */
    PPCCacheClearE,         /* -342 */
    PPCCacheClearE,         /* -348 PPCCacheInvalidE */
    LibNull,                /* -354 private9 */
    LibNull,                /* -360 private10 */
    PPCCreatePortList,      /* -366 */
    PPCDeletePortList,      /* -372 */
    PPCAddPortList,         /* -378 */
    PPCRemPortList,         /* -384 */
    PPCWaitPortList,        /* -390 */
    PPCGetPortListAttr,     /* -396 */
    PPCSetPortListAttr,     /* -402 */
    PPCLoadObjectTagList,   /* -408 */
    PPCSetAttrs,            /* -414 */
    LibNull,                /* -420 private11 */
    LibNull,                /* -426 private12 */
    PPCCacheClearE,         /* -432 PPCCacheTrashE */
    PPCOpenLibrary,         /* -438 */
    PPCCloseLibrary,        /* -444 */
    PPCGetLibSymbol,        /* -450 */
    LibNull,                /* -456 private13 */
    (APTR)-1,
};
_Static_assert(sizeof(functions) / sizeof(functions[0]) == 4 + (456 - 30) / 6 + 1 + 1, "the jump table's layout");

static struct Library *LibInit(struct PPCLibBase *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
{
    SysBase = exec;
    base = b;
    b->segments = segments;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = VERSION;
    b->library.lib_Revision = REVISION;
    b->library.lib_IdString = (APTR)id;
    InitSemaphore(&lock);
    InitSemaphore(&create_lock);
    objects.mlh_Head = (struct MinNode *)&objects.mlh_Tail;
    objects.mlh_TailPred = (struct MinNode *)&objects.mlh_Head;
    tasks.mlh_Head = (struct MinNode *)&tasks.mlh_Tail;
    tasks.mlh_TailPred = (struct MinNode *)&tasks.mlh_Head;
    return &b->library;
}

static const ULONG init_table[4] = {sizeof(struct PPCLibBase), (ULONG)functions, 0, (ULONG)LibInit};

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
