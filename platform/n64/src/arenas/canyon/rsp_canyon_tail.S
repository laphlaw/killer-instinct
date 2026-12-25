#include <rsp_queue.inc>
    .set noreorder
    .set at
    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand CanyonTail, 16
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
    .bss
    .align 4
CanyonTailPalette: .ds.b 512
CanyonTailTokens: .ds.b 1472
CanyonTailPixels: .ds.b 1280
    .text
/* a0 = aligned halfword run stream, a1 = native 512 byte palette,
 * a2 = 16-byte aligned framebuffer row, a3 = padded input bytes.
 * CPU admits exactly 9600 input pixels and valid output ownership.
 * The trailing nine rows repeat the final 320-pixel source row. */
CanyonTail:
    sll s0, a0, 8
    srl s0, s0, 8
    move s2, a2
    move t1, a3
    li s4, %lo(CanyonTailTokens)
    jal DMAIn
    addiu t0, a3, -1
    move s0, a1
    li s4, %lo(CanyonTailPalette)
    li t1, 512
    jal DMAIn
    li t0, DMA_SIZE(512, 1)
    li s1, %lo(CanyonTailTokens)
    li s3, 15
    li s8, 0
    vxor $v00, $v00, $v00
    li t9, %lo(CanyonTailPalette)
    li t8, %lo(CanyonTailPixels+1280)
CanyonTailPair:
    li s5, %lo(CanyonTailPixels)
CanyonTailRun:
    bnez s8, CanyonTailClip
    nop
    lbu t3, 0(s1)
    lbu t4, 1(s1)
    addiu s1, s1, 2
    addiu s8, t3, 1
    sll s8, s8, 1
    sll t4, t4, 1
    addu t4, t4, t9
    lhu s6, 0(t4)
    mtc2 s6, $v01.e0
    vor $v02, $v00, $v01.e0
CanyonTailClip:
    subu t6, t8, s5
    sltu t5, t6, s8
    bnez t5, CanyonTailNarrow
    move t4, t6
    move t4, s8
CanyonTailNarrow:
    subu s8, s8, t4
    addu t3, s5, t4
CanyonTailAlign:
    andi t4, s5, 15
    beqz t4, CanyonTailVector
    nop
    sh s6, 0(s5)
    addiu s5, s5, 2
    bne s5, t3, CanyonTailAlign
    nop
    b CanyonTailEnd
    nop
CanyonTailVector:
    addiu t4, t3, -16
    sltu t5, t4, s5
    bnez t5, CanyonTailSingles
    nop
    sqv $v02, 0, 0, s5
    b CanyonTailVector
    addiu s5, s5, 16
CanyonTailSingles:
    beq s5, t3, CanyonTailEnd
    nop
    sh s6, 0(s5)
    b CanyonTailSingles
    addiu s5, s5, 2
CanyonTailEnd:
    bne s5, t8, CanyonTailRun
    nop
    move s0, s2
    li s4, %lo(CanyonTailPixels)
    li t1, 1280
    jal DMAOut
    li t0, DMA_SIZE(1280, 1)
    addiu s3, s3, -1
    bnez s3, CanyonTailPair
    addiu s2, s2, 1280
    li s3, 9
CanyonTailRepeat:
    move s0, s2
    li s4, %lo(CanyonTailPixels+640)
    li t1, 640
    jal DMAOut
    li t0, DMA_SIZE(640, 1)
    addiu s3, s3, -1
    bnez s3, CanyonTailRepeat
    addiu s2, s2, 640
    j RSPQ_Loop
    nop
