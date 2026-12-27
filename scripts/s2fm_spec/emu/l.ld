SECTIONS{ .b 0:{KEEP(*(.b))} .text 0x100000:{KEEP(*(.text._start)) *(.text*) *(.rodata*)} .bss 0x20320000(NOLOAD):{*(.bss*) *(COMMON)} }
