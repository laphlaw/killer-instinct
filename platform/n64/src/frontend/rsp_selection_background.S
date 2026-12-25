#include <rsp_queue.inc>
    .set noreorder
    .set at
    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand CopyLeFrame, 8
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
    .bss
    .align 4
Pixels: .ds.b 2560
    .text
/* Complete640B rows, four per DMA. Byte swap preserves every16-bit value.
 * Separate overlay leaves the accepted stage/fighter/audio microcode untouched. */
CopyLeFrame:
    sll s1, a0, 8
    srl s1, s1, 8
    move s2, a1
    li s3, 60
CopyLeBand:
    move s0, s1
    li s4, %lo(Pixels)
    li t1, 2560
    jal DMAIn
    li t0, DMA_SIZE(2560, 1)
    li s6, %lo(Pixels)
    li s7, 160
CopyLeVector:
    lqv $v01, 0, 0, s6
    vsll8 $v02, $v01, 8
    vsrl $v03, $v01, 8
    vor $v04, $v02, $v03
    sqv $v04, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, CopyLeVector
    addiu s6, s6, 16
    move s0, s2
    li s4, %lo(Pixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)
    addiu s1, s1, 2560
    addiu s2, s2, 2560
    addiu s3, s3, -1
    bnez s3, CopyLeBand
    nop
    j RSPQ_Loop
    nop
