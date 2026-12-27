ENTRY(o4hook_entry)
MEMORY
{
    HOOK_ITCM (rx) : ORIGIN = 0x00058000, LENGTH = 0x8000
    HOOK_RAM  (rw) : ORIGIN = 0x61180000, LENGTH = 0x10000
}
SECTIONS
{
    .text : {
        KEEP(*(.text.entry))
        *(.text .text.*)
        *(.rodata .rodata.*)
    } > HOOK_ITCM
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end = .;
    } > HOOK_RAM
    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment)
        *(.note*)
    }
}
