@ 64-битное деление по AEABI: частное в r0:r1, остаток в r2:r3.
    .syntax unified
    .arm
    .text

    .global __aeabi_uldivmod
    .type __aeabi_uldivmod, %function
__aeabi_uldivmod:
    push {r4, lr}
    sub sp, sp, #16
    add r4, sp, #8          @ место для остатка
    str r4, [sp]            @ 5-й аргумент (указатель) - на стеке
    bl cg_udivmoddi4
    ldr r2, [sp, #8]
    ldr r3, [sp, #12]
    add sp, sp, #16
    pop {r4, lr}
    bx lr

    .global __aeabi_ldivmod
    .type __aeabi_ldivmod, %function
__aeabi_ldivmod:
    push {r4, lr}
    sub sp, sp, #16
    add r4, sp, #8
    str r4, [sp]
    bl cg_divmoddi4
    ldr r2, [sp, #8]
    ldr r3, [sp, #12]
    add sp, sp, #16
    pop {r4, lr}
    bx lr
