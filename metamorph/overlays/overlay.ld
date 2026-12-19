ENTRY(overlay_reset)
MEMORY { OVR (rwx) : ORIGIN = 0x24070000, LENGTH = 0xfc00 }
SECTIONS {
 .entry : { KEEP(*(.entry)) } > OVR
 .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > OVR
 .data : { *(.data*) . = ALIGN(4); } > OVR
 .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > OVR
 /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) *(.init_array*) }
}

