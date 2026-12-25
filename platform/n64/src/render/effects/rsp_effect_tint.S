#include <rsp_queue.inc>
    .set noreorder
    .set at

    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand EffectTint, 12
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState

    .align 4
TintLaneBits:
    .half 0, 2, 4, 8, 0, 32, 64, 128
TintLaneScales:
    .half 0, 32768, 16384, 8192, 0, 2048, 1024, 512

    .bss
    .align 4
#define TINT_BYTES 1536
#define TINT_BANDS 100
#define TINT_NATIVE_SATURATE 8
TintBandNext: .ds.b TINT_BYTES
TintBand: .ds.b TINT_BYTES

    .text
/* a0: physical framebuffer, a1: BGR flag in bit 16 and 15-bit tint delta.
 * Every vector contains two of the arcade's low-word-first four-pixel groups.
 * The host has already relinquished its cached copy of the whole framebuffer. */
EffectTint:
    sll s1, a0, 8
    srl s1, s1, 8
    move s5, a2
    li s2, TINT_BANDS
    srl s3, a1, 16
    andi s3, s3, 1
    srl s8, a1, 17
    mtc2 a1, $v19.e0
    vcopy $v19, $v19.e0
    li t3, 5
    beq s8, t3, FlashSolidFill
    nop
    li t3, 31
    mtc2 t3, $v20.e0
    vcopy $v20, $v20.e0
    li t3, 0x03e0
    mtc2 t3, $v21.e0
    vcopy $v21, $v21.e0
    li t3, 0x003e
    mtc2 t3, $v22.e0
    vcopy $v22, $v22.e0
    li t3, 0x8420
    mtc2 t3, $v23.e0
    vcopy $v23, $v23.e0
    li t3, %lo(TintLaneBits)
    lqv $v24, 0, 0, t3
    lqv $v25, 0, 16, t3
    vnor $v26, vzero, vzero
    li t3, 0x8000
    mtc2 t3, $v17.e0
    vcopy $v17, $v17.e0

    /* A danger tint subtracts equal green and blue amounts, with zero
     * red delta. A group with no susceptible red lane can use separate
     * saturating channel subtraction. Prepare masks in framebuffer order. */
    beqz s8, TintFastReady
    nop
    li t3, 4
    beq s8, t3, TintAlphaSetup
    nop
    li t3, 2
    beq s8, t3, FlashNativeMasks
    nop
    bnez s3, TintFastBgr
    nop
    li t3, 0xf800
    li t4, 0x07c0
    andi t5, a1, 0x03e0
    sll t5, t5, 1
    li t6, 0x003e
    srl t7, a1, 9
    andi t7, t7, 0x003e
    b TintFastMasks
    vcopy $v16, K1
TintFastBgr:
    li t3, 0x001f
    li t4, 0x03e0
    andi t5, a1, 0x03e0
    li t6, 0x7c00
    andi t7, a1, 0x7c00
    vcopy $v16, vzero
TintFastMasks:
    mtc2 t3, $v11.e0
    vcopy $v11, $v11.e0
    mtc2 t4, $v12.e0
    vcopy $v12, $v12.e0
    mtc2 t5, $v13.e0
    vcopy $v13, $v13.e0
    mtc2 t6, $v14.e0
    vcopy $v14, $v14.e0
    mtc2 t7, $v15.e0
    vcopy $v15, $v15.e0
    li t3, 0x8000
    mtc2 t3, $v17.e0
    vcopy $v17, $v17.e0
    b TintFastReady
    nop
FlashNativeMasks:
    andi t3, a1, 31
    sll t3, t3, 11
    mtc2 t3, $v18.e0
    vcopy $v18, $v18.e0
    li t3, 0x07c0
    mtc2 t3, $v12.e0
    vcopy $v12, $v12.e0
    li t3, 0xf800
    mtc2 t3, $v13.e0
    vcopy $v13, $v13.e0
    li t3, 0x07fe
    mtc2 t3, $v14.e0
    vcopy $v14, $v14.e0
    li t3, 0x0040
    mtc2 t3, $v15.e0
    vcopy $v15, $v15.e0
    li t3, 2
    mtc2 t3, $v16.e0
    b TintFastReady
    vcopy $v16, $v16.e0
TintAlphaSetup:
    li t3, 0xffff
    beqz s3, TintAlphaMasks
    li t4, 1
    li t3, 0x7fff
    move t4, zero
TintAlphaMasks:
    mtc2 t3, $v11.e0
    vcopy $v11, $v11.e0
    mtc2 t4, $v12.e0
    vcopy $v12, $v12.e0
TintFastReady:
    li t3, 1
    bne s8, t3, TintMasksReady
    nop
    /* Bias native RGBA16 so colored pixels with zero red (2..0x7ff)
     * form the negative interval after signed saturating addition. */
    li t3, 0x7ffe
    mtc2 t3, $v26.e0
    vcopy $v26, $v26.e0
    li t3, 0x7802
    mtc2 t3, $v27.e0
    vcopy $v27, $v27.e0
TintMasksReady:
    vnor $v28, vzero, K1

/* Turn lane flags into incoming carries for two independent four-lane
 * groups. t6 has the outgoing carries, t7 marks lanes that propagate them. */
.macro TintPropagate
    andi t7, t7, 0xee
    sll t6, t6, 1
    addu t6, t6, t7
    xor t6, t6, t7
    mtc2 t6, $v06.e0
    vand $v06, $v24, $v06.e0
    vmudl $v06, $v06, $v25
.endm

.macro TintMarkNative pixel, marker
    vaddc \marker, \pixel, $v26
    vadd \marker, \marker, $v27
.endm

.macro TintNativePair first, second, offset
    vand $v02, \first, $v12
    vand $v03, \second, $v12
    vand $v04, \first, $v14
    vand $v06, \second, $v14
    vsub $v02, $v02, $v13
    vsub $v03, $v03, $v13
    vsub $v04, $v04, $v15
    vsub $v06, $v06, $v15
    vand \first, \first, $v11
    vand \second, \second, $v11
    vge $v02, $v02, vzero
    vge $v03, $v03, vzero
    vge $v04, $v04, vzero
    vge $v06, $v06, vzero
    vor \first, \first, $v16
    vor \second, \second, $v16
    vor $v02, $v02, $v04
    vor $v03, $v03, $v06
    vor \first, \first, $v02
    vor \second, \second, $v03
    sqv \first, 0, \offset, t5
    sqv \second, 0, (\offset+16), t5
.endm

    li s6, %lo(TintBand)
    li s7, %lo(TintBandNext)
    move s0, s1
    move s4, s6
    li t1, TINT_BYTES
    jal DMAIn
    li t0, DMA_SIZE(TINT_BYTES, 1)
TintPrefetch:
    addiu s0, s1, TINT_BYTES
    move s4, s7
    li t1, TINT_BYTES
    jal DMAInAsync
    li t0, DMA_SIZE(TINT_BYTES, 1)
TintBandPixels:
    move t5, s6
    li t4, TINT_BYTES / 16
    li t3, 1
    beq s8, t3, TintNativeBand
    nop

    li t3, TINT_NATIVE_SATURATE
    beq s8, t3, TintNativeUnconditional
    nop
    li t3, 7
    beq s8, t3, TintBgrToRgbaBand
    nop
    li t3, 6
    beq s8, t3, TintBgrGuardedBand
    nop
    beqz s8, TintPackedBand
    li t3, 4
    beq s8, t3, TintAlphaPixels
    nop
    li t3, 3
    beq s8, t3, FlashBgrToRgba
    li t3, 2
    bne s8, t3, TintPixelsGuarded
    nop
    bnez s3, FlashBgrPixels
    nop
    b FlashNativePixels
    nop

TintNativeUnconditional:
    ctc2 zero, $0
TintNativeUnconditionalLoop:
    lqv $v01, 0, 0, t5
    lqv $v05, 0, 16, t5
    lqv $v07, 0, 32, t5
    lqv $v08, 0, 48, t5
    TintNativePair $v01, $v05, 0
    TintNativePair $v07, $v08, 32
    addiu t4, t4, -4
    bnez t4, TintNativeUnconditionalLoop
    addiu t5, t5, 64
    b TintWrite
    nop

TintNativeBand:
    bne s1, s5, TintPixelsGuarded
    ctc2 zero, $0
TintEmptyBandScan:
    lqv $v01, 0, 0, t5
    lqv $v02, 0, 16, t5
    lqv $v03, 0, 32, t5
    lqv $v04, 0, 48, t5
    vxor $v01, $v01, K1
    vxor $v02, $v02, K1
    vxor $v03, $v03, K1
    vxor $v04, $v04, K1
    vor $v01, $v01, $v02
    vor $v03, $v03, $v04
    vor $v01, $v01, $v03
    vne $v01, $v01, vzero
    cfc2 t6, $1
    andi t6, t6, 0xff
    bnez t6, TintPixelsGuarded
    nop
    addiu t4, t4, -4
    bnez t4, TintEmptyBandScan
    addiu t5, t5, 64
    jal DMAWaitIdle
    nop
    b TintAdvance
    nop

TintPixelsGuarded:
    lqv $v01, 0, 0, t5
    lqv $v05, 0, 16, t5
    lqv $v07, 0, 32, t5
    lqv $v08, 0, 48, t5
    /* Check 32 pixels with one scalar read of the vector flags. Keep
     * lanes 0 and 4 free to start each arcade four-pixel group. */
    TintMarkNative $v01, $v02
    TintMarkNative $v05, $v03
    TintMarkNative $v07, $v04
    TintMarkNative $v08, $v06
    vor $v02, $v02, $v03
    vor $v04, $v04, $v06
    vor $v02, $v02, $v04
    vlt $v02, $v02, vzero
    cfc2 t6, $1
    andi t6, t6, 0xee
    bnez t6, TintGuardedGroup
    addiu t9, t5, 64

    TintNativePair $v01, $v05, 0
    TintNativePair $v07, $v08, 32
    b TintNativeAdvance
    move t5, t9
TintGuardedGroup:
    lqv $v01, 0, 0, t5
    TintMarkNative $v01, $v02
    vlt $v02, $v02, vzero
    cfc2 t6, $1
    andi t6, t6, 0xee
    bnez t6, TintCheckDimGuarded
    vand $v18, $v01, $v11
TintDrawFastGuarded:
    /* Lanes zero and four have no incoming borrow. The other lanes'
     * nonzero red component absorbs any incoming borrow before green. */
    vand $v03, $v01, $v12
    vand $v04, $v01, $v14
    vsub $v03, $v03, $v13
    vsub $v04, $v04, $v15
    vge $v03, $v03, vzero
    vge $v04, $v04, vzero
    vor $v02, $v03, $v04
    vor $v02, $v02, $v18
    b TintStoreGuarded
    vor $v02, $v02, $v16
TintCheckDimGuarded:
    /* A zero-red pixel whose green and blue both saturate to zero also
     * stays black through the packed borrow correction. */
    vand $v03, $v01, $v12
    vand $v04, $v01, $v14
    vlt $v03, $v13, $v03
    cfc2 t8, $1
    vlt $v04, $v15, $v04
    cfc2 t7, $1
    or t7, t7, t8
    and t6, t6, t7
    beqz t6, TintDrawFastGuarded
    nop
TintGeneralGuarded:
    vsrl8 $v02, $v01, 11
    vsrl $v03, $v01, 1
    vand $v03, $v03, $v21
    vand $v04, $v01, $v22
    vsll8 $v04, $v04, 9
    vor $v02, $v02, $v03
    vor $v02, $v02, $v04

TintSubtractGuarded:
    /* VCO has lane borrows in the low byte and inequality in the high
     * byte. Propagate only through equal lanes within each four-pixel group. */
    vsubc $v05, $v02, $v19
    cfc2 t6, $0
    srl t7, t6, 8
    nor t7, t7, zero
    TintPropagate
    vsubc $v07, $v05, $v06

    /* A negative 15-bit difference has bit 15 set. The original correction
     * adds bit 15 in those same lanes, overflowing into the next lane and
     * cancelling its incoming borrow. Keep the initial lane difference for
     * that correction, and the propagated difference for the borrow flags. */
    vxor $v08, $v02, $v19
    vxor $v08, $v08, $v07
    vnor $v08, $v08, $v08
    vand $v08, $v08, $v23
    vxor $v09, $v08, $v23
    vaddc $v05, $v05, $v09
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    vand $v05, $v05, $v09

    vand $v02, $v05, $v20
    vsll8 $v02, $v02, 11
    vand $v03, $v05, $v21
    vsll $v03, $v03, 1
    vsrl8 $v04, $v05, 9
    vand $v04, $v04, $v22
    vor $v02, $v02, $v03
    vor $v02, $v02, $v04
    vor $v02, $v02, K1

TintStoreGuarded:
    sqv $v02, 0, 0, t5
    addiu t5, t5, 16
    bne t5, t9, TintGuardedGroup
    nop
TintNativeAdvance:
    addiu t4, t4, -4
    bnez t4, TintPixelsGuarded
    nop
    b TintWrite
    nop

TintBgrGuardedBand:
    li t6, 0x801f
    mtc2 t6, $v28.e0
    vcopy $v28, $v28.e0
    ctc2 zero, $0
    veq $v29, $v24, vzero
    vcopy $v27, K1
    vmrg $v29, $v27, vzero
TintBgrPixelsGuarded:
    lqv $v01, 0, 0, t5
    ctc2 zero, $0
    vor $v18, $v01, $v29
    vand $v18, $v18, $v28
    vlt $v02, vzero, $v18
    cfc2 t6, $1
    andi t6, t6, 0xff
    xori t6, t6, 0xff
    bnez t6, TintBgrGuardedGeneral
    vand $v18, $v01, $v11
    /* With no bit 15 and with nonzero red in lanes that receive a
     * borrow, only green and blue can underflow and need saturation. */
    vand $v03, $v01, $v12
    vand $v04, $v01, $v14
    vsub $v03, $v03, $v13
    vsub $v04, $v04, $v15
    vge $v03, $v03, vzero
    vge $v04, $v04, vzero
    vor $v02, $v03, $v04
    b TintBgrGuardedStore
    vor $v02, $v02, $v18
TintBgrGuardedGeneral:
    vcopy $v02, $v01
    vsubc $v05, $v02, $v19
    cfc2 t6, $0
    srl t7, t6, 8
    nor t7, t7, zero
    TintPropagate
    vsubc $v07, $v05, $v06

    /* A negative 15-bit difference has bit 15 set. The original correction
     * adds bit 15 in those same lanes, overflowing into the next lane and
     * cancelling its incoming borrow. Keep the initial lane difference for
     * that correction, and the propagated difference for the borrow flags. */
    vxor $v08, $v02, $v19
    vxor $v08, $v08, $v07
    vnor $v08, $v08, $v08
    vand $v08, $v08, $v23
    vxor $v09, $v08, $v23
TintBgrGuardedCorrection:
    /* On 15-bit inputs the carry from adding the correction cancels the
     * incoming borrow. Keep the general correction for words using bit 15. */
    ctc2 zero, $0
    vand $v10, $v01, $v17
    veq $v10, $v10, vzero
    cfc2 t6, $1
    andi t6, t6, 0xff
    xori t6, t6, 0xff
    bnez t6, TintBgrGuardedFullCorrection
    nop
    vaddc $v05, $v05, $v09
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    b TintBgrGuardedStore
    vand $v02, $v05, $v09
TintBgrGuardedFullCorrection:
    /* A native BGR plane may retain bit 15. Propagate correction carries
     * explicitly since the 15-bit cancellation argument does not apply. */
    vaddc $v05, $v07, $v09
    cfc2 t6, $0
    ctc2 zero, $0
    veq $v10, $v05, $v26
    cfc2 t7, $1
    TintPropagate
    vaddc $v05, $v05, $v06
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    vand $v02, $v05, $v09

TintBgrGuardedStore:
    sqv $v02, 0, 0, t5
    addiu t4, t4, -1
    bnez t4, TintBgrPixelsGuarded
    addiu t5, t5, 16
    b TintWrite
    nop

TintBgrToRgbaBand:
    li t6, 0x801f
    mtc2 t6, $v28.e0
    vcopy $v28, $v28.e0
    ctc2 zero, $0
    veq $v29, $v24, vzero
    vcopy $v27, K1
    vmrg $v29, $v27, vzero
TintBgrToRgbaPixels:
    lqv $v01, 0, 0, t5
    ctc2 zero, $0
    vor $v18, $v01, $v29
    vand $v18, $v18, $v28
    vlt $v02, vzero, $v18
    cfc2 t6, $1
    andi t6, t6, 0xff
    xori t6, t6, 0xff
    bnez t6, TintBgrToRgbaGeneral
    vand $v18, $v01, $v11
    /* With no bit 15 and with nonzero red in lanes that receive a
     * borrow, only green and blue can underflow and need saturation. */
    vand $v03, $v01, $v12
    vand $v04, $v01, $v14
    vsub $v03, $v03, $v13
    vsub $v04, $v04, $v15
    vge $v03, $v03, vzero
    vge $v04, $v04, vzero
    vsll8 $v18, $v18, 11
    vsll $v03, $v03, 1
    vsrl8 $v04, $v04, 9
    vor $v02, $v18, $v03
    vor $v02, $v02, $v04
    b TintBgrToRgbaWrite
    vor $v02, $v02, K1
TintBgrToRgbaGeneral:
    vcopy $v02, $v01
    vsubc $v05, $v02, $v19
    cfc2 t6, $0
    srl t7, t6, 8
    nor t7, t7, zero
    TintPropagate
    vsubc $v07, $v05, $v06

    /* A negative 15-bit difference has bit 15 set. The original correction
     * adds bit 15 in those same lanes, overflowing into the next lane and
     * cancelling its incoming borrow. Keep the initial lane difference for
     * that correction, and the propagated difference for the borrow flags. */
    vxor $v08, $v02, $v19
    vxor $v08, $v08, $v07
    vnor $v08, $v08, $v08
    vand $v08, $v08, $v23
    vxor $v09, $v08, $v23
TintBgrToRgbaCorrection:
    /* On 15-bit inputs the carry from adding the correction cancels the
     * incoming borrow. Keep the general correction for words using bit 15. */
    ctc2 zero, $0
    vand $v10, $v01, $v17
    veq $v10, $v10, vzero
    cfc2 t6, $1
    andi t6, t6, 0xff
    xori t6, t6, 0xff
    bnez t6, TintBgrToRgbaFullCorrection
    nop
    vaddc $v05, $v05, $v09
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    b TintBgrToRgbaStore
    vand $v02, $v05, $v09
TintBgrToRgbaFullCorrection:
    /* A native BGR plane may retain bit 15. Propagate correction carries
     * explicitly since the 15-bit cancellation argument does not apply. */
    vaddc $v05, $v07, $v09
    cfc2 t6, $0
    ctc2 zero, $0
    veq $v10, $v05, $v26
    cfc2 t7, $1
    TintPropagate
    vaddc $v05, $v05, $v06
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    vand $v02, $v05, $v09

TintBgrToRgbaStore:
    vand $v03, $v02, $v20
    vsll8 $v03, $v03, 11
    vand $v04, $v02, $v21
    vsll $v04, $v04, 1
    vsrl8 $v05, $v02, 9
    vand $v05, $v05, $v22
    vor $v02, $v03, $v04
    vor $v02, $v02, $v05
    vor $v02, $v02, K1
TintBgrToRgbaWrite:
    sqv $v02, 0, 0, t5
    addiu t4, t4, -1
    bnez t4, TintBgrToRgbaPixels
    addiu t5, t5, 16
    b TintWrite
    nop

TintPackedBand:
    bnez s3, TintPixels
    nop
/* Full RGB fades use the exact packed subtraction. Interleave two vectors
 * to hide channel packing latency, keeping their borrow flags separate. */
TintPackedPair:
    lqv $v01, 0, 0, t5
    lqv $v11, 0, 16, t5
    vsrl $v03, $v01, 1
    vsrl $v13, $v11, 1
    vand $v04, $v01, $v22
    vand $v14, $v11, $v22
    vand $v03, $v03, $v21
    vand $v13, $v13, $v21
    vsrl8 $v02, $v01, 11
    vsrl8 $v12, $v11, 11
    vsll8 $v04, $v04, 9
    vsll8 $v14, $v14, 9
    vor $v02, $v02, $v03
    vor $v12, $v12, $v13
    vor $v02, $v02, $v04
    vor $v12, $v12, $v14

    /* Adding shifted borrows to equal-lane bits propagates them until
     * the first unequal lane. XOR removes the original equality bits.
     * Clearing bits 0 and 4 before and after keeps the groups independent. */
    vsubc $v05, $v02, $v19
    cfc2 t6, $0
    vsubc $v15, $v12, $v19
    cfc2 t8, $0
    srl t7, t6, 8
    vxor $v08, $v02, $v19
    nor t7, t7, zero
    vxor $v18, $v12, $v19
    andi t7, t7, 0xee
    sll t6, t6, 1
    addu t6, t6, t7
    xor t6, t6, t7
    andi t6, t6, 0xee
    ctc2 t6, $0
    srl t7, t8, 8
    vsub $v07, $v02, $v19
    nor t7, t7, zero
    andi t7, t7, 0xee
    sll t8, t8, 1
    vxor $v08, $v08, $v07
    addu t8, t8, t7
    xor t8, t8, t7
    andi t8, t8, 0xee
    ctc2 t8, $0
    vnor $v08, $v08, $v08
    vsub $v17, $v12, $v19
    vand $v08, $v08, $v23
    addiu t4, t4, -2
    vxor $v18, $v18, $v17
    vxor $v09, $v08, $v23
    vsrl $v07, $v08, 5
    vnor $v18, $v18, $v18
    vaddc $v05, $v05, $v09
    vsubc $v07, $v08, $v07
    vand $v18, $v18, $v23
    vand $v05, $v05, $v07
    vxor $v09, $v18, $v23
    vsrl $v17, $v18, 5
    vand $v02, $v05, $v20
    vand $v03, $v05, $v21
    vaddc $v15, $v15, $v09
    vsubc $v17, $v18, $v17
    vsrl8 $v04, $v05, 9
    vsll8 $v02, $v02, 11
    vand $v15, $v15, $v17
    vsll $v03, $v03, 1
    vand $v04, $v04, $v22
    vand $v12, $v15, $v20
    vand $v13, $v15, $v21
    vsrl8 $v14, $v15, 9
    vor $v02, $v02, $v03
    vsll8 $v12, $v12, 11
    vsll $v13, $v13, 1
    vand $v14, $v14, $v22
    vor $v02, $v02, $v04
    vor $v12, $v12, $v13
    vor $v14, $v14, K1
    vor $v02, $v02, K1
    vor $v12, $v12, $v14
    sqv $v02, 0, 0, t5
    sqv $v12, 0, 16, t5
    bnez t4, TintPackedPair
    addiu t5, t5, 32
    b TintWrite
    nop

TintPixels:
    lqv $v01, 0, 0, t5
    vcopy $v02, $v01
TintSubtract:
    /* VCO has lane borrows in the low byte and inequality in the high
     * byte. Propagate only through equal lanes within each four-pixel group. */
    vsubc $v05, $v02, $v19
    cfc2 t6, $0
    srl t7, t6, 8
    nor t7, t7, zero
    TintPropagate
    vsubc $v07, $v05, $v06

    /* A negative 15-bit difference has bit 15 set. The original correction
     * adds bit 15 in those same lanes, overflowing into the next lane and
     * cancelling its incoming borrow. Keep the initial lane difference for
     * that correction, and the propagated difference for the borrow flags. */
    vxor $v08, $v02, $v19
    vxor $v08, $v08, $v07
    vnor $v08, $v08, $v08
    vand $v08, $v08, $v23
    vxor $v09, $v08, $v23
TintBgrCorrection:
    /* On 15-bit inputs the carry from adding the correction cancels the
     * incoming borrow. Keep the general correction for words using bit 15. */
    ctc2 zero, $0
    vand $v10, $v01, $v17
    veq $v10, $v10, vzero
    cfc2 t6, $1
    andi t6, t6, 0xff
    xori t6, t6, 0xff
    bnez t6, TintBgrFullCorrection
    nop
    vaddc $v05, $v05, $v09
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    b TintStore
    vand $v02, $v05, $v09
TintBgrFullCorrection:
    /* A native BGR plane may retain bit 15. Propagate correction carries
     * explicitly since the 15-bit cancellation argument does not apply. */
    vaddc $v05, $v07, $v09
    cfc2 t6, $0
    ctc2 zero, $0
    veq $v10, $v05, $v26
    cfc2 t7, $1
    TintPropagate
    vaddc $v05, $v05, $v06
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    vand $v02, $v05, $v09

TintStore:
    sqv $v02, 0, 0, t5
    addiu t4, t4, -1
    bnez t4, TintPixels
    addiu t5, t5, 16
    b TintWrite
    nop

/* The arcade add carries red overflow into green and green overflow
 * into blue before saturating each channel. Work in RGBA order. */
FlashNativePixels:
    lqv $v01, 0, 0, t5
    /* The packed native red add leaves green and blue unchanged when
     * no lane carries. In that case all channels are already exact. */
    vaddc $v27, $v01, $v18
    cfc2 t6, $0
    beqz t6, FlashNativeStore
    vor $v02, $v27, K1
    /* Turn each red carry into a mask. Choose the next channel that
     * can absorb a carry, then update the packed result directly. */
    vsub $v03, vzero, vzero
    vand $v04, $v27, $v12
    veq $v04, $v04, $v12
    vmrg $v05, $v16, $v15
    vand $v04, $v27, $v14
    veq $v04, $v04, $v14
    vmrg $v05, vzero, $v05
    vand $v05, $v05, $v03
    vand $v03, $v03, $v13
    vor $v02, $v02, $v03
    vaddc $v02, $v02, $v05
FlashNativeStore:
    sqv $v02, 0, 0, t5
    addiu t4, t4, -1
    bnez t4, FlashNativePixels
    addiu t5, t5, 16
    b TintWrite
    nop

/* BGR keeps bit 15, so propagate the initial add across each original
 * four-pixel word before deriving the five-bit saturation correction. */
FlashBgrPixels:
    lqv $v01, 0, 0, t5
    vaddc $v07, $v01, $v19
    cfc2 t6, $0
    beqz t6, FlashBgrPixelsSaturate
    vxor $v08, $v01, $v19
    veq $v10, $v07, $v26
    cfc2 t7, $1
    TintPropagate
    vaddc $v07, $v07, $v06
FlashBgrPixelsSaturate:
    vxor $v08, $v08, $v07
    vand $v08, $v08, $v23
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    vor $v02, $v07, $v09
    sqv $v02, 0, 0, t5
    addiu t4, t4, -1
    bnez t4, FlashBgrPixels
    addiu t5, t5, 16
    b TintWrite
    nop

FlashBgrToRgba:
    lqv $v01, 0, 0, t5
    vaddc $v07, $v01, $v19
    cfc2 t6, $0
    beqz t6, FlashBgrToRgbaSaturate
    vxor $v08, $v01, $v19
    veq $v10, $v07, $v26
    cfc2 t7, $1
    TintPropagate
    vaddc $v07, $v07, $v06
FlashBgrToRgbaSaturate:
    vxor $v08, $v08, $v07
    vand $v08, $v08, $v23
    vsrl $v09, $v08, 5
    vsubc $v09, $v08, $v09
    vor $v02, $v07, $v09
    vand $v03, $v02, $v20
    vsll8 $v03, $v03, 11
    vand $v04, $v02, $v21
    vsll $v04, $v04, 1
    vsrl8 $v05, $v02, 9
    vand $v05, $v05, $v22
    vor $v03, $v03, $v04
    vor $v03, $v03, $v05
    vor $v03, $v03, K1
    sqv $v03, 0, 0, t5
    addiu t4, t4, -1
    bnez t4, FlashBgrToRgba
    addiu t5, t5, 16
    b TintWrite
    nop
TintAlphaPixels:
    lqv $v01, 0, 0, t5
    vand $v01, $v01, $v11
    vor $v01, $v01, $v12
    sqv $v01, 0, 0, t5
    lqv $v01, 0, 16, t5
    vand $v01, $v01, $v11
    vor $v01, $v01, $v12
    sqv $v01, 0, 16, t5
    lqv $v01, 0, 32, t5
    vand $v01, $v01, $v11
    vor $v01, $v01, $v12
    sqv $v01, 0, 32, t5
    lqv $v01, 0, 48, t5
    vand $v01, $v01, $v11
    vor $v01, $v01, $v12
    sqv $v01, 0, 48, t5
    addiu t4, t4, -4
    bnez t4, TintAlphaPixels
    addiu t5, t5, 64
TintWrite:

    /* Finish the pending prefetch before swapping the buffers. Queue the
     * current write before reading the next band into that same buffer. */
    jal DMAWaitIdle
    nop
    move s0, s5
    move s4, s6
    li t1, TINT_BYTES
    jal DMAOutAsync
    li t0, DMA_SIZE(TINT_BYTES, 1)
TintAdvance:
    addiu s2, s2, -1
    beqz s2, TintDrain
    addiu s1, s1, TINT_BYTES
    addiu s5, s5, TINT_BYTES
    move t3, s6
    move s6, s7
    move s7, t3
    sltiu t3, s2, 2
    beqz t3, TintPrefetch
    nop
    b TintBandPixels
    nop
TintDrain:
    jal DMAWaitIdle
    nop
    ctc2 zero, $0
    j RSPQ_Loop
    nop

/* Solid color was packed by the host. Reuse one uniform DMA band. */
FlashSolidFill:
    li t5, %lo(TintBand)
    li t4, TINT_BYTES / 64
FlashSolidBuild:
    sqv $v19, 0, 0, t5
    sqv $v19, 0, 16, t5
    sqv $v19, 0, 32, t5
    sqv $v19, 0, 48, t5
    addiu t4, t4, -1
    bnez t4, FlashSolidBuild
    addiu t5, t5, 64
FlashSolidWrite:
    move s0, s5
    li s4, %lo(TintBand)
    li t1, TINT_BYTES
    jal DMAOut
    li t0, DMA_SIZE(TINT_BYTES, 1)
    addiu s2, s2, -1
    bnez s2, FlashSolidWrite
    addiu s5, s5, TINT_BYTES
    j RSPQ_Loop
    nop
