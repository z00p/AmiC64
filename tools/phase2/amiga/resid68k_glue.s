; AmiC64: C-callable glue for resid-68k (K-P Koljonen's 68k port of reSID 0.16, GPL v2).
; resid-68k takes its arguments in registers and uses d0-a6; these wrappers take GCC's stack
; arguments and keep d2-d7/a2-a6 for the caller. resid-68k.s is included as is (ext/resid-68k,
; read only); assemble with vasmm68k_mot -Faout -m68040 -I<resid-68k> -I<NDK include>.

        include "resid-68k.s"

        section text,code

        xdef    _r68k_size
        xdef    _r68k_construct
        xdef    _r68k_configure
        xdef    _r68k_write
        xdef    _r68k_read_osc3
        xdef    _r68k_read_env3
        xdef    _r68k_clock
        xdef    _r68k_reset

SAVED = 11*4+4                          ; d2-d7/a2-a6 + return address

; long r68k_size(void)
_r68k_size:
        move.l  #resid_SIZEOF,d0
        rts

; void r68k_construct(void *obj)
; once per SID: constructs the data block, enables both filters, resets
_r68k_construct:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a0
        jsr     sid_constructor
        move.l  SAVED+0(sp),a0
        moveq   #1,d0
        jsr     sid_enable_filter
        move.l  SAVED+0(sp),a0
        moveq   #1,d0
        jsr     sid_enable_external_filter
        move.l  SAVED+0(sp),a0
        jsr     sid_reset
        movem.l (sp)+,d2-d7/a2-a6
        rts

; void *r68k_configure(void *obj, long chip_model, long method, long rate, long clock_hz)
; chip model and sampling only, keeping the running state (VICE calls init again when the model,
; method or rate changes). Returns the clock routine for the method (NULL if refused).
_r68k_configure:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a0
        move.l  SAVED+4(sp),d0
        jsr     sid_set_chip_model
        move.l  SAVED+0(sp),a0
        move.l  SAVED+16(sp),d0
        move.l  SAVED+8(sp),d1
        move.l  SAVED+12(sp),d2
        jsr     sid_set_sampling_parameters
        tst.l   d0
        beq.s   .fail
        move.l  a1,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts
.fail:
        moveq   #0,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts

; void r68k_write(void *obj, long reg, long value)
_r68k_write:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a0
        move.l  SAVED+4(sp),d1
        move.l  SAVED+8(sp),d0
        jsr     sid_write
        movem.l (sp)+,d2-d7/a2-a6
        rts

; long r68k_read_osc3(void *obj)
_r68k_read_osc3:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a0
        jsr     sid_readOSC3
        movem.l (sp)+,d2-d7/a2-a6
        rts

; long r68k_read_env3(void *obj)
_r68k_read_env3:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a0
        jsr     sid_readENV3
        movem.l (sp)+,d2-d7/a2-a6
        rts

; long r68k_clock(void *routine, void *obj, long cycles, long limit, void *buf, void *buf2)
; runs the chip for cycles and writes at most limit samples; returns samples written.
; buf2 is the low-byte buffer of the 14-bit methods (buf then holds the high bytes).
_r68k_clock:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a3
        move.l  SAVED+4(sp),a0
        move.l  SAVED+8(sp),d0
        move.l  SAVED+12(sp),d1
        move.l  SAVED+16(sp),a1
        move.l  SAVED+20(sp),a2
        jsr     (a3)
        movem.l (sp)+,d2-d7/a2-a6
        rts

; void r68k_reset(void *obj)
_r68k_reset:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  SAVED+0(sp),a0
        jsr     sid_reset
        movem.l (sp)+,d2-d7/a2-a6
        rts
