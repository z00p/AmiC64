/* ppcsid: the entry. The blob was just written by the 68k: throw away anything the PPC may still have translated from the
 * same addresses, then run. r2 and r13 belong to the library and are not used (-msdata=none). */
    .section .text.start,"ax"
    .globl ppc_start
ppc_start:
    mflr 0
    stw 0,4(1)
    stwu 1,-16(1)
    lis 3,__image_start@ha
    addi 3,3,__image_start@l
    lis 4,__image_end@ha
    addi 4,4,__image_end@l
1:  dcbst 0,3
    icbi 0,3
    addi 3,3,32
    cmplw 3,4
    blt 1b
    sync
    isync
    bl ppc_serve
    lwz 0,20(1)
    mtlr 0
    addi 1,1,16
    blr
