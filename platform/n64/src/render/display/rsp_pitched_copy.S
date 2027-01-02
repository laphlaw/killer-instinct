#include <rsp_queue.inc>
    .set noreorder
    .set at
    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand PitchedLeRows, 16
    RSPQ_DefineCommand ValidateBgr15, 8
    RSPQ_DefineCommand NormalizeBgr15, 4
    RSPQ_DefineCommand CopyState, 12
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
    .bss
    .align 4
PitchedPixels: .ds.b 2048
    .text
/* a0=source physical (any byte alignment), a1=16aligned full row destination,
 * a2=rows1..240, a3=source pitch multiple8 in648..4096. All DMA windows admitted
 * on CPU first. Gather3x648bytes, exact LE16swap, compact to3x640 then DMA out.
 * No persistent scratch assumptions or changes to stage/audio/fighter overlays. */
PitchedLeRows:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    move s3, a2
    move s8, a3
PitchedBand:
    li s5, 3
    sltu t3, s3, s5
    beqz t3, PitchedCountReady
    nop
    move s5, s3
PitchedCountReady:
    move s0, s1
    li s4, %lo(PitchedPixels)
    addiu t0, s5, -1
    sll t0, t0, 12
    ori t0, t0, 647
    jal DMAIn
    move t1, s8
    move s6, s4
    li s7, %lo(PitchedPixels)
    move a3, s5
PitchedRow:
    li t4, 40
    move t5, s6
PitchedVector:
    ldv $v01, 0, 0, t5
    ldv $v01, 8, 8, t5
    vsll8 $v02, $v01, 8
    vsrl $v03, $v01, 8
    vor $v04, $v02, $v03
    sqv $v04, 0, 0, s7
    addiu t5, t5, 16
    addiu t4, t4, -1
    bnez t4, PitchedVector
    addiu s7, s7, 16
    addiu s6, s6, 648
    addiu a3, a3, -1
    bnez a3, PitchedRow
    nop
    move s0, s2
    li s4, %lo(PitchedPixels)
    sll t3, s5, 9
    sll t4, s5, 7
    addu t3, t3, t4
    addiu t0, t3, -1
    move t1, t3
    jal DMAOut
    nop
    addu s2, s2, t3
    /* Original source pitch, multiplication by band count1..3 only. */
    move t3, s5
PitchedAdvance:
    addu s1, s1, s8
    addiu t3, t3, -1
    bnez t3, PitchedAdvance
    nop
    subu s3, s3, s5
    bnez s3, PitchedBand
    nop
    j RSPQ_Loop
    nop

/* Read-only full153600byte native BGR plane. OR every lane of75x2048bytes;
 * return8native halfwords, CPU checks all bit15 lanes. No input stores. */
ValidateBgr15:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 75
    vxor $v08, $v08, $v08
ValidateBgrChunk:
    move s0, s1
    li s4, %lo(PitchedPixels)
    li t1, 2048
    jal DMAIn
    li t0, DMA_SIZE(2048, 1)
    li s6, %lo(PitchedPixels)
    li t4, 16
ValidateBgrVector:
    .irp offset, 0, 16, 32, 48, 64, 80, 96, 112
    lqv $v01, 0, \offset, s6
    vor $v08, $v08, $v01
    .endr
    addiu s6, s6, 128
    addiu t4, t4, -1
    bnez t4, ValidateBgrVector
    nop
    addiu s1, s1, 2048
    addiu s3, s3, -1
    bnez s3, ValidateBgrChunk
    nop
    li s4, %lo(PitchedPixels)
    sqv $v08, 0, 0, s4
    move s0, s2
    li t1, 16
    jal DMAOut
    li t0, DMA_SIZE(16, 1)
    j RSPQ_Loop
    nop

/* Exact native16bit lane mask, synchronous in-place full frame. */
NormalizeBgr15:
    sll s1, a0, 8
    srl s1, s1, 8
    li s3, 75
    vxor $v09, $v09, $v09
    li t2, 0x7fff
    mtc2 t2, $v09.e0
    vor $v09, $v09, $v09.e0
NormalizeBgrChunk:
    move s0, s1
    li s4, %lo(PitchedPixels)
    li t1, 2048
    jal DMAIn
    li t0, DMA_SIZE(2048, 1)
    li s6, %lo(PitchedPixels)
    li t4, 16
NormalizeBgrVector:
    .irp offset, 0, 16, 32, 48, 64, 80, 96, 112
    lqv $v01, 0, \offset, s6
    vand $v01, $v01, $v09
    sqv $v01, 0, \offset, s6
    .endr
    addiu s6, s6, 128
    addiu t4, t4, -1
    bnez t4, NormalizeBgrVector
    nop
    move s0, s1
    li s4, %lo(PitchedPixels)
    li t1, 2048
    jal DMAOut
    li t0, DMA_SIZE(2048, 1)
    addiu s1, s1, 2048
    addiu s3, s3, -1
    bnez s3, NormalizeBgrChunk
    nop
    j RSPQ_Loop
    nop

/* a0 and a1 are disjoint physical addresses. a2 is a positive multiple
 * of 16. Finish each DMA before reusing the same 2 KiB band. */
CopyState:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    move s3, a2
CopyStateBand:
    li t1, 2048
    sltu t3, s3, t1
    beqz t3, CopyStateReady
    nop
    move t1, s3
CopyStateReady:
    li s4, %lo(PitchedPixels)
    addiu t0, t1, -1
    jal DMAIn
    move s0, s1
    jal DMAOut
    move s0, s2
    addu s1, s1, t1
    subu s3, s3, t1
    bnez s3, CopyStateBand
    addu s2, s2, t1
    j RSPQ_Loop
    nop
