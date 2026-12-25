#include <rsp_queue.inc>

    .set noreorder
    .set at
    .data
RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand SceneryDraw, 16
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState

    .align 4
SceneryLaneBits:
    .half 0,2,4,8,0,32,64,128
SceneryLaneScales:
    .half 0,32768,16384,8192,0,2048,1024,512

    .bss
    .align 4
SceneryConfig: .ds.b 16
ScenerySpans:  .ds.b 512
SceneryInput:  .ds.b 656
SceneryOutput: .ds.b 640

    .text
.macro SceneryPropagate
    andi t7,t7,0xee
    andi t6,t6,0xff
    sll t8,t6,1
    and t8,t8,t7
    or t6,t6,t8
    sll t8,t6,1
    and t8,t8,t7
    or t6,t6,t8
    sll t6,t6,1
    mtc2 t6,$v06.e0
    vand $v06,$v24,$v06.e0
    vmudl $v06,$v06,$v25
.endm

.macro SceneryConstant reg, literal
    li t3,\literal
    mtc2 t3,\reg\().e0
    vcopy \reg,\reg\().e0
.endm

/* a0 descriptors, a1 count, a2 first affected framebuffer row, a3 total
 * bytes in the original alpha correction range. Each descriptor has one
 * nonzero-quad source RGBA16 span with alpha cleared and its exact destination. */
SceneryDraw:
    sll s5,a0,8
    srl s5,s5,8
    move s3,a1
    sw a2,%lo(SceneryConfig)
    sw a3,%lo(SceneryConfig+4)
    SceneryConstant $v18,0x8000
    SceneryConstant $v19,0x03e0
    SceneryConstant $v20,0x003e
    SceneryConstant $v21,0x8420
    SceneryConstant $v27,0x07c0
    SceneryConstant $v16,0x0840
    SceneryConstant $v17,0xfffe
    vnor $v26,vzero,vzero
    vcopy $v28,vzero
    li t3,%lo(SceneryLaneBits)
    lqv $v24,0,0,t3
    lqv $v25,0,16,t3
SceneryLoad:
    li s7,32
    sltu t3,s3,s7
    beqz t3,SceneryLoadReady
    nop
    move s7,s3
SceneryLoadReady:
    subu s3,s3,s7
    move s0,s5
    li s4,%lo(ScenerySpans)
    sll t1,s7,4
    addu s5,s5,t1
    jal DMAIn
    addiu t0,t1,-1
    move s6,s4
ScenerySpan:
    lw s0,0(s6)
    lw a1,4(s6)
    lw a2,8(s6)
    move t1,a2
    li s4,%lo(SceneryInput)
    jal DMAInAsync
    addiu t0,t1,-1
    move t3,s4
    move s0,a1
    move t1,a2
    li s4,%lo(SceneryOutput)
    jal DMAIn
    addiu t0,t1,-1
    move t4,s4
    addu t5,s4,a2

SceneryVector:
    addiu t9,t4,8
    beq t9,t5,ScenerySingle
    nop
    lqv $v01,0,0,t4
    ldv $v02,0,0,t3
    b SceneryColor
    ldv $v02,8,8,t3
ScenerySingle:
    vcopy $v01,K1
    vcopy $v02,vzero
    ldv $v01,0,0,t4
    ldv $v02,0,0,t3
SceneryColor:
    /* Source is already in native RGBA channel order with alpha cleared. */
    vand $v03,$v01,$v17
    vaddc $v05,$v03,$v02
    cfc2 t6,$0
    andi t6,t6,255
    bnez t6,SceneryGeneral
    vxor $v07,$v03,$v02
    vxor $v07,$v07,$v05
    vand $v07,$v07,$v16
    vand $v04,$v01,K1
    vxor $v04,$v04,K1
    vor $v07,$v07,$v04
    ctc2 zero,$0
    veq $v07,$v07,vzero
    cfc2 t7,$1
    andi t7,t7,255
    li t6,255
    bne t7,t6,SceneryGeneral
    nop
    b SceneryStore
    vor $v03,$v05,K1
SceneryGeneral:
    /* Convert retained native source exactly back to its 15-bit BGR word. */
    vsrl8 $v10,$v02,11
    vsrl $v11,$v02,1
    vand $v11,$v11,$v19
    vor $v10,$v10,$v11
    vand $v11,$v02,$v20
    vsll8 $v11,$v11,9
    vor $v02,$v10,$v11
    vsrl8 $v03,$v01,11
    vsrl $v04,$v01,1
    vand $v04,$v04,$v19
    vor $v03,$v03,$v04
    vand $v04,$v01,$v20
    vsll8 $v04,$v04,9
    vor $v03,$v03,$v04
    vxor $v04,$v01,K1
    vsll8 $v04,$v04,15
    vor $v03,$v03,$v04

    vaddc $v05,$v03,$v02
    /* Flags from lanes 3 and 7 cannot feed another packed word. Test low
     * outgoing lanes explicitly by keeping lane bits0..2 and4..6. */
    cfc2 t6,$0
    andi t6,t6,0x77
    beqz t6,SceneryCarryMask
    nop
    ctc2 zero,$0
    veq $v10,$v05,$v26
    cfc2 t7,$1
    SceneryPropagate
    vaddc $v05,$v05,$v06

SceneryCarryMask:
    vxor $v07,$v03,$v02
    vxor $v07,$v07,$v05
    vand $v07,$v07,$v21
    vsubc $v09,$v05,$v07
    cfc2 t6,$0
    andi t8,t6,0x77
    beqz t8,SceneryCorrect
    srl t7,t6,8
    nor t7,t7,zero
    SceneryPropagate
    vsubc $v09,$v09,$v06

SceneryCorrect:
    vsrl $v08,$v07,5
    vsubc $v08,$v07,$v08
    vor $v09,$v09,$v08
    vor $v28,$v28,$v09

    vsll8 $v03,$v09,11
    vsll $v04,$v09,1
    vand $v04,$v04,$v27
    vor $v03,$v03,$v04
    vsrl8 $v04,$v09,9
    vand $v04,$v04,$v20
    vor $v03,$v03,$v04
    vxor $v04,$v09,$v18
    vsrl8 $v04,$v04,15
    vor $v03,$v03,$v04
SceneryStore:
    sqv $v03,0,0,t4
    addiu t3,t3,16
    addiu t4,t4,16
    sltu t9,t4,t5
    bnez t9,SceneryVector
    nop
    move s0,a1
    move t1,a2
    li s4,%lo(SceneryOutput)
    jal DMAOutAsync
    addiu t0,t1,-1
    addiu s7,s7,-1
    bnez s7,ScenerySpan
    addiu s6,s6,16
    bnez s3,SceneryLoad
    nop

    jal DMAWaitIdle
    nop
    /* The scalar painter normalizes the affected row envelope only when
     * a signed intermediate word appears in an actual drawn group. */
    vand $v28,$v28,$v18
    ctc2 zero,$0
    veq $v28,$v28,vzero
    cfc2 t3,$1
    andi t3,t3,255
    li t4,255
    beq t3,t4,SceneryDone
    nop
    lw s5,%lo(SceneryConfig)
    lw s3,%lo(SceneryConfig+4)
SceneryNormalizeBand:
    li s7,640
    sltu t3,s3,s7
    beqz t3,SceneryNormalizeReady
    nop
    move s7,s3
SceneryNormalizeReady:
    move s0,s5
    move t1,s7
    li s4,%lo(SceneryOutput)
    jal DMAIn
    addiu t0,t1,-1
    move t4,s4
    addu t5,s4,s7
SceneryNormalize:
    lqv $v01,0,0,t4
    vor $v01,$v01,K1
    sqv $v01,0,0,t4
    addiu t4,t4,16
    bne t4,t5,SceneryNormalize
    nop
    move s0,s5
    move t1,s7
    li s4,%lo(SceneryOutput)
    jal DMAOut
    addiu t0,t1,-1
    addu s5,s5,s7
    subu s3,s3,s7
    bnez s3,SceneryNormalizeBand
    nop
SceneryDone:
    j RSPQ_Loop
    nop
