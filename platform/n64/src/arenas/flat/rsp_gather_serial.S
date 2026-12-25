/* Build this overlay with the shared decoder and its selected DMA kernel. */
#define KI_RSP_STAGE_FAST 1
#include "platform/n64/src/arenas/flat/rsp_stage_decode_base.inc"

FlatBandFast:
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
FlatGatherFast:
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
    bnez s7, FlatGatherFast
    addiu s6, s6, 8

    # Preserve the complete coarse band before replacing its DMEM pixels.
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)

    j RSPQ_Loop
    nop
