#include <rsp_queue.inc>
.set noreorder
.set at
.data
RSPQ_BeginOverlayHeader
 RSPQ_DefineCommand BodyIndices,16
RSPQ_EndOverlayHeader
RSPQ_EmptySavedState
.bss
.align 4
BodyPacket: .ds.b 288
BodyRow: .ds.b 352
BodySmall: .ds.b 192
.text
/* One command/frame; every original row is <=255B. CPU owns a padded source
 * staging block. Packed vector loads/shift/stores retain all seven index bits. */
BodyIndices:
 sll s1,a0,8
 srl s1,s1,8
 move s2,a1
 andi s3,a2,65535
 srl s6,a2,16
 srl s5,a3,16
 andi s8,a3,65535
BodyNextRow:
 move s0,s1
 li s4,%lo(BodyPacket)
 addiu t4,s3,-1
 andi t4,t4,1
 bnez t4,BodyHeaderOnly
 nop
 li t1,272
 jal DMAIn
 li t0,DMA_SIZE(272,1)
 b BodyPacketReady
 nop
BodyHeaderOnly:
 li t1,8
 jal DMAIn
 li t0,DMA_SIZE(8,1)
BodyPacketReady:
 lbu t7,0(s4)
 addu s1,s1,t7
 addiu t0,s3,-1
 andi t0,t0,1
 bnez t0,BodySkip
 nop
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
 li t5,%lo(BodySmall)
 addu t6,t5,s8
 vnor $v01,vzero,vzero
SmallClear:
 sqv $v01,0,0,t5
 addiu t5,t5,16
 sltu t0,t5,t6
 bnez t0,SmallClear
 nop
 li t5,%lo(BodyRow)+1
 li t6,%lo(BodySmall)+1
 move t3,s5
SmallGather:
 lbu t0,0(t5)
 sb t0,0(t6)
 addiu t5,t5,2
 addiu t6,t6,1
 addiu t3,t3,-1
 bnez t3,SmallGather
 nop
 move s0,s2
 li s4,%lo(BodySmall)
 move t1,s8
 addiu t0,s8,-1
 jal DMAOut
 nop
 subu s2,s2,s8
BodySkip:
 addiu s3,s3,-1
 bnez s3,BodyNextRow
 nop
 j RSPQ_Loop
 nop
