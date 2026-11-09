/* tests/host/vu0r_test.c's fixture for tools/host/vu0r_translate.py, in src/asm/vu0_render_*.s's form (the
 * words are not read except a c2's; the text is): a delay slot, a likely branch, a jump table, the divider's
 * latency, the MMI word shuffles, the MAC and clip flags. */
	.section	.text.func_00100000,"ax",@progbits
func_00100000:  /* 0x00100000 */
	.word	0x00000000  /* 00100000 addiu $sp,$sp,-32 */
	.word	0x00000000  /* 00100004 sd $s0,0($sp) */
	.word	0x00000000  /* 00100008 li $v0,0 */
	.word	0x00000000  /* 0010000C beqz $a1,.L00100020 */
	.word	0x00000000  /* 00100010 addiu $v0,$v0,5 */
	.word	0x00000000  /* 00100014 addiu $v0,$v0,100 */
	.word	0x00000000  /* 00100018 bnezl $a1,.L00100024 */
	.word	0x00000000  /* 0010001C addiu $v0,$v0,1000 */
	.word	0x00000000  /* 00100020 addiu $v0,$v0,7 */
	.word	0x00000000  /* 00100024 sw $v0,0($a0) */
	.word	0x00000000  /* 00100028 lqc2 $vf1,16($a0) */
	.word	0x00000000  /* 0010002C vdiv $Q,$vf0w,$vf1x */
	.word	0x00000000  /* 00100030 vwaitq */
	.word	0x00000000  /* 00100034 vdiv $Q,$vf0w,$vf1y */
	.word	0x00000000  /* 00100038 vmulq.xyzw $vf2xyzw,$vf1xyzw,$Q */
	.word	0x00000000  /* 0010003C vwaitq */
	.word	0x00000000  /* 00100040 vmulq.xyzw $vf3xyzw,$vf1xyzw,$Q */
	.word	0x00000000  /* 00100044 sqc2 $vf2,32($a0) */
	.word	0x00000000  /* 00100048 sqc2 $vf3,48($a0) */
	.word	0x00000000  /* 0010004C lui $t0,0x403 */
	.word	0x00000000  /* 00100050 ori $t0,$t0,0x201 */
	.word	0x00000000  /* 00100054 pextlb $t1,$zero,$t0 */
	.word	0x00000000  /* 00100058 pextlh $t2,$zero,$t1 */
	.word	0x00000000  /* 0010005C sq $t2,64($a0) */
	.word	0x00000000  /* 00100060 prot3w $t5,$t2 */
	.word	0x00000000  /* 00100064 sq $t5,96($a0) */
	.word	0x00000000  /* 00100068 pexew $t6,$t2 */
	.word	0x00000000  /* 0010006C sq $t6,112($a0) */
	.word	0x00000000  /* 00100070 ppacw $t7,$t2,$t5 */
	.word	0x00000000  /* 00100074 sq $t7,128($a0) */
	.word	0x00000000  /* 00100078 vsub.xyzw $vf4xyzw,$vf1xyzw,$vf1xyzw */
	.word	0x00000000  /* 0010007C cfc2 $t8,$vi17 */
	.word	0x00000000  /* 00100080 sw $t8,144($a0) */
	.word	0x4B8D09FF  /* 00100084 c2 0x18d09ff */
	.word	0x00000000  /* 00100088 cfc2 $t9,$vi18 */
	.word	0x00000000  /* 0010008C sw $t9,148($a0) */
	.word	0x00000000  /* 00100090 andi $v1,$a1,0x1 */
	.word	0x00000000  /* 00100094 sll $v1,$v1,0x2 */
	.word	0x00000000  /* 00100098 lui $t3,%hi(jtbl_00200000) */
	.reloc	.-4, R_MIPS_HI16, D_00200000
	.word	0x00000000  /* 0010009C addu $t3,$t3,$v1 */
	.word	0x00000000  /* 001000A0 lw $t3,%lo(jtbl_00200000)($t3) */
	.reloc	.-4, R_MIPS_LO16, D_00200000
	.word	0x00000000  /* 001000A4 jr $t3 */
	.word	0x00000000  /* 001000A8 li $t4,1 */
	.word	0x00000000  /* 001000AC li $t4,2 */
	.word	0x00000000  /* 001000B0 b .L001000C0 */
	.word	0x00000000  /* 001000B4 addiu $t4,$t4,10 */
	.word	0x00000000  /* 001000B8 addiu $t4,$t4,20 */
	.word	0x00000000  /* 001000BC nop */
	.word	0x00000000  /* 001000C0 sw $t4,80($a0) */
	.word	0x00000000  /* 001000C4 ld $s0,0($sp) */
	.word	0x00000000  /* 001000C8 jr $ra */
	.word	0x00000000  /* 001000CC addiu $sp,$sp,32 */
	.end	func_00100000
