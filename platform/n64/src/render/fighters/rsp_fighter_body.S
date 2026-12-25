#include <rsp_queue.inc>
.set noreorder
.set at
.data
RSPQ_BeginOverlayHeader
 RSPQ_DefineCommand BodyIndices,12
 RSPQ_DefineCommand GlowRaw,12
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
.bss
.align 4
BodyPacket:
GlowPacket: .ds.b 288
BodyRow:
GlowSource: .ds.b 512
GlowTarget: .ds.b 512
GlowParams: .ds.b 80
.text
/* One command/frame; every original row is <=255B. CPU owns a padded source
 * staging block. Packed vector loads/shift/stores retain all seven index bits. */
BodyIndices:
 sll s1,a0,8
 srl s1,s1,8
 move s2,a1
 andi s3,a2,65535
 srl s6,a2,16
BodyNextRow:
 move s0,s1
 li s4,%lo(BodyPacket)
 li t1,272
 jal DMAIn
 li t0,DMA_SIZE(272,1)
 lbu t7,0(s4)
 addu s1,s1,t7
 addiu t4,s4,1
 addu s7,s4,t7
 li t5,%lo(BodyRow)
 addu t6,t5,s6
 vnor $v01,vzero,vzero
BodyClear:
 sqv $v01,0x0,0,t5
 addiu t5,t5,16
 sltu t0,t5,t6
 bnez t0,BodyClear
 nop
 li t5,%lo(BodyRow)+1
BodyRun:
 sltu t0,t4,s7
 beqz t0,BodyWrite
 nop
 lbu t7,0(t4)
 lbu t6,1(t4)
 lbu t3,2(t4)
 addu t5,t5,t6
 andi t0,t7,6
 beqz t0,BodyColors
 addiu t4,t4,3
 li t0,255
 sb t0,-1(t5)
BodyColors:
 sltiu t0,t3,8
 bnez t0,BodyTailPixels
 nop
 lpv $v02,0x0,0,t4
 vsrl $v02,$v02,1
 spv $v02,0x0,0,t5
 addiu t4,t4,8
 addiu t5,t5,8
 b BodyColors
 addiu t3,t3,-8
BodyTailPixels:
 beqz t3,BodyTrailing
 nop
 lbu t0,0(t4)
 srl t0,t0,1
 sb t0,0(t5)
 addiu t4,t4,1
 addiu t5,t5,1
 b BodyTailPixels
 addiu t3,t3,-1
BodyTrailing:
 andi t0,t7,48
 beqz t0,BodyRun
 nop
 li t0,255
 sb t0,0(t5)
 b BodyRun
 nop
BodyWrite:
 move s0,s2
 li s4,%lo(BodyRow)
 move t1,s6
 addiu t0,s6,-1
 jal DMAOut
 nop
 subu s2,s2,s6
 addiu s3,s3,-1
 bnez s3,BodyNextRow
 nop
 j RSPQ_Loop
 nop

.macro GlowConstant reg, literal
    li t3,\literal
    mtc2 t3,\reg\().e0
    vcopy \reg,\reg\().e0
.endm
/* Native additive band. a0 is its bottom framebuffer row, a1 the palette
 * and clipped-width parameters, a2 the original first packed row. Source
 * rows advance as framebuffer rows descend. */
GlowRaw:
    sll s6,a0,8
    srl s6,s6,8
    move s7,a2
    move s0,a1
    li s4,%lo(GlowParams)
    jal DMAIn
    li t0,79
    lh s8,64(s4)
    lh s5,66(s4)
    lhu s3,68(s4)
    lhu s2,70(s4)
    li s1,%lo(GlowSource)
    GlowConstant $v17,0x8000
    GlowConstant $v18,0x7fff
    GlowConstant $v19,0x03e0
    GlowConstant $v20,0x003e
    GlowConstant $v21,0x8420
    GlowConstant $v22,0x07c0

GlowNextRow:
    li t6,-8
    and s0,s7,t6
    li s4,%lo(GlowPacket)
    jal DMAIn
    li t0,95
    andi t7,s7,7
    addu t3,s4,t7
    lbu t6,0(t3)
    addu s7,s7,t6
    addu t9,t3,t6
    addiu t3,t3,1
    move t5,s8
    move t4,s1
    addu t6,s1,s2
GlowClear:
    sqv $v17,0,0,t4
    addiu t4,t4,16
    bne t4,t6,GlowClear
    nop

GlowSkip:
    beq t3,t9,GlowDecoded
    lbu t4,0(t3)
    addiu t3,t3,1
    sll t4,t4,1
    bgez s5,GlowSkipAdvance
    nop
    subu t4,zero,t4
GlowSkipAdvance:
    addu t5,t5,t4
GlowCode:
    beq t3,t9,GlowDecoded
    lbu t4,0(t3)
    addiu t3,t3,1
    beqz t4,GlowSkip
    andi a3,t4,7
    addiu a3,a3,1
    srl t4,t4,2
    andi t4,t4,0x3e
    addiu t4,t4,%lo(GlowParams)
    lh a2,0(t4)
    bltz a2,GlowTransparent
    nop
GlowPixel:
    sltu t4,t5,s2
    beqz t4,GlowAdvance
    addu t4,s1,t5
    sh a2,0(t4)
GlowAdvance:
    addiu a3,a3,-1
    bnez a3,GlowPixel
    addu t5,t5,s5
    b GlowCode
    nop
GlowTransparent:
    bgez s5,GlowTransparentStep
    sll a3,a3,1
    subu a3,zero,a3
GlowTransparentStep:
    b GlowCode
    addu t5,t5,a3

GlowDecoded:
    move s0,s6
    li s4,%lo(GlowTarget)
    jal DMAIn
    addiu t0,s2,-1
    move t3,s1
    move t4,s4
    addu t5,s4,s2
GlowVector:
    lqv $v01,0,0,t4
    lqv $v02,0,0,t3
    ctc2 zero,$0
    /* Retain framebuffer pixels where the source is transparent. */
    vlt $v11,$v02,vzero
    cfc2 t8,$1
    andi t8,t8,255
    li t9,255
    beq t8,t9,GlowVectorAdvance
    nop
    vand $v12,$v02,$v18
    vsrl8 $v03,$v01,11
    vsrl $v04,$v01,1
    vand $v04,$v04,$v19
    vor $v03,$v03,$v04
    vand $v04,$v01,$v20
    vsll8 $v04,$v04,9
    vor $v03,$v03,$v04
    vaddc $v05,$v03,$v12
    vxor $v06,$v03,$v12
    vxor $v06,$v06,$v05
    vand $v06,$v06,$v21
    vsrl $v07,$v06,5
    vsubc $v07,$v06,$v07
    vor $v05,$v05,$v07
    vsll8 $v08,$v05,11
    vsll $v07,$v05,1
    vand $v07,$v07,$v22
    vor $v08,$v08,$v07
    vsrl8 $v07,$v05,9
    vand $v07,$v07,$v20
    vor $v08,$v08,$v07
    vor $v08,$v08,K1
    ctc2 zero,$0
    vlt $v11,$v02,vzero
    vmrg $v08,$v01,$v08
    sqv $v08,0,0,t4
GlowVectorAdvance:
    addiu t4,t4,16
    bne t4,t5,GlowVector
    addiu t3,t3,16

    move s0,s6
    li s4,%lo(GlowTarget)
    jal DMAOutAsync
    addiu t0,s2,-1
    addiu s3,s3,-1
    bnez s3,GlowNextRow
    addiu s6,s6,-640
    jal DMAWaitIdle
    nop
    ctc2 zero,$0
    ctc2 zero,$1
    ctc2 zero,$2
    j RSPQ_Loop
    nop
