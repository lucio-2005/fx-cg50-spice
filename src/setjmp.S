! setjmp and longjmp for the registers a function must preserve.
    .text
    .align 2
    .global _setjmp
    .global _longjmp
_setjmp:
    add #36, r4
    sts.l pr, @-r4
    mov.l r15, @-r4
    mov.l r14, @-r4
    mov.l r13, @-r4
    mov.l r12, @-r4
    mov.l r11, @-r4
    mov.l r10, @-r4
    mov.l r9, @-r4
    mov.l r8, @-r4
    rts
    mov #0, r0
_longjmp:
    mov.l @r4+, r8
    mov.l @r4+, r9
    mov.l @r4+, r10
    mov.l @r4+, r11
    mov.l @r4+, r12
    mov.l @r4+, r13
    mov.l @r4+, r14
    mov.l @r4+, r15
    lds.l @r4+, pr
    rts
    mov r5, r0
