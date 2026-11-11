/* SPDX-License-Identifier: GPL-2.0-only */
/* The initramfs has no C library. This header is what its programs use
 * instead: raw x86-64 system calls, formatted output to the console, and
 * the entry point. A program includes it once and defines int main(void).
 *
 * The C library's headers are still used for constants and structure
 * layouts (O_RDWR, struct stat, ...); nothing is linked from it.
 */
#ifndef AMITHLON_SYS_H
#define AMITHLON_SYS_H

#ifndef __x86_64__
#error "the boot programs are built for x86-64 only"
#endif

#include <stdarg.h>
#include <stddef.h>
#include <asm/unistd_64.h>
#include <linux/errno.h>

static inline long syscall6(long number, long a, long b, long c, long d, long e, long f)
{
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    long result;

    __asm__ volatile("syscall" : "=a"(result) : "a"(number), "D"(a), "S"(b), "d"(c),
                     "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return result;
}

/* sys(__NR_open, "/dev/console", O_RDWR): a system call with up to six
 * arguments of any integer or pointer type; the ones left out are zero.
 * Returns what the kernel returns: the result, or a negative errno value.
 */
#define SYS_PAD(number, a, b, c, d, e, f, ...) \
    syscall6((long)(number), (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))
#define sys(...) SYS_PAD(__VA_ARGS__, 0, 0, 0, 0, 0, 0)

/* gcc may emit calls to these two for structure copies and initialisers
 * even in a freestanding build, and must not turn their loops back into
 * calls to themselves.
 */
void *memcpy(void *to, const void *from, size_t bytes);
void *memset(void *to, int value, size_t bytes);

__attribute__((optimize("no-tree-loop-distribute-patterns")))
void *memcpy(void *to, const void *from, size_t bytes)
{
    char *t = to;
    const char *f = from;

    while (bytes--)
        *t++ = *f++;
    return to;
}

__attribute__((optimize("no-tree-loop-distribute-patterns")))
void *memset(void *to, int value, size_t bytes)
{
    char *t = to;

    while (bytes--)
        *t++ = (char)value;
    return to;
}

static inline int text_equal(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* A small vsnprintf: %s, %d, %u, %x, %ld, %lu, %lx for long values, and %%.
 * Always terminates the text and returns its length.
 */
static inline unsigned int format_list(char *out, unsigned int size, const char *format, va_list arguments)
{
    unsigned int used = 0;

    for (; *format; ++format) {
        int wide = 0;

        if (*format != '%') {
            if (used + 1 < size)
                out[used++] = *format;
            continue;
        }
        if (*++format == 'l') {
            wide = 1;
            ++format;
        }
        if (*format == '%') {
            if (used + 1 < size)
                out[used++] = '%';
        } else if (*format == 's') {
            const char *text = va_arg(arguments, const char *);

            while (*text && used + 1 < size)
                out[used++] = *text++;
        } else {
            unsigned long value, base = *format == 'x' ? 16 : 10;
            char digits[24];
            unsigned int count = 0;

            if (*format == 'd') {
                long number = wide ? va_arg(arguments, long) : va_arg(arguments, int);

                value = number < 0 ? 0UL - (unsigned long)number : (unsigned long)number;
                if (number < 0 && used + 1 < size)
                    out[used++] = '-';
            } else {
                value = wide ? va_arg(arguments, unsigned long) : va_arg(arguments, unsigned int);
            }
            do {
                digits[count++] = "0123456789abcdef"[value % base];
                value /= base;
            } while (value);
            while (count && used + 1 < size)
                out[used++] = digits[--count];
        }
    }
    out[used] = 0;
    return used;
}

__attribute__((format(printf, 3, 4)))
static inline unsigned int format(char *out, unsigned int size, const char *text, ...)
{
    va_list arguments;
    unsigned int length;

    va_start(arguments, text);
    length = format_list(out, size, text, arguments);
    va_end(arguments);
    return length;
}

/* Writes one message to the console (standard output) in a single write,
 * so that messages of different processes do not get mixed up. One too
 * long for the buffer is cut, but keeps its line end: without it the next
 * message ran on in the same line of the log, and the log writer held the
 * start of it back (seen 2026-10-20, /session's processor time lines of
 * 259 characters: "logwriter/163 0.0% (23)session: after 30 seconds").
 */
__attribute__((format(printf, 1, 2)))
static inline void print(const char *text, ...)
{
    char line[512];
    const char *end = text;
    va_list arguments;
    unsigned int length;

    va_start(arguments, text);
    length = format_list(line, sizeof(line), text, arguments);
    va_end(arguments);
    while (*end)
        ++end;
    if (length == sizeof(line) - 1 && end > text && end[-1] == '\n')
        line[length - 1] = '\n';
    (void)sys(__NR_write, 1, line, length);
}

/* Makes /dev/console the standard output and error of this program and of
 * everything it starts. Returns 0 or a negative errno value.
 */
static inline long console_open(void)
{
    long console = sys(__NR_open, "/dev/console", 2 /* O_RDWR */);

    if (console < 0)
        return console;
    (void)sys(__NR_dup2, console, 1);
    (void)sys(__NR_dup2, console, 2);
    if (console > 2)
        (void)sys(__NR_close, console);
    return 0;
}

/* Loads a kernel module from a file in the initramfs. Returns 0 or a
 * negative errno value.
 */
static inline long load_module(const char *path, const char *parameters)
{
    long fd = sys(__NR_open, path, 0 /* O_RDONLY */);
    long result;

    if (fd < 0)
        return fd;
    result = sys(__NR_finit_module, fd, parameters, 0);
    (void)sys(__NR_close, fd);
    return result;
}

/* Replaces this program by another one, with no arguments and an empty
 * environment. Only returns if that failed, with the negative errno value.
 */
static inline long execute(const char *path)
{
    const char *arguments[] = {path, 0};
    const char *environment[] = {0};

    return sys(__NR_execve, path, arguments, environment);
}

static inline void sleep_ms(long milliseconds)
{
    long time[2] = {milliseconds / 1000, milliseconds % 1000 * 1000000};

    (void)sys(__NR_nanosleep, time, 0);
}

/* Looks for an option on the kernel command line: the word "name" by
 * itself, or "name=value". Returns 1 if it is there and copies the value
 * (empty for the bare word) into "value", which may be null. If it is
 * there more than once the last one counts, as with the kernel's own
 * options. /init mounts /proc and leaves it mounted, so every later stage
 * can ask.
 */
static inline int boot_option_value(const char *name, char *value, unsigned long size)
{
    char line[2048];
    long fd = sys(__NR_open, "/proc/cmdline", 0 /* O_RDONLY */);
    long length = fd < 0 ? -1 : sys(__NR_read, fd, line, sizeof(line) - 1);
    int found = 0;

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    for (long start = 0; start < length; ++start) {
        long matched = 0;
        unsigned long used = 0;

        if (start && line[start - 1] != ' ')
            continue;
        while (name[matched] && start + matched < length && line[start + matched] == name[matched])
            ++matched;
        if (name[matched])
            continue;
        start += matched;
        if (start < length && line[start] != ' ' && line[start] != '\n' && line[start] != '=')
            continue;
        if (start < length && line[start] == '=')
            ++start;
        while (value && start < length && line[start] != ' ' && line[start] != '\n' && used + 1 < size)
            value[used++] = line[start++];
        if (value && size)
            value[used] = 0;
        found = 1;
    }
    return found;
}

/* Is this word on the kernel command line? */
static inline int boot_option(const char *word)
{
    return boot_option_value(word, 0, 0);
}

/* The value of a numeric option, or "otherwise" if it is not given. */
static inline unsigned long boot_option_number(const char *name, unsigned long otherwise)
{
    char text[24];
    unsigned long number = 0;

    if (!boot_option_value(name, text, sizeof(text)) || text[0] < '0' || text[0] > '9')
        return otherwise;
    for (const char *digit = text; *digit >= '0' && *digit <= '9'; ++digit)
        number = number * 10 + (unsigned long)(*digit - '0');
    return number;
}

/* /cdinit has mounted /sys read-only, so that the emulator can change
 * nothing there, and that is how the emulator is to keep seeing it. A
 * program that needs to write there (hotkeys.c, the brightness; session.c,
 * the devices' power/control, in a child of its own) takes a mount table
 * of its own (a mount namespace, which the kernel copies from the one it
 * was in) and makes /sys writable in that copy only: the file system
 * itself is made writable, the emulator's mount of it stays read-only.
 * Returns 0 or a negative errno value. */
static inline long writable_sys(void)
{
    long result = sys(__NR_unshare, 0x00020000 /* CLONE_NEWNS */);

    if (!result)
        result = sys(__NR_mount, 0, "/", 0, 0x4000 | 0x40000 /* MS_REC | MS_PRIVATE */, 0);
    if (!result)
        result = sys(__NR_mount, 0, "/sys", 0, 32 | 2 | 4 | 8 /* MS_REMOUNT | MS_NOSUID | MS_NODEV | MS_NOEXEC */,
                     0);
    return result;
}

/* The two signals that ask process 1 to end the session. The first is what
 * the kernel sends to process 1 when the power button is pressed
 * (CONFIG_ACPI_TINY_POWER_BUTTON_SIGNAL in kernel-build/amithlon.config);
 * the supervisor sends either when the Amiga asks for the same with the
 * original's "reboot" command (supervisor/main.c). The numbers are the
 * ones init systems use for this: SIGRTMIN+4 and SIGRTMIN+5.
 */
#define SIGNAL_POWER_OFF 38
#define SIGNAL_RESTART 39

#define SIGNAL_BIT(signal) (1UL << ((signal) - 1))

/* Blocks these signals for this process, so that they wait until
 * signal_wait() asks for them. That also keeps them for process 1, which
 * the kernel otherwise sends no signal that it has no handler for.
 * Programs started from here inherit the setting; see signals_unblock().
 */
static inline void signals_block(unsigned long mask)
{
    (void)sys(__NR_rt_sigprocmask, 0 /* SIG_BLOCK */, &mask, 0, sizeof(mask));
}

/* For a child that is about to become another program. */
static inline void signals_unblock(void)
{
    unsigned long none = 0;

    (void)sys(__NR_rt_sigprocmask, 2 /* SIG_SETMASK */, &none, 0, sizeof(none));
}

/* Waits up to that long for one of these blocked signals. Returns its
 * number, or 0 if none came. "from_kernel", if not null, is set to whether
 * the kernel itself sent it (the power button) and not a process.
 */
static inline int signal_wait(unsigned long mask, long milliseconds, int *from_kernel)
{
    struct { int number, error, code; char rest[116]; } information;
    long time[2] = {milliseconds / 1000, milliseconds % 1000 * 1000000};
    long result = sys(__NR_rt_sigtimedwait, &mask, &information, time, sizeof(mask));

    if (result <= 0)
        return 0;
    if (from_kernel)
        *from_kernel = information.code == 0x80 /* SI_KERNEL */;
    return (int)result;
}

/* Ends everything else, lets go of the boot medium and switches the
 * machine off, or starts it again. For process 1 only.
 *
 * The kernel's power-off does not write anything out. The Amiga's disks
 * and the log are files on the medium (diskinit.c): they are synced, then
 * every other process is killed, because the emulator and the log writer
 * hold those files open, and the medium is unmounted, which marks its FAT
 * file system as cleanly closed. A CD image on the medium that the kernel
 * presents as a drive (cd_init.c) stays open whatever is killed; then the
 * medium is made read-only instead, which marks it the same way. If
 * neither can be done the data is on it all the same, and the next
 * computer that reads the stick may offer to check it.
 */
__attribute__((noreturn))
static inline void machine_off(int restart)
{
    long result = 0;

    /* The log writer takes what has just been printed. */
    sleep_ms(300);
    (void)sys(__NR_sync);
    if (sys(__NR_getpid) == 1) {
        (void)sys(__NR_kill, -1, 9 /* SIGKILL */);
        /* The exchange partition, where the Amiberry stick's launcher
         * mounts it (runtime/amiberry/launcher.c); nothing else does. */
        for (unsigned int tries = 0; tries < 20 && sys(__NR_umount2, "/exchange", 0) == -EBUSY; ++tries)
            sleep_ms(50);
        for (unsigned int tries = 0; tries < 60; ++tries) {
            result = sys(__NR_umount2, "/medium", 0);
            if (result == -EBUSY && tries >= 20)
                result = sys(__NR_mount, 0, "/medium", 0, 0x21 /* MS_REMOUNT | MS_RDONLY */, 0);
            if (result != -EBUSY)
                break;
            sleep_ms(50);
        }
        (void)sys(__NR_sync);
        /* -EINVAL: there is no medium, as in the virtual machine with
         * virtio disks. The log writer is gone, so say it on the console. */
        if (result && result != -EINVAL && console_open() == 0)
            print("The boot medium could not be closed (error %ld); its data is written.\n", -result);
    }
    (void)sys(__NR_reboot, 0xfee1dead, 0x28121969,
              restart ? 0x01234567 /* LINUX_REBOOT_CMD_RESTART */ : 0x4321fedc /* ..._POWER_OFF */);
    for (;;)
        (void)sys(__NR_pause);
}

/* Powers the machine off when the session has ended by itself or could not
 * start. On a real machine that would take the reason with it: nobody
 * reads a serial line there, and the screen goes dark. So with
 * amithlon.hold=N on the kernel command line the text console is put back
 * on the screen first and the machine stays on for N seconds, or until
 * the power button is pressed. The pause before that lets the log writer
 * (diskinit.c) take what has just been printed, and sync() puts the log
 * and the Amiga's disks on the medium.
 */
__attribute__((noreturn))
static inline void power_off(void)
{
    unsigned long hold = boot_option_number("amithlon.hold", 0);
    long tty = hold ? sys(__NR_open, "/dev/tty1", 2 /* O_RDWR */) : -1;

    if (tty >= 0) {
        (void)sys(__NR_ioctl, tty, 0x4b3a /* KDSETMODE */, 0 /* KD_TEXT */);
        (void)sys(__NR_close, tty);
    }
    if (hold)
        print("Amithlon has stopped. The machine switches itself off in %lu seconds, or when "
              "the power button is pressed.\n", hold);
    sleep_ms(300);
    (void)sys(__NR_sync);
    if (hold) {
        char button[8] = "";

        (void)boot_option_value("amithlon.power_button", button, sizeof(button));
        if (text_equal(button, "off")) {
            sleep_ms((long)hold * 1000);
        } else {
            signals_block(SIGNAL_BIT(SIGNAL_POWER_OFF));
            (void)signal_wait(SIGNAL_BIT(SIGNAL_POWER_OFF), (long)hold * 1000, 0);
        }
    }
    machine_off(0);
}

int main(void);

__asm__(".global _start\n"
        "_start:\n"
        "    andq $-16, %rsp\n"
        "    call main\n"
        "    movl %eax, %edi\n"
        "    movl $60, %eax\n"   /* exit */
        "    syscall\n"
        "    ud2\n");

#endif
