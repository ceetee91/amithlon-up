/* warp3d.elf for the emulator's ELF loader of 2001 (ld -r -T elf.ld).
 *
 * The loader AllocMem()s the file's size, reads the file in and relocates
 * it where it lies: a section is used at its offset in the file. A NOBITS
 * .bss has no room of its own there, and would lie on what follows it
 * (the symbol table, or strings); so the zeroed data goes into .data, as
 * zeros in the file. One section each of code, constants and data, at
 * address 0 as ld -r gives them. */
SECTIONS
{
    .text 0 : { *(.text .text.*) }
    .rodata 0 : { *(.rodata .rodata.*) }
    .data 0 : { *(.data .data.*) *(.bss .bss.*) *(COMMON) BYTE(0) }
    /DISCARD/ : { *(.comment) *(.note.*) *(.eh_frame) }
}
