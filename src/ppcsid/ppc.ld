/* ppcsid: one image at 0, moved by the loader (blob.h) */
ENTRY(ppc_start)
SECTIONS {
  . = 0;
  __image_start = .;
  .text : { *(.text.start) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.* .sdata2 .sdata2.*) }
  .ctors : { KEEP(*(.ctors .ctors.* .init_array .init_array.*)) }
  ASSERT(SIZEOF(.ctors) == 0, "a constructor nobody would call")
  .data : { *(.data .data.* .sdata .sdata.* .got .got1 .got2 .plt) }
  . = ALIGN(128);
  __image_end = .;
  .bss : { *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON) }
  . = ALIGN(16);
  __bss_end = .;
  /DISCARD/ : { *(.comment) *(.eh_frame*) *(.gnu.attributes) *(.note*) *(.gcc_except_table*) }
}
