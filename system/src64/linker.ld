ENTRY(kmain)
SECTIONS
{
    . = 0x11000;
    .text : { *(.text.kmain) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(COMMON) *(.bss*) }
    _kernel_end = .;
}
