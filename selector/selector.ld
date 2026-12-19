ENTRY(selector_reset)
MEMORY { IMAGE (rx) : ORIGIN = 0x24000000, LENGTH = 0x3fff0 }
SECTIONS {
 .vectors : { KEEP(*(.vectors)) } > IMAGE
 .text : { *(.text*) . = ALIGN(4); } > IMAGE
 .payload : { *(.payload*) . = ALIGN(4); } > IMAGE
 /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
