/* An RGBA16 Warehouse backdrop needs a whole-row copy during camera shake. */
#include <rsp_queue.inc>
    .set noreorder
    .set at
    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand VisibleRows, 12
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
    .bss
    .align 4
Scratch: .ds.b 2560
    .text
VisibleRows:
    sll s1,a0,8
    srl s1,s1,8
    move s2,a1
    move s3,a2
CopyNext:
    li s5,2560
    sltu t3,s3,s5
    beqz t3,CopySize
    nop
    move s5,s3
CopySize:
    move s0,s1
    li s4,%lo(Scratch)
    move t1,s5
    jal DMAIn
    addiu t0,s5,-1
    move s0,s2
    li s4,%lo(Scratch)
    move t1,s5
    jal DMAOut
    addiu t0,s5,-1
    addu s1,s1,s5
    subu s3,s3,s5
    bnez s3,CopyNext
    addu s2,s2,s5
    j RSPQ_Loop
    nop
