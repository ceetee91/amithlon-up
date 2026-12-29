/* SPDX-License-Identifier: GPL-2.0-only */
/* Full-screen text dialogs for the installer: a list, a line of text, a
 * message, a progress bar. They are drawn with the control codes that
 * Linux's console and every terminal on a serial line know, in ASCII, from
 * 80 columns by 24 lines on. There is no C library here, so no ncurses.
 *
 * Every dialog is drawn anew as a whole, in one write. The first line of
 * the serial line's text that the tests wait for is "[screen: NAME]", the
 * terminal's title, which a terminal does not show.
 */
#ifndef AMITHLON_TUI_H
#define AMITHLON_TUI_H

#include "sys.h"
#include <linux/poll.h>
#include <linux/termios.h>

enum { KEY_NONE, KEY_ESCAPE = 27, KEY_ENTER = 13, KEY_TAB = 9, KEY_ERASE = 127,
       KEY_UP = 256, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PAGE_UP, KEY_PAGE_DOWN };

static long tui = -1;           /* the terminal */
static unsigned int tui_width = 80, tui_height = 24, tui_used;
static char tui_text[32768];
static const char *tui_program = "";

static inline void tui_flush(void)
{
    for (unsigned int at = 0; at < tui_used;) {
        long wrote = sys(__NR_write, tui, tui_text + at, tui_used - at);

        if (wrote == -EINTR || wrote == -EAGAIN)
            continue;
        if (wrote <= 0)
            break;
        at += (unsigned int)wrote;
    }
    tui_used = 0;
}

__attribute__((format(printf, 1, 2)))
static inline void tui_add(const char *text, ...)
{
    va_list arguments;

    if (sizeof(tui_text) - tui_used < 1024)
        tui_flush();
    va_start(arguments, text);
    tui_used += format_list(tui_text + tui_used, (unsigned int)sizeof(tui_text) - tui_used, text, arguments);
    va_end(arguments);
}

static inline void tui_at(unsigned int line, unsigned int column)
{
    tui_add("\033[%u;%uH", line, column);
}

/* One line of a dialog: the text, cut or filled up to "width". */
static inline void tui_line(unsigned int line, unsigned int column, unsigned int width, const char *colours,
                            const char *text)
{
    unsigned int used = 0;

    tui_at(line, column);
    tui_add("\033[0;%sm", colours);
    for (; text[used] && used < width; ++used)
        tui_add("%s", (char[]){text[used], 0});
    for (; used < width; ++used)
        tui_add(" ");
}

/* Text of several lines, broken between words. Returns how many lines it
 * took; with "column" 0 it is only measured. */
static inline unsigned int tui_wrap(unsigned int line, unsigned int column, unsigned int width, const char *colours,
                                    const char *text)
{
    unsigned int lines = 0;

    while (*text) {
        char piece[160];
        unsigned int length = 0, cut;

        if (width >= sizeof(piece))
            width = sizeof(piece) - 1;
        while (text[length] && text[length] != '\n' && length < width) ++length;
        cut = length;
        if (text[length] && text[length] != '\n') {
            while (cut && text[cut] != ' ') --cut;
            if (!cut)
                cut = length;
        }
        for (unsigned int i = 0; i < cut; ++i)
            piece[i] = text[i];
        piece[cut] = 0;
        if (column)
            tui_line(line + lines, column, width, colours, piece);
        ++lines;
        text += cut;
        if (*text == ' ' || *text == '\n')
            ++text;
    }
    return lines;
}

#define TUI_BACK "37;44"        /* the screen */
#define TUI_BOX "30;47"         /* a dialog */
#define TUI_FAINT "34;47"       /* what cannot be chosen, and hints */
#define TUI_MARK "1;37;44"      /* where the cursor is */
#define TUI_ALERT "1;37;41"

static inline unsigned int tui_box_width(void)
{
    return tui_width > 100 ? 92 : tui_width - 8;
}

/* The screen with an empty dialog of "lines" lines. Returns the first line
 * inside; the column inside is tui_column(). */
static inline unsigned int tui_column(void)
{
    return (tui_width - tui_box_width()) / 2 + 1;
}

static inline unsigned int tui_open(const char *name, const char *title, unsigned int lines, const char *hint)
{
    unsigned int width = tui_box_width(), column = tui_column(), top;
    char text[160];

    if (lines > tui_height - 6)
        lines = tui_height - 6;
    top = (tui_height - lines) / 2;
    tui_add("\033]2;[screen: %s]\007\033[?25l\033[0;" TUI_BACK "m\033[2J", name);
    (void)format(text, sizeof(text), " %s", tui_program);
    tui_line(1, 1, tui_width, TUI_BOX, text);
    (void)format(text, sizeof(text), " %s", hint);
    tui_line(tui_height, 1, tui_width - 1, TUI_BOX, text);
    (void)format(text, sizeof(text), " %s", title);
    tui_line(top, column - 2, width + 4, "1;37;46", text);
    for (unsigned int i = 1; i <= lines + 1; ++i)
        tui_line(top + i, column - 2, width + 4, TUI_BOX, "");
    return top + 1;
}

/* The next key. An escape sequence comes in one piece or within 60 ms of
 * its first byte; ESC by itself is the key. Waits for at most "wait" ms;
 * -1: for ever. */
static inline int tui_key(int wait)
{
    static unsigned char pending[64];
    static unsigned int count, at;
    unsigned char byte;

    for (;;) {
        struct pollfd ready = {(int)tui, POLLIN, 0};
        long got;

        if (at < count)
            break;
        at = count = 0;
        got = sys(__NR_poll, &ready, 1, wait);
        if (got == -EINTR)
            continue;
        if (got <= 0)
            return KEY_NONE;
        got = sys(__NR_read, tui, pending, sizeof(pending));
        if (got <= 0) {
            sleep_ms(100);
            if (wait >= 0)
                return KEY_NONE;
            continue;
        }
        count = (unsigned int)got;
    }
    byte = pending[at++];
    if (byte == '\n')
        return KEY_ENTER;
    if (byte == 8)
        return KEY_ERASE;
    if (byte != 27)
        return byte;
    if (at == count) {
        struct pollfd ready = {(int)tui, POLLIN, 0};
        long got;

        at = count = 0;
        if (sys(__NR_poll, &ready, 1, 60) <= 0)
            return KEY_ESCAPE;
        got = sys(__NR_read, tui, pending, sizeof(pending));
        count = got > 0 ? (unsigned int)got : 0;
    }
    if (at < count && (pending[at] == '[' || pending[at] == 'O')) {
        unsigned int number = 0;

        for (++at; at < count; ++at) {
            byte = pending[at];
            if (byte >= '0' && byte <= '9')
                number = number * 10 + byte - '0';
            else if (byte != ';' && byte != '[')
                break;
        }
        if (at == count)
            return KEY_NONE;
        ++at;
        switch (byte) {
        case 'A': return KEY_UP;
        case 'B': return KEY_DOWN;
        case 'C': return KEY_RIGHT;
        case 'D': return KEY_LEFT;
        case 'H': return KEY_HOME;
        case 'F': return KEY_END;
        case '~':
            return number == 1 || number == 7 ? KEY_HOME : number == 4 || number == 8 ? KEY_END :
                   number == 5 ? KEY_PAGE_UP : number == 6 ? KEY_PAGE_DOWN : KEY_NONE;
        }
        return KEY_NONE;
    }
    return KEY_ESCAPE;
}

/* A question or a report. Returns 1 for Enter, 0 for Esc. */
static inline int tui_message(const char *name, const char *title, const char *text, int alert)
{
    unsigned int width = tui_box_width(), lines = tui_wrap(0, 0, width, TUI_BOX, text);
    unsigned int line = tui_open(name, title, lines + 1, "Enter: continue    Esc: back");

    (void)tui_wrap(line, tui_column(), width, alert ? TUI_ALERT : TUI_BOX, text);
    tui_flush();
    for (;;) {
        int key = tui_key(-1);

        if (key == KEY_ENTER)
            return 1;
        if (key == KEY_ESCAPE)
            return 0;
    }
}

struct tui_item {
    char text[100];
    char note[120];             /* shown below the list while it is marked */
    int off;                    /* cannot be chosen; the note says why */
};

/* A list. Returns the number of the chosen item, or -1 for Esc. */
static inline int tui_list(const char *name, const char *title, const char *text, const struct tui_item *items,
                           int count, int at)
{
    unsigned int width = tui_box_width(), column = tui_column(), head = tui_wrap(0, 0, width, TUI_BOX, text);
    int room = (int)tui_height - 6 - (int)head - 5, first = 0;

    if (at < 0 || at >= count)
        at = 0;
    if (room > count)
        room = count;
    if (room < 1)
        room = 1;
    for (;;) {
        unsigned int line = tui_open(name, title, head + (unsigned int)room + 4,
                                     "Up, Down: choose    Enter: take it    Esc: back");
        int key;

        (void)tui_wrap(line, column, width, TUI_BOX, text);
        line += head + 1;
        if (at < first)
            first = at;
        if (at >= first + room)
            first = at - room + 1;
        for (int i = 0; i < room; ++i) {
            const struct tui_item *item = &items[first + i];
            char shown[128];

            (void)format(shown, sizeof(shown), "%s %s", first + i == at ? ">" : " ", item->text);
            tui_line(line + (unsigned int)i, column, width, first + i == at ? TUI_MARK : item->off ? TUI_FAINT : TUI_BOX,
                     shown);
        }
        (void)tui_wrap(line + (unsigned int)room + 1, column, width, TUI_FAINT, items[at].note);
        tui_flush();
        key = tui_key(-1);
        if (key == KEY_UP)
            at = at ? at - 1 : count - 1;
        else if (key == KEY_DOWN || key == KEY_TAB)
            at = at + 1 < count ? at + 1 : 0;
        else if (key == KEY_HOME || key == KEY_PAGE_UP)
            at = 0;
        else if (key == KEY_END || key == KEY_PAGE_DOWN)
            at = count - 1;
        else if (key == KEY_ESCAPE)
            return -1;
        else if (key == KEY_ENTER && !items[at].off)
            return at;
    }
}

/* A line of text, changed in place. "refused" holds characters it cannot
 * have. Returns 1 for Enter, 0 for Esc, which leaves "value" as it was. */
static inline int tui_input(const char *name, const char *title, const char *text, char *value, unsigned int size,
                            const char *refused)
{
    unsigned int width = tui_box_width(), column = tui_column(), head = tui_wrap(0, 0, width, TUI_BOX, text);
    char line[512];
    unsigned int length = 0;

    while (value[length] && length + 1 < sizeof(line) && length + 1 < size) {
        line[length] = value[length];
        ++length;
    }
    line[length] = 0;
    for (;;) {
        unsigned int top = tui_open(name, title, head + 3, "Enter: take it    Esc: back    Backspace, Ctrl-U: erase");
        unsigned int from = length >= width ? length - width + 1 : 0;
        int key, bad = 0;

        (void)tui_wrap(top, column, width, TUI_BOX, text);
        tui_line(top + head + 1, column, width, TUI_MARK, line + from);
        tui_at(top + head + 1, column + length - from);
        tui_add("\033[?25h");
        tui_flush();
        key = tui_key(-1);
        if (key == KEY_ENTER) {
            for (unsigned int i = 0; i <= length; ++i)
                value[i] = line[i];
            return 1;
        }
        if (key == KEY_ESCAPE)
            return 0;
        for (const char *no = refused; *no; ++no)
            bad |= key == *no;
        if (key == KEY_ERASE && length)
            line[--length] = 0;
        else if (key == 21 /* Ctrl-U */)
            line[length = 0] = 0;
        else if (key >= ' ' && key < 127 && !bad && length + 1 < size && length + 1 < sizeof(line)) {
            line[length++] = (char)key;
            line[length] = 0;
        }
    }
}

/* Work going on: a step's name and how far it is. Draws only when there is
 * something new to see. */
static inline void tui_progress(const char *title, const char *step, unsigned long done, unsigned long all)
{
    static char shown[100];
    static unsigned int last = 101;
    unsigned int width = tui_box_width(), column = tui_column(), percent, line, same = 1;
    char bar[160];

    while (all >> 40) {
        all >>= 1;
        done >>= 1;
    }
    percent = all ? (unsigned int)(done * 100 / all) : 0;
    if (percent > 100)
        percent = 100;
    for (unsigned int i = 0; i + 1 < sizeof(shown); ++i) {
        if (shown[i] != step[i])
            same = 0;
        if (!step[i])
            break;
    }
    if (same && percent == last)
        return;
    line = (tui_height - 5) / 2 + 1;
    if (!same || last > 100)
        line = tui_open("progress", title, 5, "Please wait. Do not switch the PC off.");
    (void)format(shown, sizeof(shown), "%s", step);
    last = percent;
    tui_line(line, column, width, TUI_BOX, step);
    for (unsigned int i = 0; i < width - 6 && i < sizeof(bar) - 1; ++i) {
        bar[i] = i < (width - 6) * percent / 100 ? '#' : '.';
        bar[i + 1] = 0;
    }
    tui_line(line + 2, column, width - 6, TUI_BOX, bar);
    tui_at(line + 2, column + width - 5);
    tui_add("%u %%  ", percent);
    tui_flush();
}

/* Takes the terminal over: every key at once, nothing echoed. */
static inline int tui_begin(const char *path, unsigned long device, const char *program)
{
    struct termios mode;
    struct winsize size = {0, 0, 0, 0};

    tui = sys(__NR_open, path, 2 /* O_RDWR */);
    if (tui < 0 && device) {
        (void)sys(__NR_mknod, "/installer-tty", 0020600, device);
        tui = sys(__NR_open, "/installer-tty", 2);
    }
    if (tui < 0)
        return 0;
    tui_program = program;
    if (sys(__NR_ioctl, tui, TCGETS, &mode) == 0) {
        mode.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
        mode.c_oflag &= ~(tcflag_t)OPOST;
        mode.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
        mode.c_cc[VMIN] = 1;
        mode.c_cc[VTIME] = 0;
        (void)sys(__NR_ioctl, tui, TCSETS, &mode);
    }
    if (sys(__NR_ioctl, tui, TIOCGWINSZ, &size) == 0 && size.ws_col >= 80 && size.ws_row >= 24) {
        tui_width = size.ws_col;
        tui_height = size.ws_row;
    }
    return 1;
}

static inline void tui_end(void)
{
    tui_add("\033[0m\033[2J\033[1;1H\033[?25h");
    tui_flush();
}

#endif
