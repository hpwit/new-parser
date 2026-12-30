# the start of a test on QEMU's "virt" RISC-V machine: the stack, the
# floating point unit on, the zeroed data, then main()
    .section .init
    .globl _start
_start:
    la sp, _stack_top
    li t0, 0x6000            # mstatus.FS: dirty
    csrs mstatus, t0
    csrw fcsr, zero
    la t0, trap
    csrw mtvec, t0
    la t0, __bss_start
    la t1, _end
1:  bgeu t0, t1, 2f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 1b
2:  .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    call main
    li a0, 0
    j _exit
    .align 2
trap:
    csrr a0, mcause
    csrr a1, mepc
    csrr a2, mtval
    j trapped
