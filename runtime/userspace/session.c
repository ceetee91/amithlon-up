// SPDX-License-Identifier: GPL-2.0-only
/* /session: the last program of the boot chain. It stays behind as process
 * 1 while Amithlon runs.
 *
 * It starts three processes:
 *
 *   /cdbridge    the helper that owns the real CD-ROM drives (cd_bridge.c).
 *                It is started first and must report that it is ready,
 *                because the emulator looks for the drives as soon as it
 *                starts. Without a CD-ROM unit (amithlon.cd=none; /cdinit
 *                then creates no /dev/sga) it is not started.
 *   /hotkeys     which acts on the keys for volume, screen brightness and
 *                keyboard light (hotkeys.c). Nothing waits for it, and if
 *                it ends the session goes on.
 *   /supervisor  which starts the emulator, /linuxrc, and stays attached to
 *                it (supervisor/main.c).
 *
 * When the supervisor ends, because the emulator has exited or one of the
 * two has failed, the bridge is told to stop and the machine is powered
 * off. If the bridge dies first the session is ended the same way.
 *
 * Switching off. A press of the PC's power button reaches this program as
 * a signal from the kernel (SIGNAL_POWER_OFF, sys.h), sent by ACPI's power
 * button driver or, on the many Intel laptops that report the button as a
 * key, by amithlon_ps2 (power_key()), and so does the
 * Amiga's own request, from the supervisor (supervisor/power.h). AmigaOS
 * has no shutdown and cannot be told; what it gets is time. The emulator
 * runs on for GRACE_MS, in which the Amiga's file systems write what they
 * were still holding (they do so about a second after the last change).
 * Then everything is stopped, the Amiga's disks and the log are synced to
 * the boot medium, the medium is unmounted, and the machine is switched
 * off or restarted (machine_off). amithlon.power_button=off on the kernel
 * command line makes this program ignore the button, should a machine's
 * firmware report presses that nobody made.
 *
 * Because process 1 is the one that is there for the whole session, it
 * also writes what tells, on a real machine, why a keyboard gave no keys:
 * how often the PS/2 interrupts came, whether a byte is lying in the PS/2
 * controller that nobody fetches, and what amithlon_ps2 received from each
 * input device and passed on (input_report): when the emulator is
 * started, half a minute and five minutes later, and at the end. At the
 * same moments it writes what the session costs, in processor time and, on
 * a machine that can tell, in watts (power_report), and which devices
 * their drivers have put to sleep (sleep_report; amithlon.pm=off keeps
 * them all awake).
 */
#include "sys.h"
#include "local_clock.h"
#include <signal.h>
#include <sys/stat.h>
#include <linux/personality.h>

/* The bridge finds its two pipes at these descriptor numbers. */
#define BRIDGE_READY_FD 3
#define BRIDGE_CONTROL_FD 4

/* How long AmigaOS is left running after it was asked to be switched off. */
#define GRACE_MS 2000

#define WNOHANG 1

#define BUTTON_DRIVER "/sys/bus/platform/drivers/acpi-tiny-power-button"
#define INTEL_HID_DRIVER "/sys/bus/platform/drivers/intel-hid"
#define INTEL_VBTN_DRIVER "/sys/bus/platform/drivers/intel-vbtn"

static char text[65536];

/* An entry of a directory, as getdents64() returns it. */
struct directory_entry {
    unsigned long inode;
    long offset;
    unsigned short length;
    unsigned char type;
    char name[];
};

/* Reads a file of /proc into "text". Returns its length, 0 if it cannot be
 * read.
 */
static unsigned long read_text(const char *path)
{
    long fd = sys(__NR_open, path, 0 /* O_RDONLY */), size;
    unsigned long length = 0;

    if (fd < 0)
        return 0;
    while (length < sizeof(text) - 1 &&
           (size = sys(__NR_read, fd, text + length, sizeof(text) - 1 - length)) > 0)
        length += (unsigned long)size;
    (void)sys(__NR_close, fd);
    text[length] = 0;
    return length;
}

/* The lines of /proc/interrupts for interrupts 1 and 12, those of a PS/2
 * keyboard and mouse: "  1:  COUNT COUNT ...  CONTROLLER PIN-KIND  NAME",
 * with a count for each processor. One line each, with the counts added
 * up. A line is only there while a driver has asked for the interrupt.
 */
static void interrupts_report(const char *when)
{
    int found = 0;

    if (!read_text("/proc/interrupts"))
        return;
    for (const char *line = text; *line;) {
        unsigned long number = 0, total = 0;
        const char *at = line;
        char what[96];
        unsigned int used = 0;

        while (*at == ' ') ++at;
        if (*at >= '0' && *at <= '9') {
            for (; *at >= '0' && *at <= '9'; ++at) number = number * 10 + (unsigned long)(*at - '0');
            if (*at == ':' && (number == 1 || number == 12)) {
                for (++at;;) {
                    unsigned long count = 0;
                    const char *digits;

                    while (*at == ' ') ++at;
                    for (digits = at; *at >= '0' && *at <= '9'; ++at) count = count * 10 + (unsigned long)(*at - '0');
                    if (at == digits || (*at != ' ' && *at != '\n')) {
                        at = digits;
                        break;
                    }
                    total += count;
                }
                /* What is left names the controller, the kind of line and the driver. */
                for (; *at && *at != '\n' && used + 1 < sizeof(what); ++at)
                    if (*at != ' ' || (used && what[used - 1] != ' '))
                        what[used++] = *at;
                what[used] = 0;
                print("session: %s: interrupt %lu (%s) has come %lu times\n", when, number, what, total);
                found = 1;
            }
        }
        while (*line && *line != '\n') ++line;
        if (*line) ++line;
    }
    if (!found)
        print("session: %s: no driver of Linux has asked for interrupt 1 or 12: it drives no PS/2 "
              "keyboard or mouse port\n", when);
}

/* Whether a byte is waiting in the PS/2 controller. Its status register
 * is I/O port 0x64, and reading it changes nothing. While Linux's driver
 * has the controller, a byte that stays there from one report to the next
 * says that the keyboard did send and the interrupt that should have had
 * the byte fetched did not come. (When the emulator has the controller, a
 * byte is there whenever it is a little behind, and that means nothing.)
 *
 * The permission for the port is taken here, at the first report, which
 * comes after the two children have been started: a child would inherit
 * it, and the emulator must not reach that port (supervisor/ps2.h).
 */
static void controller_report(const char *when)
{
    static int allowed;
    unsigned char status;

    if (!allowed && sys(__NR_ioperm, 0x64, 1, 1))
        return;
    allowed = 1;
    __asm__ volatile("inb $0x64, %0" : "=a"(status));
    if (status == 0xff)
        print("session: %s: the machine has no PS/2 controller\n", when);
    else
        print("session: %s: the PS/2 controller's status is 0x%x: %s\n", when, (unsigned int)status,
              status & 1 ? "a byte is waiting to be fetched" : "no byte is waiting");
}

/* What amithlon_ps2 counted (kernel/amithlon_ps2): a line for the
 * controller it plays and one for each input device. The file is not there
 * when the emulator drives the real controller itself.
 */
static void bridge_report(const char *when)
{
    if (!read_text("/proc/amithlon_ps2"))
        return;
    for (const char *line = text; *line;) {
        char one[200];
        unsigned int used = 0;

        for (; *line && *line != '\n'; ++line)
            if (used + 1 < sizeof(one))
                one[used++] = *line;
        one[used] = 0;
        if (*line) ++line;
        if (used)
            print("session: %s: %s\n", when, one);
    }
}

static void input_report(const char *when)
{
    interrupts_report(when);
    controller_report(when);
    bridge_report(when);
}

/* The devices a driver has taken: the names of the links in its directory
 * in /sys, which /cdinit left mounted, after those already in "names".
 * Returns the length of "names".
 */
static unsigned int driver_devices(const char *driver, char *names, unsigned int size, unsigned int used)
{
    char entries[2048];
    long directory = sys(__NR_open, driver, 0x10000 /* O_RDONLY | O_DIRECTORY */), length;

    while (directory >= 0 && (length = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < length;) {
            const struct directory_entry *entry = (const void *)(entries + position);

            position += entry->length;
            if (entry->type == 10 /* DT_LNK */ && !text_equal(entry->name, "module"))
                used += format(names + used, size - used, "%s%s", used ? ", " : "", entry->name);
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return used;
}

/* Says which ACPI devices report the power button: the one the kernel's
 * power button driver has taken, and Intel's, whose presses come as a key
 * (power_key() in kernel/amithlon_ps2/main.c). A laptop may have both and
 * press only one.
 */
static void button_report(int ignored)
{
    char names[96] = "", intel[96] = "";
    unsigned int used = driver_devices(BUTTON_DRIVER, names, sizeof(names), 0);
    unsigned int keys = driver_devices(INTEL_HID_DRIVER, intel, sizeof(intel), 0);

    keys = driver_devices(INTEL_VBTN_DRIVER, intel, sizeof(intel), keys);
    if (!used && !keys)
        print("session: Linux has found no power button (no ACPI device for one): to switch off, "
              "hold the button\n");
    else if (ignored)
        print("session: amithlon.power_button=off: the power button (%s%s%s) is ignored\n", names,
              used && keys ? ", " : "", intel);
    else
        print("session: the power button (%s%s%s) switches the machine off in good order\n", names,
              used && keys ? ", " : "", intel);
}

static long now_ms(void)
{
    long time[2] = {0, 0};

    (void)sys(__NR_clock_gettime, 1 /* CLOCK_MONOTONIC */, time);
    return time[0] * 1000 + time[1] / 1000000;
}

/* --- What the session costs: processor time and power ---------------------
 *
 * With every report of the above, and with amithlon.power_report=N every N
 * seconds as well, the log gets a few lines that say how busy the machine
 * is and, where it can tell, how much power it draws:
 *
 *   processor time   of every process that has used any: its share of one
 *                    processor since the last report, and the milliseconds
 *                    since it began. The emulator's threads are "linuxrc",
 *                    each with its own number: the lowest is the parent
 *                    that only waits, the next the one that runs the
 *                    Amiga. "display" is the supervisor's presenter. The
 *                    figure is the scheduler's own, to the nanosecond (the
 *                    CPU clock of a process, clock_gettime()), not the
 *                    ticks of /proc/<pid>/stat, which miss a process that
 *                    runs for less than a millisecond at a time. Kernel
 *                    threads are listed when they are worth a line.
 *   idle             how much of the time since the last report each
 *                    processor had nothing to run (/proc/stat).
 *   idle states      for the first and the last processor: how long it has
 *                    spent in each sleep state the kernel uses, and how
 *                    often it went there (cpuidle in /sys). A virtual
 *                    machine has none: its idle processors are simply
 *                    given back to the host.
 *   frequency        the driver and governor that set the processor's
 *                    speed, and the speed of the first one just now.
 *   package          the processor's energy counter (RAPL, through the
 *                    powercap directory of /sys), as average power since
 *                    the last report. The processor package only.
 *   battery, mains   a laptop's battery: full or emptying, how full, and
 *                    the rate, which on battery is what the whole machine
 *                    draws.
 *   memory           what Linux could still give out (MemAvailable of
 *                    /proc/meminfo) of all it has. The Amiga's memory is
 *                    taken at the start; a number that keeps falling over
 *                    hours is a leak on the Linux side (test "soak").
 *
 * Reading all of it takes a few milliseconds four times in a session.
 */
#define MAX_PROCESSES 256
#define MAX_CPUS 64
#define PF_KTHREAD 0x00200000UL

/* One line of the report under construction: items are added until it is
 * full, then it is printed and begun again.
 */
struct report_line {
    const char *when, *what;
    char items[150];
    unsigned int used, printed;
};

static void line_flush(struct report_line *line)
{
    if (line->used)
        print("session: %s: %s: %s\n", line->when, line->what, line->items);
    line->printed += line->used != 0;
    line->used = 0;
}

static void line_add(struct report_line *line, const char *item)
{
    unsigned int length = 0;

    while (item[length]) ++length;
    if (line->used && line->used + length + 3 > sizeof(line->items))
        line_flush(line);
    line->used += format(line->items + line->used, (unsigned int)sizeof(line->items) - line->used, "%s%s",
                         line->used ? ", " : "", item);
}

/* Reads a small file into "buffer" and takes the line end off. Returns its
 * length, 0 if it cannot be read.
 */
static unsigned int read_small(const char *path, char *buffer, unsigned int size)
{
    long fd = sys(__NR_open, path, 0 /* O_RDONLY */);
    long length = fd < 0 ? 0 : sys(__NR_read, fd, buffer, size - 1);

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    if (length < 0)
        length = 0;
    while (length && (buffer[length - 1] == '\n' || buffer[length - 1] == ' '))
        --length;
    buffer[length] = 0;
    return (unsigned int)length;
}

/* The number a file of /sys holds; "otherwise" if it has none. */
static unsigned long read_number(const char *path, unsigned long otherwise)
{
    char digits[32];
    unsigned long number = 0;

    if (!read_small(path, digits, sizeof(digits)) || digits[0] < '0' || digits[0] > '9')
        return otherwise;
    for (const char *digit = digits; *digit >= '0' && *digit <= '9'; ++digit)
        number = number * 10 + (unsigned long)(*digit - '0');
    return number;
}

/* The entries of a directory whose names are numbers (processes, threads). */
static unsigned int list_numbers(const char *path, int *numbers, unsigned int limit)
{
    char entries[4096];
    long directory = sys(__NR_open, path, 0x10000 /* O_RDONLY | O_DIRECTORY */), size;
    unsigned int count = 0;

    while (directory >= 0 && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            int number = 0;
            const char *digit = entry->name;

            position += entry->length;
            for (; *digit >= '0' && *digit <= '9'; ++digit) number = number * 10 + (*digit - '0');
            if (digit != entry->name && !*digit && count < limit)
                numbers[count++] = number;
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return count;
}

/* The processor time a process has used, in nanoseconds: its CPU clock, as
 * the scheduler keeps it. (The clock of a single thread can only be read
 * from inside its own process. The emulator's threads are processes of
 * their own to the kernel, made with clone() the way of 2001, so each of
 * them has a line; our own programs have one thread each.)
 */
static unsigned long process_time(int process)
{
    long time[2] = {0, 0};
    /* The clock of another process: its number inverted, then "the
     * scheduler's count" (2). */
    int clock = (int)((~(unsigned int)process << 3) | 2U);

    if (sys(__NR_clock_gettime, clock, time))
        return 0;
    return (unsigned long)time[0] * 1000000000UL + (unsigned long)time[1];
}

static void processes_report(const char *when, long interval_ms)
{
    static struct { int process; unsigned long time; } before[MAX_PROCESSES];
    static unsigned int known;
    static int processes[MAX_PROCESSES];
    struct report_line line = {when, "processor time, as share of one processor since the last report "
                                     "(and ms in all)", "", 0, 0};
    unsigned int count = list_numbers("/proc", processes, MAX_PROCESSES);

    for (unsigned int p = 0; p < count; ++p) {
        char path[64], status[256], name[24], item[64];
        const char *field;
        unsigned long flags = 0, time = process_time(processes[p]), earlier = 0, share;
        unsigned int fields = 0, slot;

        for (slot = 0; slot < known && before[slot].process != processes[p]; ++slot) {}
        if (slot < known)
            earlier = before[slot].time;
        else if (known < MAX_PROCESSES)
            before[known++].process = processes[p];
        if (slot < MAX_PROCESSES)
            before[slot].time = time;
        if (time < 1000000)
            continue;
        (void)format(path, sizeof(path), "/proc/%d/stat", processes[p]);
        if (!read_small(path, status, sizeof(status)))
            continue;
        /* "pid (name) state parent group session terminal foreground flags": the
         * name may hold anything, so count from its last closing bracket. */
        field = status;
        for (const char *at = status; *at; ++at)
            if (*at == ')') field = at;
        for (; *field && fields < 7; ++field)
            fields += *field == ' ';
        for (; *field >= '0' && *field <= '9'; ++field) flags = flags * 10 + (unsigned long)(*field - '0');
        /* In thousandths of the interval. */
        share = interval_ms > 0 && time >= earlier ? (time - earlier) / 1000 / (unsigned long)interval_ms : 0;
        /* A kernel thread is only worth a line if it has done something. */
        if ((flags & PF_KTHREAD) && share < 2 && time < 100000000)
            continue;
        (void)format(path, sizeof(path), "/proc/%d/comm", processes[p]);
        if (!read_small(path, name, sizeof(name)))
            continue;
        (void)format(item, sizeof(item), "%s/%d %lu.%lu%% (%lu)", name, processes[p], share / 10, share % 10,
                     time / 1000000);
        line_add(&line, item);
    }
    line_flush(&line);
}

/* A number in kB from a line of /proc/meminfo ("MemAvailable:  123 kB"),
 * already read into "text"; 0 if the line is not there.
 */
static unsigned long meminfo_kb(const char *name)
{
    for (const char *line = text; *line;) {
        const char *at = line, *wanted = name;

        while (*wanted && *at == *wanted)
            ++at, ++wanted;
        if (!*wanted && *at == ':') {
            unsigned long kb = 0;

            while (*++at == ' ')
                ;
            for (; *at >= '0' && *at <= '9'; ++at)
                kb = kb * 10 + (unsigned long)(*at - '0');
            return kb;
        }
        while (*line && *line != '\n')
            ++line;
        if (*line)
            ++line;
    }
    return 0;
}

static void memory_report(const char *when)
{
    unsigned long total, available;

    if (!read_text("/proc/meminfo"))
        return;
    total = meminfo_kb("MemTotal");
    available = meminfo_kb("MemAvailable");
    if (total)
        print("session: %s: memory: %lu MB that Linux could still give out, of %lu MB\n", when,
              available / 1024, total / 1024);
}

/* /proc/stat has a line for each processor: "cpu3 user nice system idle
 * iowait irq softirq steal ...", in hundredths of a second since Linux
 * started.
 */
static void idle_report(const char *when)
{
    static unsigned long idle_before[MAX_CPUS], all_before[MAX_CPUS];
    static int reported;
    struct report_line line = {when, reported ? "share of the time since the last report with nothing to run"
                                              : "share of the time since Linux started with nothing to run",
                               "", 0, 0};

    if (!read_text("/proc/stat"))
        return;
    reported = 1;
    for (const char *at = text; *at;) {
        if (at[0] == 'c' && at[1] == 'p' && at[2] == 'u' && at[3] >= '0' && at[3] <= '9') {
            unsigned long cpu = 0, idle = 0, all = 0;
            char item[40];

            for (at += 3; *at >= '0' && *at <= '9'; ++at) cpu = cpu * 10 + (unsigned long)(*at - '0');
            for (unsigned int column = 0; column < 8; ++column) {
                unsigned long value = 0;

                while (*at == ' ') ++at;
                for (; *at >= '0' && *at <= '9'; ++at) value = value * 10 + (unsigned long)(*at - '0');
                all += value;
                if (column == 3 || column == 4)
                    idle += value;
            }
            if (cpu < MAX_CPUS && all > all_before[cpu]) {
                unsigned long share = (idle - idle_before[cpu]) * 1000 / (all - all_before[cpu]);

                (void)format(item, sizeof(item), "CPU %lu %lu.%lu%%", cpu, share / 10, share % 10);
                line_add(&line, item);
                idle_before[cpu] = idle;
                all_before[cpu] = all;
            }
        }
        while (*at && *at != '\n') ++at;
        if (*at) ++at;
    }
    line_flush(&line);
}

/* The sleep states of one processor. Returns whether it has any. */
static int states_report(const char *when, unsigned int cpu)
{
    char what[64];
    struct report_line line = {when, what, "", 0, 0};

    (void)format(what, sizeof(what), "idle states of CPU %u since Linux started", cpu);
    for (unsigned int state = 0; state < 12; ++state) {
        char path[96], name[24], item[80];
        unsigned long time, usage;

        (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpuidle/state%u/name", cpu, state);
        if (!read_small(path, name, sizeof(name)))
            break;
        (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpuidle/state%u/time", cpu, state);
        time = read_number(path, 0);
        (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpuidle/state%u/usage", cpu, state);
        usage = read_number(path, 0);
        (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpuidle/state%u/disable", cpu, state);
        (void)format(item, sizeof(item), "%s %lu ms in %lu sleeps%s", name, time / 1000, usage,
                     read_number(path, 0) ? " (switched off)" : "");
        line_add(&line, item);
    }
    line_flush(&line);
    return line.printed != 0;
}

static void frequency_report(const char *when)
{
    char driver[32], governor[32], idle[32];
    unsigned long now = read_number("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", 0);

    if (!read_small("/sys/devices/system/cpu/cpuidle/current_driver", idle, sizeof(idle)))
        (void)format(idle, sizeof(idle), "none");
    if (!read_small("/sys/devices/system/cpu/cpu0/cpufreq/scaling_driver", driver, sizeof(driver)) ||
        !read_small("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", governor, sizeof(governor)))
        print("session: %s: no processor frequency driver; idle driver %s\n", when, idle);
    else
        print("session: %s: processor frequency driver %s, governor %s, CPU 0 at %lu MHz; idle driver %s\n",
              when, driver, governor, now / 1000, idle);
}

/* The energy counters of the processor packages, in microjoules. Returns
 * whether there is one.
 */
static int package_report(const char *when, long now)
{
    static unsigned long energy_before[4];
    static long time_before[4];
    int found = 0;

    for (unsigned int package = 0; package < 4; ++package) {
        char path[80];
        unsigned long energy, range;

        (void)format(path, sizeof(path), "/sys/class/powercap/intel-rapl:%u/energy_uj", package);
        energy = read_number(path, ~0UL);
        if (energy == ~0UL)
            continue;
        found = 1;
        if (time_before[package] && now > time_before[package]) {
            (void)format(path, sizeof(path), "/sys/class/powercap/intel-rapl:%u/max_energy_range_uj", package);
            range = read_number(path, 0);
            /* The counter starts again at zero when it is full. */
            if (energy < energy_before[package])
                energy += range;
            print("session: %s: processor package %u drew %lu mW on average since the last report\n", when,
                  package, (energy - energy_before[package]) / (unsigned long)(now - time_before[package]));
            if (energy >= range && range)
                energy -= range;
        }
        energy_before[package] = energy;
        time_before[package] = now;
    }
    return found;
}

/* Batteries and mains adapters: the directories of /sys/class/power_supply.
 * Returns whether there is one.
 */
static int supply_report(const char *when)
{
    char entries[2048];
    long directory = sys(__NR_open, "/sys/class/power_supply", 0x10000 /* O_RDONLY | O_DIRECTORY */), size;
    int found = 0;

    while (directory >= 0 && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            char path[96], kind[16], status[24];
            unsigned long power, percent, left;

            position += entry->length;
            if (entry->name[0] == '.' || entry->length > 60)
                continue;
            (void)format(path, sizeof(path), "/sys/class/power_supply/%s/type", entry->name);
            if (!read_small(path, kind, sizeof(kind)))
                continue;
            if (text_equal(kind, "Mains")) {
                (void)format(path, sizeof(path), "/sys/class/power_supply/%s/online", entry->name);
                print("session: %s: mains adapter %s: %s\n", when, entry->name,
                      read_number(path, 0) ? "connected" : "not connected, the machine runs on its battery");
                found = 1;
                continue;
            }
            if (!text_equal(kind, "Battery"))
                continue;
            found = 1;
            (void)format(path, sizeof(path), "/sys/class/power_supply/%s/status", entry->name);
            if (!read_small(path, status, sizeof(status)))
                (void)format(status, sizeof(status), "state unknown");
            (void)format(path, sizeof(path), "/sys/class/power_supply/%s/capacity", entry->name);
            percent = read_number(path, 0);
            /* A battery reports either power and energy, or current and
             * charge with the voltage to multiply them by; in millionths. */
            (void)format(path, sizeof(path), "/sys/class/power_supply/%s/power_now", entry->name);
            power = read_number(path, ~0UL);
            (void)format(path, sizeof(path), "/sys/class/power_supply/%s/energy_now", entry->name);
            left = read_number(path, ~0UL);
            if (power == ~0UL || left == ~0UL) {
                unsigned long voltage, current, charge;

                (void)format(path, sizeof(path), "/sys/class/power_supply/%s/voltage_now", entry->name);
                voltage = read_number(path, 0) / 1000;
                (void)format(path, sizeof(path), "/sys/class/power_supply/%s/current_now", entry->name);
                current = read_number(path, 0) / 1000;
                (void)format(path, sizeof(path), "/sys/class/power_supply/%s/charge_now", entry->name);
                charge = read_number(path, 0) / 1000;
                if (power == ~0UL)
                    power = voltage * current;
                if (left == ~0UL)
                    left = voltage * charge;
            }
            print("session: %s: battery %s: %s, %lu%% full, %lu mWh left, rate %lu mW\n", when, entry->name,
                  status, percent, left / 1000, power / 1000);
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return found;
}

/* Keeps the emulator's processor out of the deep sleep states.
 *
 * An idle processor is put to sleep by the kernel, and the deeper the
 * state, the longer it takes to wake: a few microseconds from the lightest
 * (C1: the clock is stopped), up to a millisecond from the deepest, where
 * the core is switched off. The emulator's timer is a signal that has to
 * arrive on time, and now that the emulator sleeps between two of them
 * (the Amiga's STOP), every one of them wakes its processor. So that
 * processor only ever gets the states that wake at once.
 *
 * As a stick is made, this changes nothing: processor.max_cstate=1 on its
 * command line keeps every processor in C1. It is here so that the option
 * can be taken away (mkusb.py --deep-idle) and the other processors, which
 * have nothing to do with the emulator's timing, may sleep as deeply as
 * they can, which is where an idle laptop saves its power. Whether it
 * does is for the power figures of a real start to say: no virtual
 * machine has such states.
 *
 * amithlon_cpu=any leaves the emulator on any processor: then all of them
 * are kept shallow.
 */
#define SHALLOW_US 2

static void idle_protect(void)
{
    char option[8] = "";
    unsigned long emulator = boot_option_number("amithlon_cpu", 0);
    unsigned int closed = 0;
    int every = boot_option_value("amithlon_cpu", option, sizeof(option)) && text_equal(option, "any");

    for (unsigned int cpu = 0; cpu < MAX_CPUS; ++cpu) {
        if (!every && cpu != emulator)
            continue;
        for (unsigned int state = 0; state < 12; ++state) {
            char path[96];
            long fd;

            (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpuidle/state%u/latency", cpu, state);
            if (read_number(path, ~0UL) == ~0UL)
                break;
            if (read_number(path, 0) <= SHALLOW_US)
                continue;
            (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpuidle/state%u/disable", cpu, state);
            fd = sys(__NR_open, path, 1 /* O_WRONLY */);
            if (fd >= 0) {
                closed += sys(__NR_write, fd, "1", 1) == 1;
                (void)sys(__NR_close, fd);
            }
        }
    }
    if (closed && every)
        print("session: no processor may sleep deeply (amithlon_cpu=any): %u idle states switched off\n", closed);
    else if (closed)
        print("session: CPU %lu, the emulator's, is kept out of deep sleep (%u idle states switched off); "
              "the other processors may sleep as deeply as they can\n", emulator, closed);
}

/* Runtime power management. The kernel lets a driver put its device to
 * sleep while it is idle when the device's power/control in /sys says
 * "auto"; which drivers allow that varies, and the reports say which
 * devices did sleep. amithlon.pm=off writes "on" to every device that has
 * "auto", the kernel's own way of keeping it awake, and tells usbcore not
 * to put USB devices plugged in later to sleep (autosuspend=-1); a device
 * of another bus that appears later is kept awake at the next report.
 * That is for measuring what the sleep costs or saves: in speed, in the
 * watts of the reports, in what a device does when it wakes. /sys is
 * read-only here, as the emulator sees it; the writes are made by a child
 * with a writable /sys of its own (writable_sys, sys.h). Left out of the
 * counts: devices that are only software (the serial ports' "base"
 * devices, SCSI hosts and targets), which are asleep whenever unused.
 */
#define O_DIRECTORY_READ 0200000        /* O_RDONLY | O_DIRECTORY */
#define MOST_LISTED 40                  /* devices named in a report */

static int keep_awake;

struct sleep_count {
    unsigned int may, asleep, kept, failed;
};

static int starts_with(const char *name, const char *start)
{
    while (*start && *name == *start) {
        ++name;
        ++start;
    }
    return !*start;
}

static long write_small(const char *path, const char *value)
{
    long fd = sys(__NR_open, path, 1 /* O_WRONLY */), result;
    unsigned int length = 0;

    if (fd < 0)
        return fd;
    while (value[length])
        ++length;
    result = sys(__NR_write, fd, value, length);
    (void)sys(__NR_close, fd);
    return result == (long)length ? 0 : result < 0 ? result : -EIO;
}

/* Every device of every bus in /sys/bus whose power/control is "auto":
 * counted, and named in "asleep" if it is asleep now; or, with
 * keep_awake, set to "on". A device whose runtime_status is "unsupported"
 * has no runtime power management at all and is not counted.
 */
static void devices_sleep(struct sleep_count *count, struct report_line *asleep)
{
    char buses[2048], devices[4096], path[192], value[16];
    long top = sys(__NR_open, "/sys/bus", O_DIRECTORY_READ), size;

    while (top >= 0 && (size = sys(__NR_getdents64, top, buses, sizeof(buses))) > 0)
        for (long at = 0; at < size;) {
            const struct directory_entry *bus = (const void *)(buses + at);
            long list, got;

            at += bus->length;
            if (bus->name[0] == '.')
                continue;
            (void)format(path, sizeof(path), "/sys/bus/%s/devices", bus->name);
            list = sys(__NR_open, path, O_DIRECTORY_READ);
            while (list >= 0 && (got = sys(__NR_getdents64, list, devices, sizeof(devices))) > 0)
                for (long here = 0; here < got;) {
                    const struct directory_entry *device = (const void *)(devices + here);
                    unsigned int supported;

                    here += device->length;
                    if (device->name[0] == '.' || text_equal(bus->name, "serial-base") ||
                        (text_equal(bus->name, "scsi") &&
                         (starts_with(device->name, "host") || starts_with(device->name, "target"))))
                        continue;
                    (void)format(path, sizeof(path), "/sys/bus/%s/devices/%s/power/control", bus->name,
                                 device->name);
                    if (!read_small(path, value, sizeof(value)) || !text_equal(value, "auto"))
                        continue;
                    (void)format(path, sizeof(path), "/sys/bus/%s/devices/%s/power/runtime_status", bus->name,
                                 device->name);
                    supported = read_small(path, value, sizeof(value)) && !text_equal(value, "unsupported");
                    if (keep_awake) {
                        (void)format(path, sizeof(path), "/sys/bus/%s/devices/%s/power/control", bus->name,
                                     device->name);
                        if (write_small(path, "on"))
                            ++count->failed;
                        else
                            count->kept += supported;
                        continue;
                    }
                    if (!supported)
                        continue;
                    ++count->may;
                    if (!text_equal(value, "suspended"))
                        continue;
                    if (++count->asleep <= MOST_LISTED) {
                        (void)format(path, sizeof(path), "%s %s", bus->name, device->name);
                        line_add(asleep, path);
                    }
                }
            if (list >= 0)
                (void)sys(__NR_close, list);
        }
    if (top >= 0)
        (void)sys(__NR_close, top);
}

/* amithlon.pm=off: every device that may sleep is set to "on", by a child
 * with a writable /sys; "when" is 0 at the start, where usbcore is told as
 * well, and the time of the report later.
 */
static void keep_devices_awake(const char *when)
{
    struct sleep_count count = {0, 0, 0, 0};
    long child = sys(__NR_fork), result;
    int status;

    if (child < 0) {
        print("session: amithlon.pm=off: could not start a process to keep the devices awake\n");
        return;
    }
    if (child) {
        (void)sys(__NR_wait4, child, &status, 0, 0);
        return;
    }
    result = writable_sys();
    if (result) {
        print("session: amithlon.pm=off: could not make /sys writable (error %ld): devices may still be put "
              "to sleep\n", -result);
        (void)sys(__NR_exit, 1);
    }
    if (!when && write_small("/sys/module/usbcore/parameters/autosuspend", "-1"))
        print("session: amithlon.pm=off: could not tell usbcore to keep USB devices awake\n");
    devices_sleep(&count, 0);
    if (!when)
        print("session: power management off (amithlon.pm=off): %u devices kept awake that their drivers "
              "could have put to sleep; USB devices plugged in later stay awake too\n", count.kept);
    else if (count.kept)
        print("session: %s: %u more devices kept awake (amithlon.pm=off)\n", when, count.kept);
    if (count.failed)
        print("session: amithlon.pm=off: %u devices could not be set to stay awake\n", count.failed);
    (void)sys(__NR_exit, 0);
}

static void sleep_start(void)
{
    char value[8] = "";

    (void)boot_option_value("amithlon.pm", value, sizeof(value));
    keep_awake = text_equal(value, "off");
    if (keep_awake)
        keep_devices_awake(0);
    else
        print("session: power management on: a driver may put its device to sleep while it is idle "
              "(amithlon.pm=off keeps every device awake)\n");
}

static void sleep_report(const char *when)
{
    struct sleep_count count = {0, 0, 0, 0};
    struct report_line asleep = {when, "asleep", "", 0, 0};

    if (keep_awake) {
        keep_devices_awake(when);
        return;
    }
    devices_sleep(&count, &asleep);
    line_flush(&asleep);
    print("session: %s: %u devices may be put to sleep by their drivers, %u asleep now%s\n", when, count.may,
          count.asleep, count.asleep > MOST_LISTED ? " (the first ones above)" : count.asleep ? " (above)" : "");
}

static void power_report(const char *when)
{
    static long last;
    static int told;
    long now = now_ms();
    unsigned int cpus = 0;
    int measured;

    processes_report(when, now - last);
    idle_report(when);
    while (cpus < MAX_CPUS) {
        char path[64];
        struct stat node;

        (void)format(path, sizeof(path), "/sys/devices/system/cpu/cpu%u", cpus);
        if (sys(__NR_stat, path, &node))
            break;
        ++cpus;
    }
    if (states_report(when, 0) && cpus > 1)
        (void)states_report(when, cpus - 1);
    frequency_report(when);
    sleep_report(when);
    memory_report(when);
    measured = package_report(when, now);
    measured |= supply_report(when);
    if (!measured && !told)
        print("session: %s: this machine has no energy counter and no battery that Linux can read "
              "(a virtual machine has neither): no power figures\n", when);
    told = 1;
    last = now;
}

/* The session has ended by itself, or could not start. */
__attribute__((noreturn))
static void finish(void)
{
    input_report("at the end");
    power_report("at the end");
    print("session: powering off\n");
    power_off();
}

/* Somebody asked for the machine to be switched off or restarted. */
__attribute__((noreturn))
static void end_session(int restart, int button)
{
    print("session: %s: %s in %d seconds, the time AmigaOS gets to write to its disks\n",
          button ? "the power button was pressed" : "the Amiga asked for it",
          restart ? "the PC is restarted" : "the PC is switched off", GRACE_MS / 1000);
    sleep_ms(GRACE_MS);
    input_report("at the end");
    power_report("at the end");
    print("session: %s\n", restart ? "restarting" : "switching off");
    machine_off(restart);
}

int main(void)
{
    static const long report_at[] = {30000, 300000};
    const unsigned long signals = SIGNAL_BIT(SIGCHLD) | SIGNAL_BIT(SIGNAL_POWER_OFF) |
                                  SIGNAL_BIT(SIGNAL_RESTART);
    int ready[2], control[2] = {-1, -1}, status = 0, button_ignored, reports = 0;
    long bridge = -1, supervisor, pid, start, every, next;
    struct stat node;
    char byte = 0, value[8] = "";

    /* From here on these signals wait until the loop below asks for them. */
    signals_block(signals);
    (void)boot_option_value("amithlon.power_button", value, sizeof(value));
    button_ignored = text_equal(value, "off");

    if (sys(__NR_lstat, "/dev/sga", &node) == 0) {
        if (sys(__NR_pipe, ready) || sys(__NR_pipe, control)) {
            print("session: could not create a pipe\n");
            finish();
        }
        bridge = sys(__NR_fork);
        if (bridge == 0) {
            signals_unblock();
            if (sys(__NR_dup2, ready[1], BRIDGE_READY_FD) >= 0 &&
                sys(__NR_dup2, control[0], BRIDGE_CONTROL_FD) >= 0) {
                for (int fd = BRIDGE_CONTROL_FD + 1; fd < 16; ++fd)
                    (void)sys(__NR_close, fd);
                (void)execute("/cdbridge");
            }
            (void)sys(__NR_exit, 127);
        }
        (void)sys(__NR_close, ready[1]);
        (void)sys(__NR_close, control[0]);
        /* The bridge writes one byte when it is ready; if it fails before
         * that, the pipe closes instead. */
        if (bridge < 0 || sys(__NR_read, ready[0], &byte, 1) != 1) {
            print("session: the CD bridge did not start\n");
            finish();
        }
        (void)sys(__NR_close, ready[0]);
    }

    button_report(button_ignored);
    idle_protect();
    sleep_start();
    /* The keys for volume, brightness, keyboard light and pictures of the
     * screen (hotkeys.c). Not
     * needed for anything else: if it fails, it says so and the session
     * goes on. It must not hold the bridge's control pipe open. */
    /* The PowerPC for powerpc.library (userspace/ppc): in the image only
     * when it was built with PPC=1. Like /hotkeys, not needed for the rest. */
    if (sys(__NR_lstat, "/amithlon-ppc", &node) == 0 && sys(__NR_fork) == 0) {
        signals_unblock();
        (void)sys(__NR_close, control[1]);
        (void)execute("/amithlon-ppc");
        print("session: could not start /amithlon-ppc\n");
        (void)sys(__NR_exit, 127);
    }
    if (sys(__NR_fork) == 0) {
        signals_unblock();
        (void)sys(__NR_close, control[1]);
        (void)execute("/hotkeys");
        print("session: could not start /hotkeys\n");
        (void)sys(__NR_exit, 127);
    }
    supervisor = sys(__NR_fork);
    if (supervisor == 0) {
        signals_unblock();
        (void)sys(__NR_close, control[1]);
        /* The emulator is a 32-bit program written for a 32-bit kernel:
         * it expects its stack and the kernel's mappings below 3 GB. The
         * setting is inherited through the supervisor. */
        if (sys(__NR_personality, PER_LINUX32 | ADDR_LIMIT_3GB) >= 0)
            (void)execute("/supervisor");
        (void)sys(__NR_exit, 127);
    }
    if (supervisor < 0) {
        print("session: could not start the supervisor\n");
        finish();
    }
    local_clock_join();
    start = now_ms();
    input_report("at the start");
    power_report("at the start");
    every = (long)boot_option_number("amithlon.power_report", 0) * 1000;
    next = start + every;

    /* As process 1 this also collects every orphaned process; only these
     * two matter. A child that ends sends SIGCHLD, which is one of the
     * signals waited for. No wait is longer than a second: the reports
     * are due at their times, and a signal might have been missed. */
    for (;;) {
        int signal, from_kernel = 0;

        while ((pid = sys(__NR_wait4, -1, &status, WNOHANG, 0)) > 0 && pid != supervisor)
            if (pid == bridge) {
                print("session: the CD bridge has stopped (status 0x%x); ending the session\n",
                      (unsigned int)status);
                (void)sys(__NR_kill, supervisor, SIGKILL);
                finish();
            }
        if (pid == supervisor)
            break;
        signal = signal_wait(signals, 1000, &from_kernel);
        if (signal == SIGNAL_POWER_OFF && from_kernel && button_ignored)
            continue;
        if (signal == SIGNAL_POWER_OFF || signal == SIGNAL_RESTART)
            end_session(signal == SIGNAL_RESTART, from_kernel);
        /* Summer time has begun or ended while the machine was on. */
        if (local_clock_follow())
            print("session: the clocks have changed: local time is now %ld minutes %s UTC. File times on "
                  "the boot medium follow at once, the Amiga at its next reset or start\n",
                  (local_offset < 0 ? -local_offset : local_offset) / 60,
                  local_offset < 0 ? "behind" : "ahead of");
        if (reports < (int)(sizeof(report_at) / sizeof(report_at[0])) && now_ms() - start >= report_at[reports]) {
            const char *when = reports++ ? "after 5 minutes" : "after 30 seconds";

            input_report(when);
            power_report(when);
            /* Not again a moment later. */
            if (every && now_ms() + every / 2 >= next)
                next += every;
        } else if (every && now_ms() >= next) {
            char when[40];

            (void)format(when, sizeof(when), "after %ld seconds", (now_ms() - start) / 1000);
            power_report(when);
            next += every;
        }
    }

    if (status)
        print("session: the supervisor ended with status 0x%x\n", (unsigned int)status);
    else
        print("session: the emulator has exited\n");
    if (bridge > 0) {
        /* Closing the control pipe tells the bridge to stop. */
        (void)sys(__NR_close, control[1]);
        (void)sys(__NR_wait4, bridge, &status, 0, 0);
    }
    finish();
}
