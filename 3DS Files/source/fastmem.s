@ memset and memcpy for the ARM11, in place of the C library's, which store a
@ word at a time. These move eight registers at once. They give the same bytes
@ and the same return value.

    .arm
    .syntax unified

    .section .text.memset, "ax", %progbits
    .align  5
    .global memset
    .type   memset, %function
memset:                             @ r0 dst, r1 value, r2 bytes
    mov     ip, r0
    and     r1, r1, #255
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
1:  tst     ip, #3                  @ bytes up to a word's edge
    beq     2f
    subs    r2, r2, #1
    bxlo    lr
    strb    r1, [ip], #1
    b       1b
2:  subs    r2, r2, #16
    blo     5f
    push    {r4, r5, r6, r7, lr}
    mov     r3, r1
    mov     r4, r1
    mov     r5, r1
    subs    r2, r2, #16
    blo     4f
    mov     r6, r1
    mov     r7, r1
    mov     lr, r1
    push    {r8}
    mov     r8, r1
3:  stmia   ip!, {r1, r3, r4, r5, r6, r7, r8, lr}
    subs    r2, r2, #32
    bhs     3b
    pop     {r8}
4:  tst     r2, #16                 @ r2 is what is left less 32
    stmiane ip!, {r1, r3, r4, r5}
    pop     {r4, r5, r6, r7, lr}
5:  tst     r2, #8                  @ the low four bits count what is left
    strne   r1, [ip], #4
    strne   r1, [ip], #4
    tst     r2, #4
    strne   r1, [ip], #4
    tst     r2, #2
    strbne  r1, [ip], #1
    strbne  r1, [ip], #1
    tst     r2, #1
    strbne  r1, [ip]
    bx      lr
    .size   memset, . - memset

    .section .text.memcpy, "ax", %progbits
    .align  5
    .global memcpy
    .type   memcpy, %function
memcpy:                             @ r0 dst, r1 src, r2 bytes
    eor     r3, r0, r1
    mov     ip, r0
    tst     r3, #3
    bne     7f
1:  tst     ip, #3                  @ bytes up to a word's edge
    beq     2f
    subs    r2, r2, #1
    bxlo    lr
    ldrb    r3, [r1], #1
    strb    r3, [ip], #1
    b       1b
2:  subs    r2, r2, #16
    blo     5f
    push    {r4, r5, r6, r7, r8, lr}
    subs    r2, r2, #16
    blo     4f
    push    {r9}
3:  pld     [r1, #64]
    ldmia   r1!, {r3, r4, r5, r6, r7, r8, r9, lr}
    subs    r2, r2, #32
    stmia   ip!, {r3, r4, r5, r6, r7, r8, r9, lr}
    bhs     3b
    pop     {r9}
4:  tst     r2, #16                 @ r2 is what is left less 32
    ldmiane r1!, {r3, r4, r5, r6}
    stmiane ip!, {r3, r4, r5, r6}
    pop     {r4, r5, r6, r7, r8, lr}
5:  tst     r2, #8                  @ the low four bits count what is left
    ldrne   r3, [r1], #4
    strne   r3, [ip], #4
    ldrne   r3, [r1], #4
    strne   r3, [ip], #4
    tst     r2, #4
    ldrne   r3, [r1], #4
    strne   r3, [ip], #4
    tst     r2, #2
    ldrbne  r3, [r1], #1
    strbne  r3, [ip], #1
    ldrbne  r3, [r1], #1
    strbne  r3, [ip], #1
    tst     r2, #1
    ldrbne  r3, [r1]
    strbne  r3, [ip]
    bx      lr
7:  subs    r2, r2, #1              @ the two never reach a word's edge together
    bxlo    lr
8:  ldrb    r3, [r1], #1
    subs    r2, r2, #1
    strb    r3, [ip], #1
    bhs     8b
    bx      lr
    .size   memcpy, . - memcpy
