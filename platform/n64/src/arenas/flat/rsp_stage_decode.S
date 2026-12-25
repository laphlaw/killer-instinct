#include <rsp_queue.inc>

    .set noreorder
    .set at

    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand FlatBand, 20
    RSPQ_DefineCommand BgrFrameToRgba, 8
    RSPQ_DefineCommand RgbaFrameToBgr, 8
    RSPQ_DefineCommand BgrRowsToRgba, 12
    RSPQ_DefineCommand CopyFrame, 8
    RSPQ_DefineCommand PanoramaLeRows, 16
#if KI_RSP_STAGE_FAST
#include "platform/n64/src/arenas/flat/rsp_decode_fast_command.inc"
#endif
#if KI_RSP_CREDITS
    RSPQ_DefineCommand CreditsHalfFrame, 8
#endif
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState

    .align 4
FlatMasks:
    .rept 8
    .half 0x03e0
    .endr
    .rept 8
    .half 0x7c00
    .endr
    .rept 8
    .half 0x0421
    .endr
    .rept 8
    .half 0x7bde
    .endr
    .rept 8
    .half 0x07c0
    .endr
    .rept 8
    .half 0x003e
    .endr
    .rept 8
    .half 0x0001
#if KI_RSP_STAGE_FAST
#include "platform/n64/src/arenas/flat/rsp_decode_fast_masks.inc"
#endif
    .endr

#if KI_RSP_CREDITS
    .align 4
CreditsMask:
    .rept 8
    .half 0xf7bc
    .endr
#endif

    .bss
    .align 4
FlatPixels: .ds.b 2560
FlatGuard:  .ds.b 16
FlatRefs:   .ds.b 320
#if KI_RSP_DOUBLE_READ_BUFFER
FlatRead:   .ds.b 128
#else
FlatRead:   .ds.b 64
#endif

    .text

#if KI_RSP_CREDITS
/* Three output lines plus their following line share the 2560-byte scratch.
 * The caller supplies a black guard line after the RGBA5551 source. */
CreditsHalfFrame:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 80
    li t3, %lo(CreditsMask)
    lqv $v20, 0, 0, t3
CreditsHalfBand:
    move s0, s1
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAIn
    li t0, DMA_SIZE(2560, 1)
    li s6, %lo(FlatPixels)
    li s7, 120
CreditsHalfVector:
    lqv $v01, 0, 0, s6
    lqv $v02, 0, 640, s6
    vand $v03, $v01, $v02
    vxor $v04, $v01, $v02
    vand $v04, $v04, $v20
    vsrl $v04, $v04, 1
    vaddc $v03, $v03, $v04
    sqv $v03, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, CreditsHalfVector
    addiu s6, s6, 16
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 1920
    jal DMAOut
    li t0, DMA_SIZE(1920, 1)
    addiu s1, s1, 1920
    addiu s2, s2, 1920
    addiu s3, s3, -1
    bnez s3, CreditsHalfBand
    nop
    j RSPQ_Loop
    nop
#endif

/* Convert RGB5551 to the arcade's BGR555 order. Rounding in the original
 * renderer carries from red into green into blue; averaging RGB5551 directly
 * would produce different saturated-channel pixels. */
    .macro FlatToBgr dest, source, temp1, temp2
    vsrl8 \temp1, \source, 11
    vsrl \temp2, \source, 1
    vand \temp2, \temp2, $v20
    vor \dest, \temp1, \temp2
    vsll8 \temp1, \source, 9
    vand \temp1, \temp1, $v21
    vor \dest, \dest, \temp1
    .endm

    .macro FlatToRgba dest, source, temp1, temp2
    vsll8 \temp1, \source, 11
    vsll \temp2, \source, 1
    vand \temp2, \temp2, $v24
    vor \dest, \temp1, \temp2
    vsrl8 \temp1, \source, 9
    vand \temp1, \temp1, $v25
    vor \dest, \dest, \temp1
    vor \dest, \dest, $v26
    .endm

/* a0: raw key bank physical address (top byte contains command ID)
 * a1: 80 absolute uint32 pixel references
 * a2: output four-row coarse band
 * a3: output four-row half-color band
 * arg4: first pixel of the following band, or repeated final image pixel.
 */
FlatBand:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a2
    move s3, a3
    lw t3, CMD_ADDR(16, 20)
    sh t3, %lo(FlatGuard)

    move s0, a1
    li s4, %lo(FlatRefs)
    li t1, 320
    jal DMAIn
    li t0, DMA_SIZE(320, 1)

    li s5, %lo(FlatRefs)
    li s6, %lo(FlatPixels)
    li s7, 80
FlatGather:
    lw s0, 0(s5)
    sll s0, s0, 1
    addu s0, s1
    li s4, %lo(FlatRead)
    li t1, 640
    jal DMAIn
    li t0, DMA_SIZE(16, 4)

    # DMA hardware aligns down to8 bytes. DMAIn adjusts s4 by the requested
    # source's low3 bits. Reading16 bytes per row therefore covers all8 desired
    # bytes, even when a source block starts at an arbitrary halfword.
    ldv $v01, 0x0, 0, s4
    ldv $v01, 0x8, 16, s4
    ldv $v02, 0x0, 32, s4
    ldv $v02, 0x8, 48, s4
    sdv $v01, 0x0, 0, s6
    addiu t3, s6, 640
    sdv $v01, 0x8, 0, t3
    addiu t3, t3, 640
    sdv $v02, 0x0, 0, t3
    addiu t3, t3, 640
    sdv $v02, 0x8, 0, t3
    addiu s5, s5, 4
    addiu s7, s7, -1
    bnez s7, FlatGather
    addiu s6, s6, 8

    # Preserve the complete coarse band before replacing its DMEM pixels.
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)

#if KI_RSP_STAGE_FAST
    li t3, %lo(FlatDirectMasks)
#else
    li t3, %lo(FlatMasks)
#endif
    lqv $v20, 0, 0, t3
    lqv $v21, 0, 16, t3
    lqv $v22, 0, 32, t3
    lqv $v23, 0, 48, t3
    lqv $v24, 0, 64, t3
    lqv $v25, 0, 80, t3
    lqv $v26, 0, 96, t3
    li s6, %lo(FlatPixels)
    li s7, 160
FlatAverage:
    lqv $v01, 0, 0, s6
    addiu t3, s6, 2
    ldv $v02, 0, 0, t3
    ldv $v02, 8, 8, t3
#if KI_RSP_STAGE_FAST
    # Carry from red rounding is the unsigned16-bit VADDC carry.
    vaddc $v03, $v01, $v20
    vadd $v06, $v00, $v26
    vsll $v06, $v06, 6
    vand $v03, $v03, $v21
    vaddc $v04, $v01, $v06
    vxor $v05, $v01, $v04
    vand $v05, $v05, $v20
    vsrl8 $v05, $v05, 10
    vaddc $v05, $v05, $v23
    vand $v06, $v04, $v22
    vor $v03, $v03, $v06
    vaddc $v04, $v01, $v05
    vand $v04, $v04, $v24
    vor $v03, $v03, $v04
    vand $v04, $v02, $v25
    vsrl $v03, $v03, 1
    vsrl $v04, $v04, 1
    vaddc $v07, $v03, $v04
    vor $v07, $v07, $v26
#else
    FlatToBgr $v03, $v01, $v05, $v06
    FlatToBgr $v04, $v02, $v05, $v06
    # VADDC wraps unsigned16-bit sums. VADD's signed saturation would break
    # the original rounding at bright values. The final masked sum<=0xf7bc.
    vaddc $v03, $v03, $v22
    vand $v03, $v03, $v23
    vand $v04, $v04, $v23
    vaddc $v03, $v03, $v04
    vsrl $v03, $v03, 1
    FlatToRgba $v07, $v03, $v05, $v06
#endif
    sqv $v07, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, FlatAverage
    addiu s6, s6, 16

    move s0, s3
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)
    j RSPQ_Loop
    nop

/* a0: source BGR555 physical address (top byte contains command ID)
 * a1: destination RGBA5551 physical address. Both are8-byte aligned; equal
 * addresses convert in place. Four-row bands reuse the stage scratch only.
 */
BgrFrameToRgba:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 60
    li t3, %lo(FlatMasks)
    lqv $v24, 0, 64, t3
    lqv $v25, 0, 80, t3
    lqv $v26, 0, 96, t3
BgrFrameBand:
    move s0, s1
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAIn
    li t0, DMA_SIZE(2560, 1)
    li s6, %lo(FlatPixels)
    li s7, 160
BgrFrameVector:
    lqv $v01, 0, 0, s6
    FlatToRgba $v07, $v01, $v05, $v06
    sqv $v07, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, BgrFrameVector
    addiu s6, s6, 16
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)
    addiu s1, s1, 2560
    addiu s2, s2, 2560
    addiu s3, s3, -1
    bnez s3, BgrFrameBand
    nop
    j RSPQ_Loop
    nop

/* Additive command2: source RGBA5551 physical address, destination BGR555.
 * Reuse the exact command0 channel transform and existing four-row DMEM. */
RgbaFrameToBgr:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 60
    li t3, %lo(FlatMasks)
    lqv $v20, 0, 0, t3
    lqv $v21, 0, 16, t3
RgbaFrameBand:
    move s0, s1
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAIn
    li t0, DMA_SIZE(2560, 1)
    li s6, %lo(FlatPixels)
    li s7, 160
RgbaFrameVector:
    lqv $v01, 0, 0, s6
    FlatToBgr $v07, $v01, $v05, $v06
    sqv $v07, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, RgbaFrameVector
    addiu s6, s6, 16
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)
    addiu s1, s1, 2560
    addiu s2, s2, 2560
    addiu s3, s3, -1
    bnez s3, RgbaFrameBand
    nop
    j RSPQ_Loop
    nop

/* Opt-in Chicago Rooftop command3: 1..4 contiguous complete rows. Same masks,
 * transform and 2560-byte scratch as command1; no unselected DMA. */
BgrRowsToRgba:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    sll s5, a2, 9
    sll t3, a2, 7
    addu s5, s5, t3
    srl s7, s5, 4
    li t3, %lo(FlatMasks)
    lqv $v24, 0, 64, t3
    lqv $v25, 0, 80, t3
    lqv $v26, 0, 96, t3
    move s0, s1
    li s4, %lo(FlatPixels)
    move t1, s5
    addiu t0, s5, -1
    jal DMAIn
    nop
    li s6, %lo(FlatPixels)
BgrRowsVector:
    lqv $v01, 0, 0, s6
    FlatToRgba $v07, $v01, $v05, $v06
    sqv $v07, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, BgrRowsVector
    addiu s6, s6, 16
    move s0, s2
    li s4, %lo(FlatPixels)
    move t1, s5
    addiu t0, s5, -1
    jal DMAOut
    nop
    j RSPQ_Loop
    nop


/* Exact RGBA byte copy, including alpha; same2560B scratch, no color transform. */
CopyFrame:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 60
CopyFrameBand:
    move s0, s1
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAIn
    li t0, DMA_SIZE(2560, 1)
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)
    addiu s1, s1, 2560
    addiu s2, s2, 2560
    addiu s3, s3, -1
    bnez s3, CopyFrameBand
    nop
    j RSPQ_Loop
    nop

/* Command5: exact LE16 panorama320pixels x a2 rows, RDRAM sourcepitch1928.
 * DMAIn gathers up to3raw648B rows (1944B) into existing2560B scratch.
 * Low source bits are retained by DMAIn. Two LDV loads construct an unaligned
 * complete vector, then lane byte swap and leftward in-place compaction.
 * Only whole640B rows are DMA-written; no canvas border/row239 fabrication. */
PanoramaLeRows:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    move s3, a2
    /* a0=full panorama rowbase, a3=pan0..959. */
    sltiu t3, a3, 641
    beqz t3, PanoramaWrapStart
    sll t6, a3, 1
    addu s1, s1, t6
PanoramaBand:
    li s5, 3
    sltu t3, s3, s5
    beqz t3, PanoramaCountReady
    nop
    move s5, s3
PanoramaCountReady:
    move s0, s1
    li s4, %lo(FlatPixels)
    addiu t0, s5, -1
    sll t0, t0, 12
    ori t0, t0, 647
    jal DMAIn
    li t1, 1928
    move s6, s4
    li s7, %lo(FlatPixels)
    move a3, s5
PanoramaRow:
    li t4, 40
    move t5, s6
PanoramaVector:
    ldv $v01, 0, 0, t5
    ldv $v01, 8, 8, t5
    vsll8 $v02, $v01, 8
    vsrl $v03, $v01, 8
    vor $v04, $v02, $v03
    sqv $v04, 0, 0, s7
    addiu t5, t5, 16
    addiu t4, t4, -1
    bnez t4, PanoramaVector
    addiu s7, s7, 16
    addiu s6, s6, 648
    addiu a3, a3, -1
    bnez a3, PanoramaRow
    nop
    move s0, s2
    li s4, %lo(FlatPixels)
    /* Compact rows are contiguous, output DMA length <=1920. */
    sll t3, s5, 9
    sll t4, s5, 7
    addu t3, t3, t4
    addiu t0, t3, -1
    move t1, t3
    jal DMAOut
    nop
    addu s2, s2, t3
    /* Input advances rows*1928 = rows*(2048-128+8). */
    sll t4, s5, 11
    sll t5, s5, 7
    subu t4, t4, t5
    sll t5, s5, 3
    addu t4, t4, t5
    addu s1, s1, t4
    subu s3, s3, s5
    bnez s3, PanoramaBand
    nop
    j RSPQ_Loop
    nop

/* Wrapped rows: stage two rows' tail and head in disjoint raw regions,
 * output one joined row at scratch+1920. Up to1312rawB+640outputB fit without
 * touching guard. DMA helpers destroy onlyat/t2; counts/pointers persist. */
PanoramaWrapStart:
    li s5, 960
    subu s5, s5, a3
    li s6, 320
    subu s6, s6, s5
    addu t3, s1, t6
    andi t3, t3, 7
    sll t8, s5, 1
    addu t8, t8, t3
    addiu t8, t8, 7
    li t0, -8
    and t8, t8, t0
    andi t3, s1, 7
    sll t9, s6, 1
    addu t9, t9, t3
    addiu t9, t9, 7
    and t9, t9, t0
PanoramaWrapBatch:
    li v0, 2
    sltiu t3, s3, 2
    beqz t3, PanoramaWrapCountReady
    nop
    move v0, s3
PanoramaWrapCountReady:
    /* headRaw = align16(rawRows*leftRawWidth), <=1280. */
    move t7, t8
    li t3, 2
    bne v0, t3, PanoramaWrapHeadOffset
    nop
    sll t7, t7, 1
PanoramaWrapHeadOffset:
    addiu t7, t7, 15
    li t0, -16
    and t7, t7, t0
    addiu t7, t7, %lo(FlatPixels)
    addu s0, s1, t6
    li s4, %lo(FlatPixels)
    addiu t0, v0, -1
    sll t0, t0, 12
    addiu t3, t8, -1
    or t0, t0, t3
    jal DMAIn
    li t1, 1928
    move a0, s4
    move s0, s1
    move s4, t7
    addiu t0, v0, -1
    sll t0, t0, 12
    addiu t3, t9, -1
    or t0, t0, t3
    jal DMAIn
    li t1, 1928
    move a1, s4
PanoramaWrapRow:
    li s7, %lo(FlatPixels)+1920
    srl t3, s5, 3
    beqz t3, PanoramaWrapLeftTail
    nop
PanoramaWrapLeftVector:
    ldv $v01, 0, 0, a0
    ldv $v01, 8, 8, a0
    vsll8 $v02, $v01, 8
    vsrl $v03, $v01, 8
    vor $v04, $v02, $v03
    sqv $v04, 0, 0, s7
    addiu a0, a0, 16
    addiu t3, t3, -1
    bnez t3, PanoramaWrapLeftVector
    addiu s7, s7, 16
PanoramaWrapLeftTail:
    andi t3, s5, 7
    beqz t3, PanoramaWrapHeadPrefix
    nop
PanoramaWrapLeftScalar:
    lbu t4, 0(a0)
    lbu t5, 1(a0)
    sll t5, t5, 8
    or t4, t4, t5
    sh t4, 0(s7)
    addiu a0, a0, 2
    addiu t3, t3, -1
    bnez t3, PanoramaWrapLeftScalar
    addiu s7, s7, 2
PanoramaWrapHeadPrefix:
    andi t3, s5, 7
    beqz t3, PanoramaWrapHeadVectors
    li t4, 8
    subu t3, t4, t3
PanoramaWrapHeadScalar:
    lbu t4, 0(a1)
    lbu t5, 1(a1)
    sll t5, t5, 8
    or t4, t4, t5
    sh t4, 0(s7)
    addiu a1, a1, 2
    addiu t3, t3, -1
    bnez t3, PanoramaWrapHeadScalar
    addiu s7, s7, 2
PanoramaWrapHeadVectors:
    li t3, %lo(FlatPixels)+2560
    beq s7, t3, PanoramaWrapStore
    nop
PanoramaWrapHeadVector:
    ldv $v01, 0, 0, a1
    ldv $v01, 8, 8, a1
    vsll8 $v02, $v01, 8
    vsrl $v03, $v01, 8
    vor $v04, $v02, $v03
    sqv $v04, 0, 0, s7
    addiu a1, a1, 16
    addiu s7, s7, 16
    bne s7, t3, PanoramaWrapHeadVector
    nop
PanoramaWrapStore:
    move s0, s2
    li s4, %lo(FlatPixels)+1920
    li t0, DMA_SIZE(640, 1)
    jal DMAOut
    li t1, 640
    /* Advance compact raw pointers by each input row's alignment padding. */
    sll t3, s5, 1
    subu t3, t8, t3
    addu a0, a0, t3
    sll t3, s6, 1
    subu t3, t9, t3
    addu a1, a1, t3
    addiu s1, s1, 1928
    addiu s2, s2, 640
    addiu s3, s3, -1
    addiu v0, v0, -1
    bnez v0, PanoramaWrapRow
    nop
    bnez s3, PanoramaWrapBatch
    nop
    j RSPQ_Loop
    nop
