/* SPDX-License-Identifier: MIT */
/* The PPC half of powerup_test: a PowerUp program, an ELF object (ld -r)
 * that calls the kernel by name, as programs of the SAS/C PPC and GCC
 * PowerUp toolchains do. Its data, bss and a common symbol make the loader
 * relocate (ADDR16_HA/LO, ADDR32, REL24 to the trampolines).
 *
 * _start(what, x, y, f) does test "what"; powerup_test.c checks the results
 * (9 crashes on purpose). */

struct Caos {
    long offset;                /* caos_Un: an LVO, or a 68k function */
    unsigned long m68k_cache_mode, m68k_start, m68k_length;
    unsigned long ppc_cache_mode, ppc_start, ppc_length;
    unsigned long d[8], a[6];
    unsigned long a6;
};

unsigned long PPCCallOS(struct Caos *caos);
int PPCsprintf(char *to, const char *format, ...);
int PPCprintf(const char *format, ...);
void *PPCAllocVec(unsigned long size, unsigned long attributes);
void PPCFreeVec(void *memory);
void PPCNewList(void *list);
void PPCAddTail(void *list, void *node);
void *PPCRemHead(void *list);
unsigned long long PPCMulu64(unsigned long long a, unsigned long long b);
unsigned long long PPCDivu64(unsigned long long a, unsigned long long b);
unsigned long PPCWait(unsigned long signals);
void PPCSignal(void *task, unsigned long signals);
unsigned long PPCReadLong(void *address);
unsigned long PPCGetAttr(unsigned long tag);
unsigned long PPCGetTaskAttr(unsigned long tag);
void *PPCObtainPort(void *tags);
unsigned long PPCReleasePort(void *port);
void *PPCCreatePort(void *tags);
unsigned long PPCDeletePort(void *port);
void *PPCCreateMessage(void *reply_port, unsigned long length);
void PPCDeleteMessage(void *message);
unsigned long PPCSendMessage(void *port, void *message, void *data, unsigned long length, unsigned long id);
void *PPCWaitPort(void *port);
void *PPCGetMessage(void *port);
unsigned long PPCReplyMessage(void *message);
unsigned long PPCGetMessageAttr(void *message, unsigned long attribute);
unsigned long strlen(const char *s);
int strcmp(const char *a, const char *b);

#define MEMF_PUBLIC 1ul
#define MEMF_CLEAR 0x10000ul
#define SIGBREAKF_CTRL_D (1ul << 13)
#define SIGBREAKF_CTRL_F (1ul << 15)
#define SIGBREAKF_CTRL_C (1ul << 12)
#define SIGBREAKF_CTRL_E (1ul << 14)
#define PPCINFOTAG_CPU 0x8001f001ul
#define PPCPORTTAG_NAME 0x80024000ul
#define PPCMSGTAG_MSGID 0x80025002ul
#define PPCMSGTAG_MSGTYPE 0x80025003ul

static int counter = 5;
static char buffer[64];
static const char *const words[] = {"abc", "def"};    /* ADDR32 relocations in .data */
int common_thing;                                       /* -fcommon: SHN_COMMON */

static unsigned long check_memory(void)
{
    unsigned char *p = PPCAllocVec(256, MEMF_PUBLIC | MEMF_CLEAR);
    unsigned long list[3], *node = (unsigned long *)(p + 64), ok = 1;
    unsigned long long big;

    if (!p)
        return 2;
    for (int i = 0; i < 256; ++i)
        if (p[i])
            ok = 3;
    if (((unsigned long)p & 31) != 0)
        ok = 4;
    PPCNewList(list);
    PPCAddTail(list, node);
    if (PPCRemHead(list) != node || PPCRemHead(list) != 0)
        ok = 5;
    PPCFreeVec(p);
    big = PPCMulu64(0x12345678ull, 0x100000ull);
    if (big != 0x12345678ull << 20)
        ok = 6;
    if (PPCDivu64(big, 0x1000ull) != 0x12345678ull << 8)
        ok = 7;
    if (strlen("powerup") != 7 || strcmp(words[1], "def") != 0)
        ok = 8;
    return ok;
}

unsigned long _start(unsigned long what, unsigned long x, unsigned long y, double f)
{
    switch (what) {
    case 0:
        return x * 3 + (unsigned long)counter++;
    case 1: {
        unsigned long n = (unsigned long)PPCsprintf(buffer, "%s %d %x %5.2f", words[0], -42, 0xbeef, 2.5);

        for (unsigned long i = 0; i <= n; ++i)
            ((char *)y)[i] = buffer[i];
        return n;
    }
    case 2: {
        struct Caos caos;

        for (int i = 0; i < 8; ++i)
            caos.d[i] = 0;
        for (int i = 0; i < 6; ++i)
            caos.a[i] = 0;
        caos.offset = -294;                         /* exec FindTask(a1 = 0) */
        caos.m68k_cache_mode = caos.ppc_cache_mode = 1;
        caos.m68k_start = caos.ppc_start = caos.m68k_length = caos.ppc_length = 0;
        caos.a6 = PPCReadLong((void *)4);
        return PPCCallOS(&caos);
    }
    case 3:
        return check_memory();
    case 4:
        return (unsigned long)PPCprintf("powerup_test: PPCprintf from the PPC: %d %s %.3f\n", 7, "ok", 0.125);
    case 5: {
        double d = f * 1.5;

        __asm__ volatile("fmr 1,%0" : : "f"(d) : "fr1");
        return 0;
    }
    case 6:
        PPCWait(SIGBREAKF_CTRL_D);
        PPCSignal((void *)x, SIGBREAKF_CTRL_F);
        return 0x60;
    case 9:
        /* a crash, for the exception hooks: a load from x, outside memory */
        return *(volatile unsigned long *)x;
    case 10:
        return PPCGetTaskAttr(x);
    case 11: {
        /* waits at its own port (PPCTASKTAG_MSGPORT) for a message, then signals y */
        void *port = (void *)PPCGetTaskAttr(0x80020014ul), *m;
        unsigned long id;

        if (!port)
            return 0;
        PPCWaitPort(port);
        m = PPCGetMessage(port);
        id = PPCGetMessageAttr(m, PPCMSGTAG_MSGID);
        PPCReplyMessage(m);
        PPCSignal((void *)y, id == 0x4321 ? SIGBREAKF_CTRL_E : SIGBREAKF_CTRL_C);
        return id;
    }
    case 7:
        common_thing = (int)x;
        return (unsigned long)common_thing + PPCGetAttr(PPCINFOTAG_CPU);
    case 8: {
        /* to the 68k's port named x, and its reply back; then signal y */
        unsigned long tags[] = {PPCPORTTAG_NAME, x, 0, 0};
        void *port = PPCObtainPort(tags), *reply, *m, *r;
        unsigned long ok = 0;

        if (port) {
            reply = PPCCreatePort(0);
            m = reply ? PPCCreateMessage(reply, 0) : 0;
            if (m && PPCSendMessage(port, m, (void *)0xfeedf00dul, 4, 0x1234)) {
                PPCWaitPort(reply);
                r = PPCGetMessage(reply);
                ok = r == m && PPCGetMessageAttr(r, PPCMSGTAG_MSGTYPE) == 1;
            }
            if (m)
                PPCDeleteMessage(m);
            if (reply)
                PPCDeletePort(reply);
            PPCReleasePort(port);
        }
        PPCSignal((void *)y, ok ? SIGBREAKF_CTRL_E : SIGBREAKF_CTRL_C);
        return ok;
    }
    }
    return 0xdead;
}
