| crt0.S - (gcc) the 68000 program's start at $4000, as jcc68k's: the stack
| at $1B0000 ((skycache) was $1F0000: $1C0000-$1FFFFF holds the sky now; it
| grows into $1AB000-$1AFFFF, free past the status bar), statics zeroed, main.
	.section .text.start,"ax"
	.globl	_start
_start:
	move.l	#0x1B0000,%sp
	lea	__bss_start,%a0
	lea	_end,%a1
1:	cmp.l	%a1,%a0
	bcc.s	2f
	clr.l	(%a0)+
	bra.s	1b
2:	jsr	main
3:	bra.s	3b
