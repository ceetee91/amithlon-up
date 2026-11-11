/* SPDX-License-Identifier: GPL-2.0-only */
/* The Amiga switching the PC off, or starting it again.
 *
 * The Amithlon update came with a command for that, "reboot" (and "reboot
 * powerdown"), whose x86 half, reboot.elf, makes Linux's reboot() system
 * call from inside the emulator. Made as it stands, the call would take
 * effect at once: the kernel switches the machine off without writing
 * anything out, and the Amiga's disks here are files on a FAT file system.
 *
 * So the call is not made. The supervisor answers it with success and asks
 * process 1, /session, to end the session in good order (session.c), which
 * takes a couple of seconds in which AmigaOS runs on and writes what it
 * has to write. "reboot powerdown" asks for the power-off first and, since
 * it has returned, for a restart right after it; only the first request
 * of a session counts.
 *
 * The other commands of reboot(), which only change what Ctrl-Alt-Del
 * does, are left to the kernel.
 */
#define REBOOT_RESTART 0x01234567U
#define REBOOT_HALT 0xcdef0123U
#define REBOOT_POWER_OFF 0x4321fedcU

/* A task is about to call reboot() with this command. */
static void power_call_entry(struct task *task, __u32 command)
{
    static int asked;

    if (command != REBOOT_RESTART && command != REBOOT_HALT && command != REBOOT_POWER_OFF)
        return;
    call_cancel(task, 0);
    if (asked)
        return;
    asked = 1;
    print("supervisor: the Amiga asks for the PC to be %s\n",
          command == REBOOT_RESTART ? "started again" : "switched off");
    (void)sys(__NR_kill, 1, command == REBOOT_RESTART ? SIGNAL_RESTART : SIGNAL_POWER_OFF);
}
