/* SPDX-License-Identifier: GPL-2.0-only */
/* presskey SECONDS EVENT...: waits, then sends key presses and mouse clicks
 * through input.device, as if typed, to answer the requesters of programs
 * in unattended runs (tests/amiga_run.py), e.g. a demo's screen mode
 * requester: "Run presskey 15 return".
 *
 * EVENT is a key name (return, enter, esc, space, tab, up, down, left,
 * right, a-z, 0-9, f1-f10, and kp0-kp9 on the numeric keypad, by which
 * FreeSpace flies), "click X Y" (left button at screen position X Y), or
 * "wait SECONDS", or "wbfront" (the Workbench screen to the front, for a
 * requester that opened behind a program's own screen, as demotron++'s
 * AHI requester does) and "wbback" (behind the others again), and "hold
 * TICKS" (how long the keys and buttons after it stay down, and the
 * pointer rests before a click, in 50ths of a second, 5 at first: a game
 * that looks at the mouse once a frame, at a few frames a second, misses
 * a quicker click, as FreeSpace's briefing does), or "move DX DY" (the
 * mouse moves by that much, for a game that draws its own pointer and
 * looks only at the movement, as BlockQuest does) and "button" (the left
 * button where the pointer is). Click positions are in the frontmost
 * screen. For bebbo's m68k-amigaos-gcc (libnix). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/types.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <proto/dos.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/intuition.h>

struct IntuitionBase *IntuitionBase;
static LONG hold = 5;

static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";

static int rawkey(const char *name)
{
    static const struct { const char *name; int code; } named[] = {
        {"return", 0x44}, {"enter", 0x43}, {"esc", 0x45}, {"space", 0x40}, {"tab", 0x42},
        {"up", 0x4c}, {"down", 0x4d}, {"right", 0x4e}, {"left", 0x4f},
        {"kp0", 0x0f}, {"kp1", 0x1d}, {"kp2", 0x1e}, {"kp3", 0x1f}, {"kp4", 0x2d},
        {"kp5", 0x2e}, {"kp6", 0x2f}, {"kp7", 0x3d}, {"kp8", 0x3e}, {"kp9", 0x3f},
        {"f1", 0x50}, {"f2", 0x51}, {"f3", 0x52}, {"f4", 0x53}, {"f5", 0x54},
        {"f6", 0x55}, {"f7", 0x56}, {"f8", 0x57}, {"f9", 0x58}, {"f10", 0x59},
    };
    const char *p;

    for (unsigned int i = 0; i < sizeof(named) / sizeof(named[0]); ++i)
        if (!strcmp(name, named[i].name))
            return named[i].code;
    if (name[0] && !name[1]) {
        if (name[0] >= '1' && name[0] <= '9')
            return name[0] - '1' + 0x01;
        if (name[0] == '0')
            return 0x0a;
        if ((p = strchr(row1, name[0])))
            return 0x10 + (int)(p - row1);
        if ((p = strchr(row2, name[0])))
            return 0x20 + (int)(p - row2);
        if ((p = strchr(row3, name[0])))
            return 0x31 + (int)(p - row3);
    }
    return -1;
}

static void send(struct IOStdReq *io, struct InputEvent *e)
{
    struct DateStamp now;

    DateStamp(&now);    /* the Amiga's time, to set against the host's */
    printf("presskey: %d:%02d.%02d event class %u code 0x%x\n", (int)(now.ds_Minute % 60), (int)(now.ds_Tick / 50),
           (int)(now.ds_Tick % 50) * 2, e->ie_Class, e->ie_Code);
    fflush(stdout);
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = e;
    io->io_Length = sizeof(*e);
    DoIO((struct IORequest *)io);
}

static void key(struct IOStdReq *io, int code)
{
    struct InputEvent e;

    memset(&e, 0, sizeof(e));
    e.ie_Class = IECLASS_RAWKEY;
    e.ie_Code = (UWORD)code;
    send(io, &e);
    Delay(hold);
    e.ie_Code = (UWORD)(code | IECODE_UP_PREFIX);
    send(io, &e);
    Delay(5);
}

static void click(struct IOStdReq *io, int x, int y)
{
    struct IEPointerPixel pixel;
    struct InputEvent e;

    memset(&pixel, 0, sizeof(pixel));
    pixel.iepp_Screen = IntuitionBase->FirstScreen;     /* the frontmost screen's coordinates */
    pixel.iepp_Position.X = (WORD)x;
    pixel.iepp_Position.Y = (WORD)y;
    memset(&e, 0, sizeof(e));
    e.ie_Class = IECLASS_NEWPOINTERPOS;
    e.ie_SubClass = IESUBCLASS_PIXEL;
    e.ie_EventAddress = &pixel;
    send(io, &e);
    Delay(hold);        /* a game's button may take a press only once it shows the pointer over it */
    memset(&e, 0, sizeof(e));
    e.ie_Class = IECLASS_RAWMOUSE;
    e.ie_Code = IECODE_LBUTTON;
    send(io, &e);
    Delay(hold);
    e.ie_Code = IECODE_LBUTTON | IECODE_UP_PREFIX;
    send(io, &e);
    Delay(5);
}

static void button(struct IOStdReq *io)
{
    struct InputEvent e;

    memset(&e, 0, sizeof(e));
    e.ie_Class = IECLASS_RAWMOUSE;
    e.ie_Code = IECODE_LBUTTON;
    e.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    send(io, &e);
    Delay(hold);
    e.ie_Code = IECODE_LBUTTON | IECODE_UP_PREFIX;
    send(io, &e);
    Delay(5);
}

static void move(struct IOStdReq *io, int x, int y)
{
    struct InputEvent e;

    while (x || y) {        /* small steps, which mouse acceleration leaves alone */
        int dx = x > 4 ? 4 : x < -4 ? -4 : x, dy = y > 4 ? 4 : y < -4 ? -4 : y;

        memset(&e, 0, sizeof(e));
        e.ie_Class = IECLASS_RAWMOUSE;
        e.ie_Code = IECODE_NOBUTTON;
        e.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
        e.ie_X = (WORD)dx;
        e.ie_Y = (WORD)dy;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &e;
        io->io_Length = sizeof(e);
        DoIO((struct IORequest *)io);
        Delay(1);
        x -= dx;
        y -= dy;
    }
}

int main(int argc, char **argv)
{
    struct MsgPort *port;
    struct IOStdReq *io;
    int i;

    if (argc < 3) {
        printf("usage: presskey SECONDS EVENT... (return, esc, space, a-z, 0-9, click X Y, move DX DY, button, wait S, hold TICKS, wbfront, wbback)\n");
        return 20;
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    port = CreateMsgPort();
    io = port ? (struct IOStdReq *)CreateIORequest(port, sizeof(*io)) : 0;
    if (!IntuitionBase || !io || OpenDevice("input.device", 0, (struct IORequest *)io, 0)) {
        printf("presskey: no input.device\n");
        return 20;
    }
    /* above the program it drives: a busy 68k program at priority 0 (the
     * 68k FreeSpace) left it so little time that its waits took minutes */
    SetTaskPri(FindTask(0), 5);
    Delay(50 * atoi(argv[1]));
    for (i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "click") && i + 2 < argc) {
            click(io, atoi(argv[i + 1]), atoi(argv[i + 2]));
            printf("presskey: click %s %s\n", argv[i + 1], argv[i + 2]);
            i += 2;
        } else if (!strcmp(argv[i], "move") && i + 2 < argc) {
            move(io, atoi(argv[i + 1]), atoi(argv[i + 2]));
            printf("presskey: move %s %s\n", argv[i + 1], argv[i + 2]);
            i += 2;
        } else if (!strcmp(argv[i], "button")) {
            button(io);
            printf("presskey: button\n");
        } else if (!strcmp(argv[i], "wait") && i + 1 < argc) {
            Delay(50 * atoi(argv[++i]));
        } else if (!strcmp(argv[i], "hold") && i + 1 < argc) {
            hold = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "wbfront")) {
            WBenchToFront();
            Delay(25);          /* until the screen is in front */
            printf("presskey: wbfront\n");
        } else if (!strcmp(argv[i], "wbback")) {
            WBenchToBack();
            printf("presskey: wbback\n");
        } else if (rawkey(argv[i]) >= 0) {
            key(io, rawkey(argv[i]));
            printf("presskey: %s\n", argv[i]);
        } else {
            printf("presskey: unknown event %s\n", argv[i]);
        }
    }
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
