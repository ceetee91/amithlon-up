/* bmtest: opens a 640x480 screen of 32 bits in each byte order that the
 * board offers and allocates bitmaps like the screen's, as PPC demos do
 * (Universe's PowerUp: AllocBitMap(640, 480, 32, ?, screen's bitmap)).
 * Prints what each call gives. */
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/dos.h>
#include <exec/memory.h>
#include <stdio.h>
#include <string.h>

/* cybergraphics.library: the toolchain has no headers for it */
struct Library *CyberGfxBase;
#define CYBRBIDTG_Depth (TAG_USER + 0x50000)
#define CYBRBIDTG_NominalWidth (TAG_USER + 0x50001)
#define CYBRBIDTG_NominalHeight (TAG_USER + 0x50002)
#define CYBRIDATTR_PIXFMT 0x80000001UL
#define CYBRIDATTR_WIDTH 0x80000002UL
#define CYBRIDATTR_HEIGHT 0x80000003UL
#define CYBRIDATTR_DEPTH 0x80000004UL
#define CYBRMATTR_PIXFMT 0x80000004UL
#define PIXFMT_ARGB32 11
#define PIXFMT_BGRA32 12

static ULONG cgx(LONG lvo, ULONG d0, ULONG d1, APTR a0)
{
    register ULONG r_d0 __asm("d0") = d0;
    register ULONG r_d1 __asm("d1") = d1;
    register APTR r_a0 __asm("a0") = a0;
    register struct Library *r_a6 __asm("a6") = CyberGfxBase;
    register LONG r_a1 __asm("a1") = lvo;

    __asm volatile("jsr (%%a6,%%a1.l)"
                   : "+r"(r_d0), "+r"(r_d1), "+r"(r_a0), "+r"(r_a1)
                   : "r"(r_a6)
                   : "cc", "memory");
    return r_d0;
}
#define GetCyberIDAttr(attr, m) cgx(-102, (attr), (m), 0)
#define GetCyberMapAttr(bm, attr) cgx(-96, (attr), 0, (bm))
#define LBMI_BASEADDRESS 0x84001007UL

static ULONG LockBitMapTags(APTR bm, ULONG tag, ...)
{
    register ULONG r_d0 __asm("d0");
    register APTR r_a0 __asm("a0") = bm;
    register APTR r_a1 __asm("a1") = &tag;
    register struct Library *r_a6 __asm("a6") = CyberGfxBase;

    __asm volatile("jsr -168(%%a6)" : "=r"(r_d0), "+r"(r_a0), "+r"(r_a1) : "r"(r_a6) : "d1", "cc", "memory");
    return r_d0;
}

static void UnLockBitMap(ULONG handle)
{
    register ULONG r_a0 __asm("a0") = handle;
    register struct Library *r_a6 __asm("a6") = CyberGfxBase;

    __asm volatile("jsr -174(%%a6)" : "+r"(r_a0) : "r"(r_a6) : "d0", "d1", "a1", "cc", "memory");
}

/* Universe's PowerUp demo: the screen's bitmap locked twice, unlocked
 * once, then FreeBitMap of another bitmap. unlocks: how many unlocks */
static void say(const char *text)
{
    printf("  %s\n", text);
    fflush(stdout);
}

static void lock_test(ULONG mode, int locks, int unlocks)
{
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 32,
                                      SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    struct BitMap *other;
    ULONG base = 0, h1, h2 = 0;

    printf("lock test: %d locks, %d unlocks\n", locks, unlocks);
    fflush(stdout);
    if (!s) {
        say("OpenScreen failed");
        return;
    }
    other = AllocBitMap(640, 480, 32, 0x17, s->RastPort.BitMap);
    h1 = LockBitMapTags(s->RastPort.BitMap, LBMI_BASEADDRESS, (ULONG)&base, TAG_DONE);
    printf("  first lock %08lx, base %08lx\n", (unsigned long)h1, (unsigned long)base);
    fflush(stdout);
    if (locks > 1) {
        h2 = LockBitMapTags(s->RastPort.BitMap, LBMI_BASEADDRESS, (ULONG)&base, TAG_DONE);
        printf("  second lock %08lx\n", (unsigned long)h2);
        fflush(stdout);
    }
    if (h1 && unlocks > 0) {
        UnLockBitMap(h1);
        say("unlocked");
    }
    if (h2 && unlocks > 1) {
        UnLockBitMap(h2);
        say("unlocked again");
    }
    if (other)
        FreeBitMap(other);
    say("FreeBitMap returned");
    CloseScreen(s);
    say("CloseScreen returned");
}

static void try_screen(ULONG mode)
{
    static const ULONG flags[] = {0, BMF_MINPLANES, BMF_DISPLAYABLE, BMF_MINPLANES | BMF_DISPLAYABLE,
                                  BMF_CLEAR | BMF_DISPLAYABLE | BMF_MINPLANES, BMF_INTERLEAVED,
                                  /* BMF_SPECIALFMT with a CGX pixel format in the top byte */
                                  0x80 | (PIXFMT_ARGB32 << 24), 0x80 | (PIXFMT_BGRA32 << 24),
                                  0x93 | (PIXFMT_ARGB32 << 24), 0x93 | (PIXFMT_BGRA32 << 24),
                                  /* Universe's PowerUp demo: 0x00050017 */
                                  0x17, 0x00050017, 0x00050013, 0x00010013, 0x00040013};
    struct Screen *s;
    unsigned int i;

    printf("mode %08lx: depth %lu, pixfmt %lu\n", (unsigned long)mode,
           (unsigned long)GetCyberIDAttr(CYBRIDATTR_DEPTH, mode),
           (unsigned long)GetCyberIDAttr(CYBRIDATTR_PIXFMT, mode));
    s = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 32,
                       SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    if (!s) {
        printf("  OpenScreen failed\n");
        return;
    }
    printf("  screen %p, rp bitmap %p, depth %lu, pixfmt %lu\n", (void *)s, (void *)s->RastPort.BitMap,
           (unsigned long)GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH),
           (unsigned long)GetCyberMapAttr(s->RastPort.BitMap, CYBRMATTR_PIXFMT));
    for (i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
        struct BitMap *with = AllocBitMap(640, 480, 32, flags[i], s->RastPort.BitMap);
        struct BitMap *without = AllocBitMap(640, 480, 32, flags[i], NULL);

        printf("  flags %08lx: with friend %p, without %p\n", (unsigned long)flags[i], (void *)with,
               (void *)without);
        if (with)
            FreeBitMap(with);
        if (without)
            FreeBitMap(without);
    }
    printf("  AvailMem: fast %lu\n", (unsigned long)AvailMem(MEMF_FAST | MEMF_LARGEST));
    CloseScreen(s);
}

/* Universe's second part: LoadRGB32 on a screen whose bitmap is locked */
static void palette_test(ULONG mode)
{
    static ULONG table[1 + 3 * 2 + 1] = {2 << 16 | 0, 0, 0, 0, 0xffffffff, 0xffffffff, 0xffffffff, 0};
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, 320, SA_Height, 240, SA_Depth, 16,
                                      SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    ULONG h;

    if (!s) {
        say("palette test: OpenScreen failed");
        return;
    }
    say("palette test: LoadRGB32 unlocked...");
    LoadRGB32(&s->ViewPort, table);
    say("  returned; locked...");
    h = LockBitMapTags(s->RastPort.BitMap, TAG_DONE);
    LoadRGB32(&s->ViewPort, table);
    say("  returned");
    if (h)
        UnLockBitMap(h);
    CloseScreen(s);
    say("  CloseScreen returned");
}

/* Universe's PowerUp demo, both parts: a 640x480 ARGB screen and a bitmap
 * like it, closed; then a 320x240 16-bit screen, with the first screen's
 * bitmap pointer still used as AllocBitMap's friend and for the lock */
static void universe_test(ULONG first_mode, ULONG second_mode)
{
    static ULONG table[1 + 3 * 2 + 1] = {2 << 16 | 0, 0, 0, 0, 0xffffffff, 0xffffffff, 0xffffffff, 0};
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, first_mode, SA_Width, 640, SA_Height, 480, SA_Depth, 32,
                                      SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    struct BitMap *old_bm, *other;
    ULONG h;

    if (!s) {
        say("universe test: first OpenScreen failed");
        return;
    }
    old_bm = s->RastPort.BitMap;
    other = AllocBitMap(640, 480, 32, 0x17, old_bm);
    h = LockBitMapTags(old_bm, TAG_DONE);
    printf("  first screen %p, bitmap %p, lock %08lx\n", (void *)s, (void *)old_bm, (unsigned long)h);
    fflush(stdout);
    UnLockBitMap(h);
    FreeBitMap(other);
    CloseScreen(s);
    s = OpenScreenTags(NULL, SA_DisplayID, second_mode, SA_Width, 320, SA_Height, 240, SA_Depth, 16, SA_Quiet, TRUE,
                       SA_ShowTitle, FALSE, TAG_DONE);
    if (!s) {
        say("universe test: second OpenScreen failed");
        return;
    }
    printf("  second screen %p, bitmap %p\n", (void *)s, (void *)s->RastPort.BitMap);
    fflush(stdout);
    other = AllocBitMap(320, 960, 16, 0x17, old_bm);
    h = LockBitMapTags(old_bm, TAG_DONE);
    printf("  AllocBitMap with the old friend %p, lock of the old bitmap %08lx; LoadRGB32...\n", (void *)other,
           (unsigned long)h);
    fflush(stdout);
    LoadRGB32(&s->ViewPort, table);
    say("  returned");
    if (h)
        UnLockBitMap(h);
    if (other)
        FreeBitMap(other);
    CloseScreen(s);
    say("  CloseScreen returned");
}

/* Universe's second part: a 320x240 16-bit screen shown from a 320x960
 * bitmap of the program's own through ScrollVPort, page by page.
 * own: 1 for that bitmap, 0 for the screen's own */
static void scroll_test(ULONG mode, int own, int locked)
{
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, 320, SA_Height, 240, SA_Depth, 16,
                                      SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    struct ViewPort *vp;
    struct BitMap *old, *bm = NULL;

    printf("scroll test (%s bitmap)\n", own ? "a 320x960" : "the screen's");
    fflush(stdout);
    if (!s) {
        say("OpenScreen failed");
        return;
    }
    vp = &s->ViewPort;
    old = vp->RasInfo->BitMap;
    if (own) {
        bm = AllocBitMap(320, 960, 16, 0x17, old);
        printf("  bitmap %p\n", (void *)bm);
        fflush(stdout);
        if (!bm) {
            CloseScreen(s);
            return;
        }
        vp->RasInfo->BitMap = bm;
    }
    if (locked) {
        /* as Universe: the screen's bitmap locked over ScrollVPort */
        ULONG h = LockBitMapTags(old, TAG_DONE);

        printf("  screen's bitmap locked: %08lx; ScrollVPort...\n", (unsigned long)h);
        fflush(stdout);
        ScrollVPort(vp);
        say("  returned");
        if (h)
            UnLockBitMap(h);
    }
    for (int page = 0; page < 4; ++page) {
        vp->RasInfo->RyOffset = (WORD)(own ? page * 240 : 0);
        printf("  ScrollVPort, RyOffset %d...\n", vp->RasInfo->RyOffset);
        fflush(stdout);
        ScrollVPort(vp);
        say("  returned");
        Delay(10);
    }
    vp->RasInfo->BitMap = old;
    vp->RasInfo->RyOffset = 0;
    ScrollVPort(vp);
    if (bm)
        FreeBitMap(bm);
    CloseScreen(s);
    say("  CloseScreen returned");
}

/* dbplayer.library 2.0 (DigiBooster Pro modules on AHI), as Universe and
 * demotron++ call it: -30 starts a module (a0 the module in memory, d0 its
 * size, d1 the AHI mode, 0 for AHI's default and -1 for a requester, d2 the
 * mixing frequency, d3 1 to loop), 0 when it plays; -36 stops it. */
static struct Library *DBPlayerBase;

static ULONG db_play(APTR module, ULONG size, ULONG mode, ULONG frequency)
{
    register ULONG r_d0 __asm("d0") = size;
    register ULONG r_d1 __asm("d1") = mode;
    register ULONG r_d2 __asm("d2") = frequency;
    register ULONG r_d3 __asm("d3") = 1;
    register APTR r_a0 __asm("a0") = module;
    register struct Library *r_a6 __asm("a6") = DBPlayerBase;

    __asm volatile("jsr -30(%%a6)"
                   : "+r"(r_d0), "+r"(r_d1), "+r"(r_a0)
                   : "r"(r_d2), "r"(r_d3), "r"(r_a6)
                   : "a1", "cc", "memory");
    return r_d0;
}

static void db_stop(void)
{
    register struct Library *r_a6 __asm("a6") = DBPlayerBase;

    __asm volatile("jsr -36(%%a6)" : : "r"(r_a6) : "d0", "d1", "a0", "a1", "cc", "memory");
}

/* dbplayer's -60: the last value the module set with its sync command */
static ULONG db_sync(void)
{
    register ULONG r_d0 __asm("d0");
    register struct Library *r_a6 __asm("a6") = DBPlayerBase;

    __asm volatile("jsr -60(%%a6)" : "=r"(r_d0) : "r"(r_a6) : "d1", "a0", "a1", "cc", "memory");
    return r_d0;
}

static ULONG sync_seconds;    /* "sync": no scroll test, the sync values for this long */

/* the scroll test while dbplayer plays FILE */
static void music_test(const char *file, ULONG mode)
{
    BPTR fh;
    LONG size;
    APTR module = NULL;
    ULONG result;

    DBPlayerBase = OpenLibrary("dbplayer.library", 0);
    fh = Open(file, MODE_OLDFILE);
    if (!DBPlayerBase || !fh) {
        printf("music test: no dbplayer.library or no %s\n", file);
        if (fh)
            Close(fh);
        if (DBPlayerBase)
            CloseLibrary(DBPlayerBase);
        return;
    }
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    module = AllocVec((ULONG)size, MEMF_PUBLIC);
    if (module && Read(fh, module, size) != size) {
        FreeVec(module);
        module = NULL;
    }
    Close(fh);
    if (!module) {
        say("music test: the module could not be read");
        CloseLibrary(DBPlayerBase);
        return;
    }
    result = db_play(module, (ULONG)size, 0, sync_seconds ? 44100 : 28000);
    printf("music test: %s (%ld bytes) started: %lu\n", file, (long)size, (unsigned long)result);
    fflush(stdout);
    if (sync_seconds) {
        ULONG last = 0xffffffff;

        for (ULONG tick = 0; !result && tick < sync_seconds * 10; ++tick) {
            ULONG value = db_sync();

            if (value != last)
                printf("  %lu.%lu s: sync %lu\n", (unsigned long)(tick / 10), (unsigned long)(tick % 10),
                       (unsigned long)value);
            fflush(stdout);
            last = value;
            Delay(5);
        }
        say("  done");
    } else {
        Delay(100);
        say("  two seconds played");
        scroll_test(mode, 1, 0);
    }
    if (!result)
        db_stop();
    say("  stopped");
    FreeVec(module);
    CloseLibrary(DBPlayerBase);
}

static ULONG hex(const char *c)
{
    ULONG n = 0;

    for (; *c; ++c)
        n = n << 4 | (ULONG)(*c <= '9' ? *c - '0' : (*c | 32) - 'a' + 10);
    return n;
}

/* bmtest MODEID...: AllocBitMap on a screen of each mode (hex);
 * bmtest lockLU MODEID: the lock test with L locks and U unlocks */
int main(int argc, char **argv)
{
    int i;

    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    if (!CyberGfxBase) {
        printf("no cybergraphics.library\n");
        return 20;
    }
    printf("cybergraphics.library %u.%u\n", CyberGfxBase->lib_Version, CyberGfxBase->lib_Revision);
    for (i = 1; i < argc; ++i) {
        /* lockLU MODEID: L locks, U unlocks */
        if (!strncmp(argv[i], "lock", 4) && strlen(argv[i]) == 6 && i + 1 < argc) {
            lock_test(hex(argv[i + 1]), argv[i][4] - '0', argv[i][5] - '0');
            ++i;
        } else if (!strcmp(argv[i], "universe") && i + 2 < argc) {
            universe_test(hex(argv[i + 1]), hex(argv[i + 2]));
            i += 2;
        } else if (!strncmp(argv[i], "scroll", 6) && i + 1 < argc) {
            /* scroll, scrollown, scrolllock: the screen's bitmap, one of 320x960, locked over it */
            scroll_test(hex(argv[i + 1]), !strcmp(argv[i] + 6, "own") || !strcmp(argv[i] + 6, "lock"),
                        !strcmp(argv[i] + 6, "lock"));
            ++i;
        } else if (!strcmp(argv[i], "sync") && i + 2 < argc) {
            /* sync FILE SECONDS: dbplayer plays FILE, its sync values are printed */
            sync_seconds = hex(argv[i + 2]);
            music_test(argv[i + 1], 0);
            sync_seconds = 0;
            i += 2;
        } else if (!strcmp(argv[i], "music") && i + 2 < argc) {
            music_test(argv[i + 1], hex(argv[i + 2]));
            i += 2;
        } else if (!strcmp(argv[i], "palette") && i + 1 < argc) {
            palette_test(hex(argv[++i]));
        } else {
            try_screen(hex(argv[i]));
        }
    }
    CloseLibrary(CyberGfxBase);
    return 0;
}
