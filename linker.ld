ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);  /* Flags 5: Read + Execute */
    data PT_LOAD FLAGS(6);  /* Flags 6: Read + Write */
}

SECTIONS
{
    /* Load kernel at 1 MiB physical address (leave low 1MB for BIOS/IVT/VGA) */
    . = 1M;

    kernel_start = .;

    /* Multiboot header must reside in the first 8 KiB */
    .multiboot : ALIGN(4)
    {
        KEEP(*(.multiboot))
    } :text

    .text : ALIGN(16)
    {
        *(.text)
        *(.text.*)
    } :text

    .rodata : ALIGN(16)
    {
        *(.rodata)
        *(.rodata.*)
    } :text

    .data : ALIGN(4K)
    {
        *(.data)
        *(.data.*)
    } :data

    .bss : ALIGN(4K)
    {
        *(COMMON)
        *(.bss)
        *(.bss.*)
    } :data

    kernel_end = .;

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame)
    }
}
