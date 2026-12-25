#include <rsp_queue.inc>

    .set noreorder
    .set at

    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand FlashFrame, 12
    RSPQ_DefineCommand InverseFrame, 8
    RSPQ_DefineCommand PresentFrame, 8
    RSPQ_EndOverlayHeader
    RSPQ_EmptySavedState

    .bss
    .align 4
BgrBand: .ds.b 1280
RgbBand: .ds.b 1280

    .text
    .macro constant reg, value
    li t3, \value
    mtc2 t3, \reg\().e0
    vcopy \reg, \reg\().e0
    .endm

/* Read two rows, apply the arcade blend, and publish both pixel formats.
 * Each vector contains two independent four-pixel arcade words. Keep the
 * lane-local result for either word unless a carry or borrow can cross lanes. */
FlashFrame:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    /* A zero band count keeps the full-frame command. */
    andi s5, a2, 0xffff
    srl s3, a2, 16
    bnez s3, FlashSetup
    nop
    li s3, 120
FlashSetup:
    constant $v20, 0x8420
    constant $v24, 0x07c0
    constant $v25, 0x003e
    constant $v26, 1
    mtc2 a2, $v10.e0
    vcopy $v10, $v10.e0
FlashBand:
    move s0, s1
    li s4, %lo(BgrBand)
    li t1, 1280
    jal DMAIn
    li t0, DMA_SIZE(1280, 1)
    li s6, %lo(BgrBand)
    li s7, 80
FlashVector:
    lqv $v01, 0, 0, s6
    vaddc $v02, $v01, $v10
    cfc2 t6, $0
    vxor $v03, $v01, $v10
    vxor $v03, $v03, $v02
    vand $v03, $v03, $v20
    vsubc $v04, $v02, $v03
    cfc2 t3, $0
    vsrl $v05, $v03, 5
    vsubc $v05, $v03, $v05
    or t6, t6, t3
    vor $v07, $v04, $v05
    /* VCO lows are the carry/borrow bits. Lanes 3 and 7 shift out of their
     * four-pixel words, so they cannot change a neighboring lane. */
    andi t6, t6, 0x77
    beqz t6, FlashOutput
    andi t3, t6, 7
    beqz t3, FlashSecondWord
    move a3, s6
    jal FlashWord
    nop
    ldv $v07, 0, 0, s6
FlashSecondWord:
    andi t3, t6, 0x70
    beqz t3, FlashOutput
    addiu a3, s6, 8
    jal FlashWord
    nop
    ldv $v07, 8, 8, s6
FlashOutput:
    sqv $v07, 0, 0, s6
    vsll8 $v01, $v07, 11
    vsll $v02, $v07, 1
    vand $v02, $v02, $v24
    vor $v01, $v01, $v02
    vsrl8 $v02, $v07, 9
    vand $v02, $v02, $v25
    vor $v01, $v01, $v02
    vor $v01, $v01, $v26
    addiu t3, s6, 1280
    sqv $v01, 0, 0, t3
    addiu s7, s7, -1
    bnez s7, FlashVector
    addiu s6, s6, 16
    move s0, s1
    li s4, %lo(BgrBand)
    li t1, 1280
    jal DMAOut
    li t0, DMA_SIZE(1280, 1)
    move s0, s2
    li s4, %lo(RgbBand)
    li t1, 1280
    jal DMAOut
    li t0, DMA_SIZE(1280, 1)
    addiu s1, s1, 1280
    addiu s2, s2, 1280
    addiu s3, s3, -1
    bnez s3, FlashBand
    nop
    j RSPQ_Loop
    nop

/* Original carry direction is from the first pixel to the fourth. */
FlashWord:
    lhu t0, 0(a3)
    lhu t1, 2(a3)
    lhu t2, 4(a3)
    lhu t3, 6(a3)
    sll t1, t1, 16
    sll t3, t3, 16
    or t0, t0, t1
    or t2, t2, t3
    sll t4, s5, 16
    or t4, t4, s5
    addu t1, t0, t4
    sltu t5, t1, t0
    addu t3, t2, t4
    addu t3, t3, t5
    li t5, 0x84208420
    xor t0, t0, t4
    xor t0, t0, t1
    and t0, t0, t5
    xor t2, t2, t4
    xor t2, t2, t3
    and t2, t2, t5
    sltu t5, t1, t0
    subu t1, t1, t0
    subu t3, t3, t2
    subu t3, t3, t5
    srl t4, t0, 5
    srl t5, t2, 5
    subu t0, t0, t4
    subu t2, t2, t5
    or t1, t1, t0
    or t3, t3, t2
    sh t1, 0(a3)
    srl t1, t1, 16
    sh t1, 2(a3)
    sh t3, 4(a3)
    srl t3, t3, 16
    jr ra
    sh t3, 6(a3)

/* Convert RGBA5551 into BGR555. The previous band's write and the next
 * band's read share the other DMEM buffer while this one is converted. */
InverseFrame:
    constant $v20, 0x03e0
    constant $v21, 0x7c00
    b FrameConvert
    move s5, zero
PresentFrame:
    constant $v20, 0x07c0
    constant $v21, 0x003e
    constant $v26, 1
    li s5, 1
FrameConvert:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 120
    li s6, %lo(BgrBand)
    li s7, %lo(RgbBand)
    move s0, s1
    move s4, s6
    li t1, 1280
    jal DMAIn
    li t0, DMA_SIZE(1280, 1)
InverseBand:
    addiu s3, s3, -1
    beqz s3, InverseBandReady
    addiu s1, s1, 1280
    move s0, s1
    move s4, s7
    li t1, 1280
    jal DMAInAsync
    li t0, DMA_SIZE(1280, 1)
InverseBandReady:
    move t4, s6
    bnez s5, PresentPixels
    addiu t5, s6, 1280
InversePixels:
    lqv $v01, 0, 0, t4
    lqv $v02, 0, 16, t4
    lqv $v03, 0, 32, t4
    lqv $v04, 0, 48, t4
    .irp step, 01,02,03,04
        vsrl8 $v05, $v\step, 11
        vsrl $v06, $v\step, 1
        vsll8 $v\step, $v\step, 9
        vand $v06, $v06, $v20
        vand $v\step, $v\step, $v21
        vor $v05, $v05, $v06
        vor $v\step, $v\step, $v05
    .endr
    sqv $v01, 0, 0, t4
    sqv $v02, 0, 16, t4
    sqv $v03, 0, 32, t4
    addiu t4, t4, 64
    bne t4, t5, InversePixels
    sqv $v04, 0, -16, t4

    b ConvertBandPublish
    nop

PresentPixels:
    lqv $v01, 0, 0, t4
    lqv $v02, 0, 16, t4
    lqv $v03, 0, 32, t4
    lqv $v04, 0, 48, t4
    .irp step, 01,02,03,04
        vsll8 $v05, $v\step, 11
        vsll $v06, $v\step, 1
        vsrl8 $v\step, $v\step, 9
        vand $v06, $v06, $v20
        vand $v\step, $v\step, $v21
        vor $v05, $v05, $v06
        vor $v\step, $v\step, $v05
        vor $v\step, $v\step, $v26
    .endr
    sqv $v01, 0, 0, t4
    sqv $v02, 0, 16, t4
    sqv $v03, 0, 32, t4
    addiu t4, t4, 64
    bne t4, t5, PresentPixels
    sqv $v04, 0, -16, t4

ConvertBandPublish:
    /* Wait for both queued transfers before republishing this bank and
     * converting the other bank. The final result also needs a fence. */
    jal DMAWaitIdle
    move s0, s2
    move s4, s6
    li t1, 1280
    jal DMAOutAsync
    li t0, DMA_SIZE(1280, 1)
    addiu s2, s2, 1280
    move t3, s6
    move s6, s7
    bnez s3, InverseBand
    move s7, t3
    jal DMAWaitIdle
    nop
    j RSPQ_Loop
    nop
