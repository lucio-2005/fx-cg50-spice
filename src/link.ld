/* Joins the simulator and its libraries into one object for mpy_ld. The core's
   variables stay together: front.c restores them before each run. All of a
   native module is loaded in RAM, so .data.rel.ro can be written to. */
SECTIONS
{
    .text 0 : { *(.text .text.*) }
    .rodata 0 : { *(.rodata .rodata.*) }
    .data.rel.ro 0 : {
        . = ALIGN(8);
        ___start_core_data = .;
        *core.o(.data .data.*)
        ___stop_core_data = .;
        *(.data .data.*)
    }
    .bss 0 : {
        . = ALIGN(8);
        ___start_core_bss = .;
        *core.o(.bss .bss.* COMMON)
        ___stop_core_bss = .;
        *(.bss .bss.* COMMON)
    }
}
