/* SPDX-License-Identifier: MIT */
/* Runs a static PowerPC Linux ELF program (the test programs) on our CPU,
 * with the two system calls they use, write and exit: the same program
 * runs under qemu-powerpc, and the outputs are compared (run.sh).
 *     ppc_run program.elf [--stats]   exits with the program's code */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../../userspace/ppc/ppc_cpu.h"

#define MEMORY (512u << 20)
#define STACK_TOP 0x1ff00000u

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }

static int exit_code;

static int syscall_handler(struct ppc_cpu *cpu)
{
    switch (cpu->gpr[0]) {
    case 1:
        exit_code = (int)cpu->gpr[3];
        return 1;
    case 4: {
        uint32_t address = cpu->gpr[4], n = cpu->gpr[5];

        if ((uint64_t)address + n > cpu->size) {
            cpu->gpr[3] = (uint32_t)-14;
            cpu->cr |= 1u << 28;
            return 0;
        }
        fflush(stdout);
        cpu->gpr[3] = (uint32_t)write((int)cpu->gpr[3], cpu->base + address, n);
        cpu->cr &= ~(1u << 28);
        return 0;
    }
    default:
        cpu->gpr[3] = (uint32_t)-38;
        cpu->cr |= 1u << 28;
        return 0;
    }
}

int main(int argc, char **argv)
{
    static struct ppc_cpu cpu;
    uint8_t *memory = calloc(1, MEMORY), *file;
    FILE *f;
    long size;
    enum ppc_stop why;
    struct timespec t0, t1;

    if (argc < 2 || !memory)
        return 2;
    f = fopen(argv[1], "rb");
    if (!f)
        return 2;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    file = malloc((size_t)size);
    if (!file || fread(file, 1, (size_t)size, f) != (size_t)size)
        return 2;
    fclose(f);
    if (memcmp(file, "\177ELF\1\2", 6) || be16(file + 18) != 20) {
        fprintf(stderr, "ppc_run: not a 32-bit big-endian PowerPC ELF\n");
        return 2;
    }
    ppc_reset(&cpu, memory, MEMORY);
#ifdef PPC_JIT
    if (getenv("PPC_JIT") && ppc_jit_enable(&cpu)) {
        fprintf(stderr, "ppc_run: no JIT\n");
        return 2;
    }
#endif
    for (uint32_t i = 0, phoff = be32(file + 28), n = be16(file + 44); i < n; ++i) {
        const uint8_t *ph = file + phoff + i * be16(file + 42);

        if (be32(ph) == 1) {
            uint32_t offset = be32(ph + 4), vaddr = be32(ph + 8), filesz = be32(ph + 16), memsz = be32(ph + 20);

            if ((uint64_t)vaddr + memsz > STACK_TOP - 0x100000) {
                fprintf(stderr, "ppc_run: segment at 0x%08x does not fit\n", vaddr);
                return 2;
            }
            memcpy(memory + vaddr, file + offset, filesz);
        }
    }
    cpu.pc = be32(file + 24);
    cpu.gpr[1] = STACK_TOP;
    cpu.syscall = syscall_handler;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    do
        why = ppc_run(&cpu, 1u << 30);
    while (why == PPC_LIMIT);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fflush(stdout);
    if (why != PPC_SYSCALL) {
        fprintf(stderr, "ppc_run: stopped (%d) at 0x%08x, instruction 0x%08x\n", why, cpu.pc,
                ppc_read32(&cpu, cpu.pc));
        return 99;
    }
    if (argc > 2 && !strcmp(argv[2], "--stats")) {
        double s = (double)(t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;

        fprintf(stderr, "ppc_run: %llu instructions in %.3f s, %.1f million a second\n",
                (unsigned long long)cpu.instructions, s, (double)cpu.instructions / s / 1e6);
    }
    return exit_code;
}
