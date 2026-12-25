#include <rsp_queue.inc>

    .set noreorder
    .set at
    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand HudFlight, 16
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
    #include "storm_hud_peak_palette.inc"

    .bss
    .align 4
HudRows:   .ds.b 1088
HudCompressed: .ds.b 160
HudSource: .ds.b 960
HudTarget: .ds.b 640

    .text
.macro HudConstant reg, literal
    li t3,\literal
    mtc2 t3,\reg\().e0
    vcopy \reg,\reg\().e0
.endm

/* a0 row table, a1 destination framebuffer, a2 retained BGR15 source,
 * a3 row count in the high16 and horizontal mirror offset in the low16.
 * Each source word uses bit15 to mark an untouched destination pixel. */
HudFlight:
    sll s0,a0,8
    srl s0,s0,8
    srl s3,a3,16
    andi s8,a3,0xffff
    move s6,a1
    move s7,a2
    sll t1,s3,3
    li s4,%lo(HudRows)
    jal DMAIn
    addiu t0,t1,-1
    move s5,s4
    HudConstant $v18,0x7fff
    HudConstant $v19,0x03e0
    HudConstant $v20,0x003e
    HudConstant $v21,0x8420
    HudConstant $v22,0x07c0
    HudConstant $v23,0x0040
    HudConstant $v24,0x0800

HudRow:
    lh t3,0(s5)
    lhu t4,2(s5)
    lhu t5,4(s5)
    lhu t8,6(s5)
    addu t3,t3,s8
    sll t8,t8,3
    move a3,zero
    slti t6,t3,320
    beqz t6,HudNextRow
    nop
    bgez t3,HudRight
    nop
    sll t6,t3,1
    subu a3,zero,t6
    addu t5,t5,t3
    move t3,zero
HudRight:
    li t6,320
    subu t6,t6,t3
    slt t7,t6,t5
    beqz t7,HudAdmit
    nop
    move t5,t6
HudAdmit:
    blez t5,HudNextRow
    nop
    sll t6,t4,9
    sll t7,t4,7
    addu t6,t6,t7
    sll t7,t3,1
    addu t6,t6,t7
    addu a1,s6,t6
    addu s0,s7,t8
    sll a2,t5,1
    li t1,160
    li s4,%lo(HudCompressed)
    jal DMAIn
    li t0,159
    move t3,s4
    li t4,%lo(HudSource)
    li t9,%lo(HudPalette)
HudUnpack:
    lbu t5,0(t3)
    beqz t5,HudUnpacked
    lbu t6,1(t3)
    addiu t3,t3,2
    sll t6,t6,1
    addu t6,t6,t9
    lhu t7,0(t6)
    sltiu t8,t5,8
    bnez t8,HudUnpackTail
    nop
HudUnpackAlign:
    andi t8,t4,15
    beqz t8,HudUnpackQStart
    nop
    sh t7,0(t4)
    addiu t5,t5,-1
    b HudUnpackAlign
    addiu t4,t4,2
HudUnpackQStart:
    mtc2 t7,$v16.e0
    vcopy $v16,$v16.e0
HudUnpackQuad:
    sltiu t8,t5,8
    bnez t8,HudUnpackTail
    nop
    sqv $v16,0,0,t4
    addiu t5,t5,-8
    b HudUnpackQuad
    addiu t4,t4,16
HudUnpackTail:
    beqz t5,HudUnpack
    nop
    sh t7,0(t4)
    addiu t5,t5,-1
    b HudUnpackTail
    addiu t4,t4,2
HudUnpacked:
    move s0,a1
    move t1,a2
    li s4,%lo(HudTarget)
    jal DMAIn
    addiu t0,t1,-1
    li t3,%lo(HudSource)
    addu t3,t3,a3
    move t4,s4
    addu t5,s4,a2
HudVector:
    lqv $v01,0,0,t4
    lqv $v02,0,0,t3
    ctc2 zero,$0
    veq $v11,$v02,K32
    cfc2 t8,$1
    andi t8,t8,255
    li t9,255
    bne t8,t9,HudGeneral
    nop
    /* Exact native +green. Green's original carry increments blue; both
     * channels saturate, and the resulting word always sets alpha. */
    vand $v03,$v01,$v22
    vaddc $v03,$v03,$v23
    vand $v03,$v03,$v24
    vsrl $v04,$v03,5
    vxor $v04,$v04,$v23
    vsrl8 $v05,$v03,10
    vand $v03,$v01,$v20
    vaddc $v03,$v03,$v05
    vand $v03,$v03,$v23
    vsrl $v03,$v03,5
    vxor $v05,$v05,$v03
    vaddc $v08,$v01,$v04
    vaddc $v08,$v08,$v05
    b HudStore
    vor $v08,$v08,K1

HudGeneral:
    /* Mirrors hud_add_prepacked independently for eight lanes. */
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
HudStore:
    sqv $v08,0,0,t4
    addiu t4,t4,16
    bne t4,t5,HudVector
    addiu t3,t3,16

    move s0,a1
    move t1,a2
    li s4,%lo(HudTarget)
    jal DMAOutAsync
    addiu t0,t1,-1
HudNextRow:
    addiu s3,s3,-1
    bnez s3,HudRow
    addiu s5,s5,8
    jal DMAWaitIdle
    nop
    j RSPQ_Loop
    nop
