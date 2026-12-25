#include <rsp_queue.inc>

    .set noreorder
    .set at

    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand SkyRows, 16
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
    .align 4
SkyColorMasks:
    .rept 8
    .half 0x07c0
    .endr
    .rept 8
    .half 0x003e
    .endr
    .rept 8
    .half 0x0001
    .endr

    .bss
    .align 4
SkyPalette: .ds.b 1024
SkySizes:   .ds.b 240
SkyTokens:  .ds.b 656
SkyPixels:  .ds.b 640
SkyFormat:  .ds.b 4

    .text
    .macro SkyRgba
    vsll8 $v02, $v01, 11
    vsll $v03, $v01, 1
    vand $v03, $v03, $v24
    vor $v02, $v02, $v03
    vsrl8 $v03, $v01, 9
    vand $v03, $v03, $v25
    vor $v02, $v02, $v03
    vor $v02, $v02, $v26
    .endm

/* a0: aligned palette, 120 row lengths and aligned row packets.
 * a1: aligned 320x240 destination, a2: aligned status word, a3: RGBA output.
 * The packed rows are in upper-half
 * screen order. Each decoded row is also DMA'd to its reflected position. */
SkyRows:
    sll s0, a0, 8
    srl s0, s0, 8
    addiu s1, s0, 1264
    move s2, a1
    move s8, a2
    move s7, a3
    sw a3, %lo(SkyFormat)
    li s3, 152960
    addu s3, s3, a1
    li s5, %lo(SkySizes)
    li s6, 120
    li s4, %lo(SkyPalette)
    li t1, 1264
    jal DMAIn
    li t0, DMA_SIZE(1264, 1)

    beqz s7, SkyRow
    li t2, %lo(SkyPalette)
    li t3, %lo(SkyColorMasks)
    lqv $v24, 0, 0, t3
    lqv $v25, 0, 16, t3
    lqv $v26, 0, 32, t3
    li t3, %lo(SkySizes)
SkyConvertPalette:
    lqv $v01, 0, 0, t2
    SkyRgba
    sqv $v02, 0, 0, t2
    addiu t2, t2, 16
    bne t2, t3, SkyConvertPalette
    nop

SkyRow:
    lhu s7, 0(s5)
    move s0, s1
    li s4, %lo(SkyTokens)
    move t1, s7
    jal DMAIn
    addiu t0, s7, -1

    move t2, s4
    addu t8, s4, s7
    li t3, %lo(SkyPixels)
    addiu t4, t3, 640
    li t5, %lo(SkyPalette)
SkyToken:
    beq t2, t8, SkyInvalid
    addiu t2, t2, 2
    lhu t6, -2(t2)
    andi t7, t6, 1
    bnez t7, SkyLiteral
    andi t7, t6, 1022
    addu t7, t7, t5
    lhu t7, 0(t7)
    srl t6, t6, 10
    sh t7, 0(t3)
    beqz t6, SkyRunDone
    addiu t3, t3, 2
    sll t9, t6, 1
    addu t9, t3, t9
    sltu t9, t4, t9
    bnez t9, SkyInvalid
    nop
SkyRun:
    sh t7, 0(t3)
    addiu t6, t6, -1
    bnez t6, SkyRun
    addiu t3, t3, 2
SkyRunDone:
    bne t3, t4, SkyToken
    nop

    move s0, s2
    li s4, %lo(SkyPixels)
    li t1, 640
    jal DMAOut
    li t0, DMA_SIZE(640, 1)
    move s0, s3
    li s4, %lo(SkyPixels)
    li t1, 640
    jal DMAOut
    li t0, DMA_SIZE(640, 1)

    addu s1, s1, s7
    addiu s2, s2, 640
    addiu s3, s3, -640
    addiu s5, s5, 2
    addiu s6, s6, -1
    bnez s6, SkyRow
    nop
    b SkyResult
    li t3, 1
SkyInvalid:
    move t3, zero
SkyResult:
    move s0, s8
    li s4, %lo(SkyPixels)
    sw t3, 0(s4)
    sw zero, 4(s4)
    li t1, 8
    jal DMAOut
    li t0, DMA_SIZE(8, 1)
    j RSPQ_Loop
    nop

/* Odd token: count in eight-pixel blocks. The payload and output both start
 * on a vector boundary. Check the whole span before reading or storing it. */
SkyLiteral:
    srl t6, t6, 1
    beqz t6, SkyInvalid
    andi t7, t3, 15
    bnez t7, SkyInvalid
    addiu t2, t2, 15
    andi t2, t2, 0xfff0
    sll t6, t6, 4
    addu t9, t2, t6
    sltu t7, t8, t9
    bnez t7, SkyInvalid
    addu t7, t3, t6
    sltu t7, t4, t7
    bnez t7, SkyInvalid
    lw t7, %lo(SkyFormat)
    beqz t7, SkyLiteralBgr
    nop
SkyLiteralRgba:
    lqv $v01, 0, 0, t2
    SkyRgba
    sqv $v02, 0, 0, t3
    addiu t2, t2, 16
    bne t2, t9, SkyLiteralRgba
    addiu t3, t3, 16
    b SkyRunDone
    nop
SkyLiteralBgr:
    lqv $v01, 0, 0, t2
    sqv $v01, 0, 0, t3
    addiu t2, t2, 16
    bne t2, t9, SkyLiteralBgr
    addiu t3, t3, 16
    b SkyRunDone
    nop
