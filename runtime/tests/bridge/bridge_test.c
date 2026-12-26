/* SPDX-License-Identifier: GPL-2.0-only */
/* 68k: loads bridge.elf (x86) and checks the calls the Warp3D bridge
 * needs: a fastcall with three arguments, and a slowcall into x86 code
 * that makes a Linux system call from inside the emulator's process.
 * Prints "bridge: PASS" or "bridge: FAIL ..."; the x86 side logs through
 * the emulator (serial.log). */
#include <stdio.h>
#include "../../amiga/include/amithlon_elf.h"

int main(void)
{
    void *elf = amithlon_open_elf("bridge.elf");
    native_fn add, syscall_test;
    unsigned int sum, pid;

    printf("bridge: open_elf gave %p\n", elf);
    if (!elf) {
        printf("bridge: FAIL open_elf\n");
        return 20;
    }
    add = amithlon_fastcall(amithlon_find_symbol(elf, "bridge_add"));
    syscall_test = amithlon_slowcall(amithlon_find_symbol(elf, "bridge_getpid"));
    if (!add || !syscall_test) {
        printf("bridge: FAIL symbols %p %p\n", (void *)add, (void *)syscall_test);
        return 20;
    }
    sum = add(1, 20, 300);
    pid = syscall_test(0, 0, 0);
    amithlon_close_elf(elf);
    printf("bridge: add(1,20,300)=%u getpid=%u\n", sum, pid);
    printf(sum == 321 && pid > 0 && pid < 4194304 ? "bridge: PASS\n" : "bridge: FAIL values\n");
    return 0;
}
