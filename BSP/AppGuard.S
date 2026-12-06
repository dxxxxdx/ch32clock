#include "AppGuard.h"

    .section .text.BSP_AppGuard_Run,"ax",@progbits
    .balign 4
    .global BSP_AppGuard_Run
    .type BSP_AppGuard_Run, @function
/* 保存 Run 调用点的 ABI 现场；a0=self，a1=entry，a2=context。 */
BSP_AppGuard_Run:
    li t0, 0x88
    csrrc t1, 0x800, t0
    sw sp, APP_GUARD_SP_OFFSET(a0)
    sw ra, APP_GUARD_RA_OFFSET(a0)
    sw gp, APP_GUARD_GP_OFFSET(a0)
    sw tp, APP_GUARD_TP_OFFSET(a0)
    sw s0, APP_GUARD_S0_OFFSET+0(a0)
    sw s1, APP_GUARD_S0_OFFSET+4(a0)
    sw s2, APP_GUARD_S0_OFFSET+8(a0)
    sw s3, APP_GUARD_S0_OFFSET+12(a0)
    sw s4, APP_GUARD_S0_OFFSET+16(a0)
    sw s5, APP_GUARD_S0_OFFSET+20(a0)
    sw s6, APP_GUARD_S0_OFFSET+24(a0)
    sw s7, APP_GUARD_S0_OFFSET+28(a0)
    sw s8, APP_GUARD_S0_OFFSET+32(a0)
    sw s9, APP_GUARD_S0_OFFSET+36(a0)
    sw s10, APP_GUARD_S0_OFFSET+40(a0)
    sw s11, APP_GUARD_S0_OFFSET+44(a0)
    sw t1, APP_GUARD_IRQ_OFFSET(a0)
    csrr t0, mscratch
    sw t0, APP_GUARD_SCRATCH_OFFSET(a0)
    csrw mscratch, a0

    mv s0, a0
    mv s1, a1
    mv s2, a2
    call BSP_AppGuard_Begin
    lw t0, APP_GUARD_IRQ_OFFSET(s0)
    andi t0, t0, 0x88
    csrs 0x800, t0
    mv a0, s2
    jalr s1

    li t0, 0x88
    csrc 0x800, t0
    mv a0, s0
    call BSP_AppGuard_End
    j .LguardRestore
    .size BSP_AppGuard_Run, .-BSP_AppGuard_Run

    .section .text.BSP_AppGuard_Abort,"ax",@progbits
    .balign 4
    .global BSP_AppGuard_Abort
    .type BSP_AppGuard_Abort, @function
/* 仅在主循环上下文执行：中断路径先 mret，不能从 ISR 直接跳到本入口。 */
BSP_AppGuard_Abort:
    li t0, 0x88
    csrc 0x800, t0
    csrr s0, mscratch
    lw sp, APP_GUARD_SP_OFFSET(s0)
    mv a0, s0
    call BSP_AppGuard_End
    li a0, 1

/* a0 为 Run 返回值；不再访问 App 的栈帧，归还原管理器的 sp 和全部被调用者保存寄存器。 */
.LguardRestore:
    mv t0, s0
    lw t1, APP_GUARD_SCRATCH_OFFSET(t0)
    csrw mscratch, t1
    lw sp, APP_GUARD_SP_OFFSET(t0)
    lw ra, APP_GUARD_RA_OFFSET(t0)
    lw gp, APP_GUARD_GP_OFFSET(t0)
    lw tp, APP_GUARD_TP_OFFSET(t0)
    lw s0, APP_GUARD_S0_OFFSET+0(t0)
    lw s1, APP_GUARD_S0_OFFSET+4(t0)
    lw s2, APP_GUARD_S0_OFFSET+8(t0)
    lw s3, APP_GUARD_S0_OFFSET+12(t0)
    lw s4, APP_GUARD_S0_OFFSET+16(t0)
    lw s5, APP_GUARD_S0_OFFSET+20(t0)
    lw s6, APP_GUARD_S0_OFFSET+24(t0)
    lw s7, APP_GUARD_S0_OFFSET+28(t0)
    lw s8, APP_GUARD_S0_OFFSET+32(t0)
    lw s9, APP_GUARD_S0_OFFSET+36(t0)
    lw s10, APP_GUARD_S0_OFFSET+40(t0)
    lw s11, APP_GUARD_S0_OFFSET+44(t0)
    lw t1, APP_GUARD_IRQ_OFFSET(t0)
    andi t1, t1, 0x88
    csrs 0x800, t1
    ret
    .size BSP_AppGuard_Abort, .-BSP_AppGuard_Abort
