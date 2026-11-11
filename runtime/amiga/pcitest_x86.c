// SPDX-License-Identifier: GPL-2.0-only
/* A test "driver" for regress.py: x86 code that AmigaOS loads into the
 * emulator, the way the x86 half of every Amithlon driver is loaded
 * (docs/ARCHITECTURE.md, 2.4), and that drives a PCI card through the
 * emulator's PCI functions, like powerpci.library does for 68k drivers.
 *
 * The card is QEMU's "edu" teaching device (1234:11e8): one megabyte of
 * memory-mapped registers, and a DMA engine that copies between the PC's
 * memory and a 4 KB buffer inside the card. The test
 *
 *   1. finds the card and takes it (REQUEST, with release code),
 *   2. reads and writes its registers at the address the kernel reports,
 *      which only works if that address is inside the range the emulator
 *      has mapped,
 *   3. allocates Amiga memory with exec's AllocMem and has the card copy
 *      a pattern out of one block and back into another, giving the card
 *      the Amiga pointers as they are.
 *
 * It is built as "elftest.elf", because the 68k program that loads it is
 * the "elftest" of the AmigaOS XL CD, which calls test1(1,2,3) in the file
 * of that name. Results go to the emulator's log, which is the serial log.
 *
 * regress.py compiles this with the host's gcc -m32; nothing is included,
 * the emulator supplies every function at load time.
 */
typedef unsigned int u32;

#define EMULATOR __attribute__((regparm(3)))	/* how the emulator's own functions take arguments */

int write_log(const char *format, ...);
u32 call68k(u32 address, u32 d0, u32 d1, u32 a0, u32 a1, u32 a6);
u32 pci_find_device(u32 vendor, u32 device, u32 after) EMULATOR;
u32 pci_request(u32 handle, const char *name, const unsigned char *release_code) EMULATOR;
u32 pci_release(u32 handle) EMULATOR;
u32 pci_read_conf_word(u32 handle, u32 offset) EMULATOR;
u32 pci_write_conf_word(u32 handle, u32 offset, u32 value) EMULATOR;
u32 pci_get_base_start(u32 handle, u32 number) EMULATOR;
u32 pci_get_base_end(u32 handle, u32 number) EMULATOR;
u32 pci_get_irq(u32 handle) EMULATOR;

void *test1(int a, int b, int c) EMULATOR;

#define EDU_ID 0x00
#define EDU_LIVENESS 0x04
#define EDU_INTERRUPT_STATUS 0x24
#define EDU_INTERRUPT_RAISE 0x60
#define EDU_INTERRUPT_ACK 0x64
#define EDU_DMA_SOURCE 0x80
#define EDU_DMA_DESTINATION 0x88
#define EDU_DMA_COUNT 0x90
#define EDU_DMA_COMMAND 0x98
#define EDU_DMA_RUN 1
#define EDU_DMA_TO_MEMORY 2
#define EDU_BUFFER 0x40000	/* the card's own buffer, as a DMA address */

#define BLOCK 4096
#define MEMF_PUBLIC 1
#define MEMF_CLEAR 0x10000

/* When the Amiga is reset: write 0 to the card's liveness register (region
 * 0, long, offset 4), which then reads as all ones. regress.py resets the
 * Amiga and looks for that in the log of the next run.
 */
static const unsigned char release_code[] = {
    0, 0, 0x80, EDU_LIVENESS, 0, 0, 0, 0,
    0, 0, 0,	/* end */
};

static u32 swap(u32 value)
{
    return __builtin_bswap32(value);
}

/* exec.library, which keeps its base at address 4 in 68k byte order. */
static u32 exec_call(int offset, u32 d0, u32 d1, u32 a0, u32 a1)
{
    u32 exec = swap(*(volatile u32 *)4);

    return call68k(exec + (u32)offset, d0, d1, a0, a1, exec);
}

static int dma(volatile u32 *card, u32 source, u32 destination, u32 command)
{
    int patience;

    card[EDU_DMA_SOURCE / 4] = source;
    card[EDU_DMA_DESTINATION / 4] = destination;
    card[EDU_DMA_COUNT / 4] = BLOCK;
    card[EDU_DMA_COMMAND / 4] = command | EDU_DMA_RUN;
    /* The card takes a tenth of a second and then clears the bit. */
    for (patience = 20000000; patience; --patience)
        if (!(card[EDU_DMA_COMMAND / 4] & EDU_DMA_RUN))
            return 1;
    return 0;
}

void *test1(int a, int b, int c)
{
    u32 handle, start, end, command, result;
    volatile u32 *card;
    unsigned char *out, *back;
    int i, same;

    (void)a; (void)b; (void)c;
    handle = pci_find_device(0x1234, 0x11e8, 0);
    if (!handle) {
        write_log("PCITEST no edu card\n");
        return 0;
    }
    start = pci_get_base_start(handle, 0);
    end = pci_get_base_end(handle, 0);
    write_log("PCITEST card %08x memory %08x-%08x irq %d\n", handle, start, end,
              pci_get_irq(handle));
    result = pci_request(handle, "pcitest", release_code);
    write_log("PCITEST request %d\n", result);
    if (result || start < 0x50000000 || end >= 0xb0000000)
        return 0;

    card = (volatile u32 *)start;
    write_log("PCITEST id %08x\n", card[EDU_ID / 4]);
    write_log("PCITEST liveness after reset %08x\n", card[EDU_LIVENESS / 4]);
    card[EDU_LIVENESS / 4] = 0x12345678;
    write_log("PCITEST liveness %08x\n", card[EDU_LIVENESS / 4]);

    /* The card may only start transfers once its "bus master" bit is set. */
    command = pci_read_conf_word(handle, 4);
    pci_write_conf_word(handle, 4, command | 6);
    write_log("PCITEST command %04x -> %04x\n", command, pci_read_conf_word(handle, 4));

    out = (unsigned char *)exec_call(-198, BLOCK, MEMF_PUBLIC | MEMF_CLEAR, 0, 0);
    back = (unsigned char *)exec_call(-198, BLOCK, MEMF_PUBLIC | MEMF_CLEAR, 0, 0);
    write_log("PCITEST amiga memory %08x %08x\n", (u32)out, (u32)back);
    if (out && back) {
        for (i = 0; i < BLOCK; ++i)
            out[i] = (unsigned char)(i * 7 + (i >> 8) + 1);
        result = (u32)(dma(card, (u32)out, EDU_BUFFER, 0) &&
                       dma(card, EDU_BUFFER, (u32)back, EDU_DMA_TO_MEMORY));
        for (same = 0; same < BLOCK && out[same] == back[same]; ++same) {}
        write_log("PCITEST dma finished %d, %d of %d bytes came back\n", result, same, BLOCK);
    }
    if (out)
        exec_call(-210, BLOCK, 0, 0, (u32)out);	/* FreeMem(a1, d0) */
    if (back)
        exec_call(-210, BLOCK, 0, 0, (u32)back);
    /* The card stays taken: the release code is to run at the reset. */
    return 0;
}
