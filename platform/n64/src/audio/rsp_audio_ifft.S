#include <rsp_queue.inc>
.set noreorder
.set at
.data
RSPQ_BeginOverlayHeader
 RSPQ_DefineCommand AudioIfft,4
 RSPQ_DefineCommand AudioRdftIfft,4
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
#include "platform/n64/src/audio/audio_ifft_plan.inc"
.align 4
# For each group of eight mirrored RDFT pairs, C0 is
# ifftCoefficients[bitRev9[4*i+2]] and C1 is
# ifftCoefficients[bitRev9[4*i]] in the original 94x decoder.
RdftPlan:
 .half -32768,-32758,-32729,-32679,-32610,-32522,-32413,-32286
 .half 0,-804,-1608,-2411,-3212,-4011,-4808,-5602
 .half -32138,-31972,-31786,-31581,-31357,-31114,-30853,-30572
 .half -6393,-7180,-7962,-8740,-9512,-10279,-11039,-11793
 .half -30274,-29957,-29622,-29269,-28899,-28511,-28106,-27684
 .half -12540,-13279,-14010,-14733,-15447,-16151,-16846,-17531
 .half -27246,-26791,-26320,-25833,-25330,-24812,-24279,-23732
 .half -18205,-18868,-19520,-20160,-20788,-21403,-22006,-22595
 .half -23170,-22595,-22006,-21403,-20788,-20160,-19520,-18868
 .half -23170,-23732,-24279,-24812,-25330,-25833,-26320,-26791
 .half -18205,-17531,-16846,-16151,-15447,-14733,-14010,-13279
 .half -27246,-27684,-28106,-28511,-28899,-29269,-29622,-29957
 .half -12540,-11793,-11039,-10279,-9512,-8740,-7962,-7180
 .half -30274,-30572,-30853,-31114,-31357,-31581,-31786,-31972
 .half -6393,-5602,-4808,-4011,-3212,-2411,-1608,-804
 .half -32138,-32286,-32413,-32522,-32610,-32679,-32729,-32758
.bss
.align 4
# The combined command reads the two original lookahead words at 256/257.
# Keep the extra DMA padding separate from the original 512-byte input.
FftFrame: .ds.b 528
.text
AudioRdftIfft:
 b AudioIfftCommon
 li s8,1
AudioIfft:
 move s8,zero
AudioIfftCommon:
 sll s1,a0,8
 srl s1,s1,8
 move s0,s1
 li s4,%lo(FftFrame)
 sll t1,s8,3
 addiu t1,t1,512
 jal DMAIn
 addiu t0,t1,-1
 beqz s8,AudioIfftPhase
 nop

 # CPU-equivalent center wrap negate; the adjacent imaginary word is unchanged.
 lhu t0,256(s4)
 subu t0,zero,t0
 sh t0,256(s4)
 li s2,%lo(RdftPlan)
 li s3,%lo(FftFrame)
 li s5,%lo(FftFrame)+512
 li s6,8
 li t0,1
 mtc2 t0,$v20.e0
 vcopy $v20,$v20.e0
 li t0,0xfffe
 mtc2 t0,$v21.e0
 vcopy $v21,$v21.e0
RdftRotation:
 lqv $v05,0,0x0,s2
 lqv $v06,0,0x10,s2
 lsv $v01,0,0,s3
 lsv $v02,0,2,s3
 lsv $v03,0,0,s5
 lsv $v04,0,2,s5
 lsv $v01,2,4,s3
 lsv $v02,2,6,s3
 lsv $v03,2,-4,s5
 lsv $v04,2,-2,s5
 lsv $v01,4,8,s3
 lsv $v02,4,10,s3
 lsv $v03,4,-8,s5
 lsv $v04,4,-6,s5
 lsv $v01,6,12,s3
 lsv $v02,6,14,s3
 lsv $v03,6,-12,s5
 lsv $v04,6,-10,s5
 lsv $v01,8,16,s3
 lsv $v02,8,18,s3
 lsv $v03,8,-16,s5
 lsv $v04,8,-14,s5
 lsv $v01,10,20,s3
 lsv $v02,10,22,s3
 lsv $v03,10,-20,s5
 lsv $v04,10,-18,s5
 lsv $v01,12,24,s3
 lsv $v02,12,26,s3
 lsv $v03,12,-24,s5
 lsv $v04,12,-22,s5
 lsv $v01,14,28,s3
 lsv $v02,14,30,s3
 lsv $v03,14,-28,s5
 lsv $v04,14,-26,s5
 ctc2 zero,$0
 vadd $v12,$v01,$v03
 vsub $v13,$v01,$v03
 vsub $v14,$v02,$v04
 vadd $v15,$v02,$v04
 # Negate modulo16, including -32768.
 vsubc $v01,vzero,$v12
 vsubc $v02,vzero,$v14
 vsubc $v04,vzero,$v13
 vsubc $v03,vzero,$v15
 # tReal=round(2*aReal*cos -2*aImag*sin), retaining the SECOND-product tie rule.
 # (~aImag)*sin+sin is -aImag*sin even for -32768; no narrow negation.
 vnor $v07,$v04,vzero
 vmulf $v19,$v07,$v05
 vmacf $v19,$v05,$v20
 vsar $v08,COP2_ACC_LO
 vmacf $v19,$v03,$v06
 vsar $v09,COP2_ACC_MD
 ctc2 zero,$0
 veq $v19,$v08,vzero
 vand $v10,$v09,$v21
 vmrg $v09,$v10,$v09
 # tImag=round(2*aImag*cos +2*aReal*sin).
 vmulf $v19,$v03,$v05
 vsar $v08,COP2_ACC_LO
 vmacf $v19,$v04,$v06
 vsar $v10,COP2_ACC_MD
 ctc2 zero,$0
 veq $v19,$v08,vzero
 vand $v11,$v10,$v21
 vmrg $v10,$v11,$v10
 vadd $v11,$v01,$v10
 vadd $v12,$v02,$v09
 vsub $v13,$v01,$v10
 vsub $v14,$v09,$v02
 ssv $v11,0,0,s3
 ssv $v12,0,2,s3
 ssv $v13,0,0,s5
 ssv $v14,0,2,s5
 ssv $v11,2,4,s3
 ssv $v12,2,6,s3
 ssv $v13,2,-4,s5
 ssv $v14,2,-2,s5
 ssv $v11,4,8,s3
 ssv $v12,4,10,s3
 ssv $v13,4,-8,s5
 ssv $v14,4,-6,s5
 ssv $v11,6,12,s3
 ssv $v12,6,14,s3
 ssv $v13,6,-12,s5
 ssv $v14,6,-10,s5
 ssv $v11,8,16,s3
 ssv $v12,8,18,s3
 ssv $v13,8,-16,s5
 ssv $v14,8,-14,s5
 ssv $v11,10,20,s3
 ssv $v12,10,22,s3
 ssv $v13,10,-20,s5
 ssv $v14,10,-18,s5
 ssv $v11,12,24,s3
 ssv $v12,12,26,s3
 ssv $v13,12,-24,s5
 ssv $v14,12,-22,s5
 ssv $v11,14,28,s3
 ssv $v12,14,30,s3
 ssv $v13,14,-28,s5
 ssv $v14,14,-26,s5
 addiu s2,s2,32
 addiu s3,s3,32
 addiu s5,s5,-32
 addiu s6,s6,-1
 bnez s6,RdftRotation
 nop

 li s3,%lo(FftFrame)
 addiu s5,s3,256
 li s6,16
RdftCombine:
 lqv $v01,0,0,s3
 lqv $v02,0,0,s5
 vadd $v03,$v01,$v02
 vsub $v04,$v01,$v02
 sqv $v03,0,0,s3
 sqv $v04,0,0,s5
 addiu s3,s3,16
 addiu s6,s6,-1
 bnez s6,RdftCombine
 addiu s5,s5,16
AudioIfftPhase:
 li s2,%lo(FftPlan)
 li s3,128
 li s5,6
 # Constant integer1 and mask0xfffe; no saturated multiply destination is consumed.
 li t0,1
 mtc2 t0,$v20.e0
 vcopy $v20,$v20.e0
 li t0,0xfffe
 mtc2 t0,$v21.e0
 vcopy $v21,$v21.e0
FftPass:
 li s6,8
FftBatch:
 lqv $v05,0,0x10,s2
 lqv $v06,0,0x20,s2
 lhu t2,0(s2)
 addiu t2,t2,%lo(FftFrame)
 addu s7,t2,s3
 lsv $v01,0,0x0,t2
 lsv $v02,0,0x2,t2
 lsv $v03,0,0x0,s7
 lsv $v04,0,0x2,s7
 lhu t3,2(s2)
 addiu t3,t3,%lo(FftFrame)
 addu s7,t3,s3
 lsv $v01,2,0x0,t3
 lsv $v02,2,0x2,t3
 lsv $v03,2,0x0,s7
 lsv $v04,2,0x2,s7
 lhu t4,4(s2)
 addiu t4,t4,%lo(FftFrame)
 addu s7,t4,s3
 lsv $v01,4,0x0,t4
 lsv $v02,4,0x2,t4
 lsv $v03,4,0x0,s7
 lsv $v04,4,0x2,s7
 lhu t5,6(s2)
 addiu t5,t5,%lo(FftFrame)
 addu s7,t5,s3
 lsv $v01,6,0x0,t5
 lsv $v02,6,0x2,t5
 lsv $v03,6,0x0,s7
 lsv $v04,6,0x2,s7
 lhu t6,8(s2)
 addiu t6,t6,%lo(FftFrame)
 addu s7,t6,s3
 lsv $v01,8,0x0,t6
 lsv $v02,8,0x2,t6
 lsv $v03,8,0x0,s7
 lsv $v04,8,0x2,s7
 lhu t7,10(s2)
 addiu t7,t7,%lo(FftFrame)
 addu s7,t7,s3
 lsv $v01,10,0x0,t7
 lsv $v02,10,0x2,t7
 lsv $v03,10,0x0,s7
 lsv $v04,10,0x2,s7
 lhu t8,12(s2)
 addiu t8,t8,%lo(FftFrame)
 addu s7,t8,s3
 lsv $v01,12,0x0,t8
 lsv $v02,12,0x2,t8
 lsv $v03,12,0x0,s7
 lsv $v04,12,0x2,s7
 lhu t9,14(s2)
 addiu t9,t9,%lo(FftFrame)
 addu s7,t9,s3
 lsv $v01,14,0x0,t9
 lsv $v02,14,0x2,t9
 lsv $v03,14,0x0,s7
 lsv $v04,14,0x2,s7
 # tReal=round(2*aReal*cos -2*aImag*sin), retaining the SECOND-product tie rule.
 # (~aImag)*sin+sin is -aImag*sin even for -32768; no narrow negation.
 vnor $v07,$v04,vzero
 vmulf $v19,$v07,$v05
 vmacf $v19,$v05,$v20
 vsar $v08,COP2_ACC_LO
 vmacf $v19,$v03,$v06
 vsar $v09,COP2_ACC_MD
 ctc2 zero,$0
 veq $v19,$v08,vzero
 vand $v10,$v09,$v21
 vmrg $v09,$v10,$v09
 # tImag=round(2*aImag*cos +2*aReal*sin).
 vmulf $v19,$v03,$v05
 vsar $v08,COP2_ACC_LO
 vmacf $v19,$v04,$v06
 vsar $v10,COP2_ACC_MD
 ctc2 zero,$0
 veq $v19,$v08,vzero
 vand $v11,$v10,$v21
 vmrg $v10,$v11,$v10
 # Four independently saturated signed16 butterfly stores.
 vsub $v11,$v01,$v09
 vsub $v12,$v02,$v10
 vadd $v13,$v01,$v09
 vadd $v14,$v02,$v10
 addu s7,t2,s3
 ssv $v11,0,0x0,t2
 ssv $v12,0,0x2,t2
 ssv $v13,0,0x0,s7
 ssv $v14,0,0x2,s7
 addu s7,t3,s3
 ssv $v11,2,0x0,t3
 ssv $v12,2,0x2,t3
 ssv $v13,2,0x0,s7
 ssv $v14,2,0x2,s7
 addu s7,t4,s3
 ssv $v11,4,0x0,t4
 ssv $v12,4,0x2,t4
 ssv $v13,4,0x0,s7
 ssv $v14,4,0x2,s7
 addu s7,t5,s3
 ssv $v11,6,0x0,t5
 ssv $v12,6,0x2,t5
 ssv $v13,6,0x0,s7
 ssv $v14,6,0x2,s7
 addu s7,t6,s3
 ssv $v11,8,0x0,t6
 ssv $v12,8,0x2,t6
 ssv $v13,8,0x0,s7
 ssv $v14,8,0x2,s7
 addu s7,t7,s3
 ssv $v11,10,0x0,t7
 ssv $v12,10,0x2,t7
 ssv $v13,10,0x0,s7
 ssv $v14,10,0x2,s7
 addu s7,t8,s3
 ssv $v11,12,0x0,t8
 ssv $v12,12,0x2,t8
 ssv $v13,12,0x0,s7
 ssv $v14,12,0x2,s7
 addu s7,t9,s3
 ssv $v11,14,0x0,t9
 ssv $v12,14,0x2,t9
 ssv $v13,14,0x0,s7
 ssv $v14,14,0x2,s7
 addiu s2,s2,48
 addiu s6,s6,-1
 bnez s6,FftBatch
 nop
 srl s3,s3,1
 addiu s5,s5,-1
 bnez s5,FftPass
 nop
 move s0,s1
 li s4,%lo(FftFrame)
 sll t1,s8,3
 addiu t1,t1,512
 jal DMAOut
 addiu t0,t1,-1
 j RSPQ_Loop
 nop
