/* bootx64.elf, position independent: tools/elf2efi.py makes the PE of it.
 * Code and data on pages of their own: a firmware that enforces W^X wants
 * no page both writable and executable. */
ENTRY(efi_main)
SECTIONS
{
    . = 0x1000;
    .text : { *(.text .text.*) }
    . = ALIGN(4096);
    .data : { *(.rodata .rodata.*) *(.data .data.*) *(.got .got.*) *(.bss .bss.*) *(COMMON) . = ALIGN(4096); }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) *(.interp) *(.dyn*) *(.hash) }
}
