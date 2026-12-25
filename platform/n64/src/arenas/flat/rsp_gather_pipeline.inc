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
    li s8, %lo(FlatRead)
    addiu k0, s8, 64
    li t8, 0x2700300f  #width16,height4,pitch640;fixedSP_RD_LEN
    # Prime block0 -> A, saving SDK-adjusted pointer.
    lw s0, 0(s5)
    sll s0, s0, 1
    addu s0, s1
FlatInlinePrimeA:
    mfc0 t2, COP0_DMA_FULL
    bnez t2, FlatInlinePrimeA
    nop
    mtc0 s0, COP0_DMA_RAMADDR
    mtc0 s8, COP0_DMA_SPADDR
    mtc0 t8, COP0_DMA_READ
    andi k1, s0, 7
    addu k1, k1, s8
    # Prime block1 -> B. Both read buffers remain distinct and aligned.
    lw s0, 4(s5)
    sll s0, s0, 1
    addu s0, s1
FlatInlinePrimeB:
    mfc0 t2, COP0_DMA_FULL
    bnez t2, FlatInlinePrimeB
    nop
    mtc0 s0, COP0_DMA_RAMADDR
    mtc0 k0, COP0_DMA_SPADDR
    mtc0 t8, COP0_DMA_READ
    andi t9, s0, 7
    addu t9, t9, k0
FlatGatherPipeline:
    slti t3, s7, 2
    bnez t3, FlatPipelineLastWait
    nop
FlatInlineReady:
    mfc0 t2, COP0_DMA_FULL
    bnez t2, FlatInlineReady
    nop
    b FlatPipelineGuard
    nop
FlatPipelineLastWait:
    # Only one transfer remains. Ready would not mean this final read finished.
FlatInlineIdle:
    mfc0 t2, COP0_DMA_BUSY
    bnez t2, FlatInlineIdle
    nop
FlatPipelineGuard:
    #16 explicit scalar instructions before LDV: FULL clears before final DMEM writes.
    move t4, k1             #1 oldest SDK-adjusted read pointer
    move k1, t9             #2 next adjusted pointer becomes oldest
    move t7, s8             #3 save aligned oldest buffer base
    move s8, k0             #4 swap aligned bases
    move k0, t7             #5 freed base is reusable only after copies below
    addiu t3, s6, 640       #6 destination second row
    addiu t5, t3, 640       #7 third row
    addiu t6, t5, 640       #8 fourth row
    addiu s5, s5, 4         #9 next reference cursor
    addiu s7, s7, -1        #10 remaining block count
    li t0, DMA_SIZE(16, 4)  #11 retained scalar guard slot
    li t1, 640             #12 retained scalar guard slot
    nop                    #13
    nop                    #14
    nop                    #15
    nop                    #16
    ldv $v01, 0x0, 0, t4
    ldv $v01, 0x8, 16, t4
    ldv $v02, 0x0, 32, t4
    ldv $v02, 0x8, 48, t4
    sdv $v01, 0x0, 0, s6
    sdv $v01, 0x8, 0, t3
    sdv $v02, 0x0, 0, t5
    sdv $v02, 0x8, 0, t6
    addiu s6, s6, 8
    beqz s7, FlatPipelineDone
    nop
    li t3, 1
    beq s7, t3, FlatGatherPipeline
    nop
    # Copy is complete; only now enqueue block i+2 into the freed aligned buffer.
    lw s0, 4(s5)
    sll s0, s0, 1
    addu s0, s1
FlatInlineNext:
    mfc0 t2, COP0_DMA_FULL
    bnez t2, FlatInlineNext
    nop
    mtc0 s0, COP0_DMA_RAMADDR
    mtc0 k0, COP0_DMA_SPADDR
    mtc0 t8, COP0_DMA_READ
    andi t9, s0, 7
    addu t9, t9, k0
    b FlatGatherPipeline
    nop
FlatPipelineDone:
    # Preserve the complete coarse band before replacing its DMEM pixels.
    move s0, s2
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)

#if KI_RSP_INLINE_GATHER
    li t3, %lo(FlatFastMasks)
    lqv $v20, 0, 0, t3
    lqv $v21, 0, 16, t3
    lqv $v22, 0, 32, t3
    li s6, %lo(FlatPixels)
    li s7, 160
FlatAverageFast:
    lqv $v01, 0, 0, s6
    addiu t3, s6, 2
    ldv $v02, 0, 0, t3
    ldv $v02, 8, 8, t3
    # Validated source domain: no RGB channel31, hence no cross-channel carries.
    vaddc $v03, $v01, $v20
    vand $v03, $v03, $v21
    vand $v04, $v02, $v21
    vsrl $v03, $v03, 1
    vsrl $v04, $v04, 1
    vaddc $v07, $v03, $v04
    vor $v07, $v07, $v22
    sqv $v07, 0, 0, s6
    addiu s7, s7, -1
    bnez s7, FlatAverageFast
    addiu s6, s6, 16

    move s0, s3
    li s4, %lo(FlatPixels)
    li t1, 2560
    jal DMAOut
    li t0, DMA_SIZE(2560, 1)
#else
#endif
    j RSPQ_Loop
    nop

