/* QEMU's "virt" RISC-V machine: its RAM at 0x80000000 */
OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY { ram (rwx) : ORIGIN = 0x80000000, LENGTH = 64M }
SECTIONS
{
  .text : { *(.init) *(.text*) *(.rodata*) *(.srodata*) } > ram
  .data : ALIGN(16) { *(.data*) __global_pointer$ = . + 0x800; *(.sdata*) } > ram
  .bss (NOLOAD) : ALIGN(16) { __bss_start = .; *(.sbss*) *(.bss*) *(COMMON) . = ALIGN(16); } > ram
  _end = .;
  _stack_top = ORIGIN(ram) + LENGTH(ram);
}
