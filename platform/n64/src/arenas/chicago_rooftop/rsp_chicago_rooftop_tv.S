#include <rsp_queue.inc>
#include "chicago_rooftop_monitors.h"

    .set noreorder

    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand FightStrip, 8
    RSPQ_DefineCommand PanoramaRows, 16
    RSPQ_DefineCommand PanoramaBlack, 8
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState

    .bss
    .align 3
FightRow:   .ds.b CHICAGO_TV_SOURCE_BYTES
FightTile:  .ds.b CHICAGO_TV_STRIP_ROWS * CHICAGO_TV_STRIP_PITCH

    .text
/* Read the aligned rectangle first to retain the border pixels on both sides. */
FightStrip:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, %lo(FightTile)
    move s0, s2
    move s4, s3
    li t1, CHICAGO_PANORAMA_WIDTH * 2
    li t0, DMA_SIZE(CHICAGO_TV_STRIP_PITCH, CHICAGO_TV_STRIP_ROWS)
    jal DMAIn
    li s5, CHICAGO_TV_STRIP_ROWS

FightStripRow:
    move s0, s1
    li s4, %lo(FightRow)
    li t1, CHICAGO_TV_SOURCE_BYTES
    jal DMAIn
    li t0, DMA_SIZE(CHICAGO_TV_SOURCE_BYTES, 1)

    addiu t2, s4, CHICAGO_TV_SOURCE_X * 2
    .set pixel, 0
    .rept CHICAGO_RIGHT_TV_W
    lhu t5, (pixel * 10)(t2)
    ori t5, t5, 1
    sh t5, ((CHICAGO_RIGHT_TV_X - CHICAGO_TV_DMA_X + pixel) * 2)(s3)
    .set pixel, pixel + 1
    .endr
    addiu s3, s3, CHICAGO_TV_STRIP_PITCH
    addiu s5, s5, -1
    bnez s5, FightStripRow
    addiu s1, s1, CHICAGO_TV_SOURCE_PITCH * CHICAGO_TV_SOURCE_ROW_STEP

    move s0, s2
    li s4, %lo(FightTile)
    li t1, CHICAGO_PANORAMA_WIDTH * 2
    jal DMAOut
    li t0, DMA_SIZE(CHICAGO_TV_STRIP_PITCH, CHICAGO_TV_STRIP_ROWS)
    j RSPQ_Loop
    nop

/* Copy rows from the resident native-color panorama. The 960-pixel row
 * wraps horizontally. FightRow and FightTile together hold three output
 * rows and are idle between monitor commands. */
PanoramaRows:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    move s3, a2
    sll s6, a3, 1
    andi s7, s6, 7
    subu s6, s6, s7
    li s8, 1920
    subu s8, s8, s6
    /* Aligned, contiguous views use a single pitched input DMA per batch. */
    sltiu t3, s8, 640
    or t3, t3, s7
    bnez t3, PanoramaSingle
    nop
PanoramaBatch:
    li s5, 3
    sltu t3, s3, s5
    beqz t3, PanoramaBatchReady
    nop
    move s5, s3
PanoramaBatchReady:
    addu s0, s1, s6
    li s4, %lo(FightRow)
    addiu t0, s5, -1
    sll t0, t0, 12
    ori t0, 639
    jal DMAIn
    li t1, 1920
    sll t3, s5, 9
    sll t4, s5, 7
    addu t3, t3, t4
    addiu t0, t3, -1
    move s0, s2
    jal DMAOut
    move t1, t3
    addu s2, s2, t3
    sll t4, t3, 1
    addu s1, s1, t4
    addu s1, s1, t3
    subu s3, s3, s5
    bnez s3, PanoramaBatch
    nop
    j RSPQ_Loop
    nop
PanoramaSingle:
    li s5, 640
    beqz s7, PanoramaExtent
    nop
    addiu s5, 8
PanoramaExtent:
    sltu t3, s8, s5
    beqz t3, PanoramaFetch
    move t4, s5
    move t4, s8
PanoramaFetch:
    addu s0, s1, s6
    li s4, %lo(FightRow)
    addiu t0, t4, -1
    jal DMAIn
    li t1, 1920
    subu t3, s5, t4
    beqz t3, PanoramaShift
    addu s4, s4, t4
    move s0, s1
    addiu t0, t3, -1
    jal DMAIn
    li t1, 1920
PanoramaShift:
    li s4, %lo(FightRow)
    beqz s7, PanoramaStore
    addu t5, s4, s7
    move t6, s4
    li t3, 5
PanoramaVectors:
    .irp off, 0,16,32,48,64,80,96,112
    ldv $v01, 0, \off, t5
    ldv $v01, 8, (\off+8), t5
    sdv $v01, 0, \off, t6
    sdv $v01, 8, (\off+8), t6
    .endr
    addiu t5, 128
    addiu t6, 128
    addiu t3, -1
    bnez t3, PanoramaVectors
    nop
PanoramaStore:
    move s0, s2
    li t0, 639
    jal DMAOut
    li t1, 640
    addiu s1, 1920
    addiu s3, -1
    bnez s3, PanoramaSingle
    addiu s2, 640
    j RSPQ_Loop
    nop

/* Fill uncovered framebuffer rows with opaque RGBA5551 black. */
PanoramaBlack:
    sll s2, a0, 8
    srl s2, s2, 8
    move s3, a1
    li s4, %lo(FightRow)
    move t3, s4
    li t4, 240
    li t5, 0x00010001
PanoramaBlackTile:
    sw t5, 0(t3)
    sw t5, 4(t3)
    addiu t4, -1
    bnez t4, PanoramaBlackTile
    addiu t3, 8
PanoramaBlackBatch:
    li s5, 3
    sltu t3, s3, s5
    beqz t3, PanoramaBlackReady
    nop
    move s5, s3
PanoramaBlackReady:
    sll t3, s5, 9
    sll t4, s5, 7
    addu t3, t3, t4
    addiu t0, t3, -1
    move s0, s2
    jal DMAOut
    move t1, t3
    subu s3, s3, s5
    bnez s3, PanoramaBlackBatch
    addu s2, s2, t3
    j RSPQ_Loop
    nop
