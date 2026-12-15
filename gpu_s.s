; gpu_s.s - overlay S: the sprites, after the walls and floors. ref.c's
; sprites(), step by step.
;
;     jas gpu_s.s --gpu --org 0xF03100 -o gpu_s.bin --map gpu_s.map
;
; Every sprite is a flat strip (a face sprite across the camera's right
; vector, a wall sprite along its own axis), made a segment in view as V
; does a wall. They are sorted far to near and
; drawn column by column, see-through colour 255 skipped. A column draws in
; the first visit through it (W's CHAIN, near to far, any sector) whose wall
; lies behind the sprite, between the rows that visit had open (Build's
; clipping).
;
; Registers kept all through:
;   r15 SV   r24 camera x  r25 y  r26 cos  r27 sin  r28 eye z
;   r29 link   r30 jump target   r23 s_view's link

	.include "gpu_defs.inc"
	.include "gpu_core.inc"

SV		equ	$F03F00		; 32 longs
DV		equ	$F03C80		; 32 longs: the sprite being drawn
VK		equ	$F03D00		; up to 8 visits of its sector
ORD		equ	$F03D20		; sprites on view, far to near: address
DEP		equ	$F03E20		; and depth (64 each)
MAXSPR		equ	64
SB_MIN		equ	4		; runs this long or longer: the Blitter draws them
; the Blitter's registers as long offsets from A1_BASE (as gpu_w.s)
BX_A1PIXEL	equ	3
BX_A1STEP	equ	4
BX_A1FSTEP	equ	5
BX_A1FPIXEL	equ	6
BX_A2PIXEL	equ	12
BX_BCMD		equ	14
BX_BCOUNT	equ	15

; SV slots
X_N		equ	0		; sprites on view
X_I		equ	1
X_NSPR		equ	2
X_BASE		equ	3
X_NV		equ	4
X_S		equ	5		; the sprite
X_FLIP		equ	6
X_X1		equ	7
X_Z1		equ	8
X_X2		equ	9
X_Z2		equ	10
X_XA		equ	11
X_ZA		equ	12
X_XB		equ	13
X_ZB		equ	14
X_C1		equ	15
X_C2		equ	16
X_SH		equ	17
X_XAS		equ	18
X_ZAS		equ	19
X_DXS		equ	20
X_DZ		equ	21
X_HOR		equ	22
X_FB		equ	23
X_NVK		equ	24
X_X		equ	25
X_TN		equ	26
X_TD		equ	27
X_Z		equ	28
X_T15		equ	29
X_U		equ	30
X_FLAGS		equ	31
; DV slots
Y_ADDR		equ	1
Y_LH		equ	2
Y_W		equ	3
Y_H		equ	4
Y_YREP		equ	5
Y_SHADE		equ	6
Y_VIS		equ	7
Y_HTOP		equ	8
Y_HBOT		equ	9
Y_U0		equ	10
Y_D0		equ	11
Y_YTOP		equ	12

	.gpu
	.org	OVL

s_start:
	; first the holes W left: each column's undrawn rows copied from the
	; last column to its left that had none (column 1 for the first ones)
	movei	#HOLES,r0
	movei	#$17F09C,r1		; CAM + C_FB * 4
	load	(r1),r1
	moveq	#0,r2			; x
	movei	#COLS,r3
	movei	#PITCH,r4
	moveq	#1,r12			; the last whole column
sh_col:
	load	(r0),r5
	addq	#4,r0
	move	r5,r6
	shrq	#24,r6			; top
	shlq	#8,r5
	shrq	#24,r5			; bottom
	cmp	r5,r6			; top - bottom
	jr	mi,sh_fill
	nop
	move	r2,r12			; a whole column
	jr	t,sh_next
	nop
sh_fill:
	move	r6,r8
	mult	r4,r8
	add	r1,r8
	add	r2,r8			; the first pixel
	move	r12,r9
	sub	r2,r9			; to the source column
	sub	r6,r5			; rows
sh_row:
	move	r8,r10
	add	r9,r10
	loadb	(r10),r11
	subq	#1,r5
	storeb	r11,(r8)
	jr	ne,sh_row
	add	r4,r8
sh_next:
	addq	#1,r2
	cmp	r2,r3			; COLS - x
	movei	#sh_col,r13
	jump	ne,(r13)
	nop
	; the Blitter for sprite columns, as W's: A1 a picture column (x = v),
	; A2 the screen a row down a pixel; see-through 255 skipped (DCOMPEN)
	movei	#A1_FLAGS,r0
	movei	#A1F_COL,r2
	store	r2,(r0)
	movei	#A2_BASE,r0
	store	r1,(r0)			; this frame's screen (r1 from the hole fill)
	movei	#A2_FLAGS,r0
	movei	#A2F_COLUMN,r2
	store	r2,(r0)
	movei	#A2_STEP,r0
	movei	#$10000,r2
	store	r2,(r0)
	movei	#B_PATD,r0
	moveq	#0,r2
	not	r2
	store	r2,(r0)
	addq	#4,r0
	store	r2,(r0)
	movei	#SV,r15
	movei	#CAM,r14
	load	(r14),r24
	load	(r14+C_Y),r25
	load	(r14+C_Z),r28
	load	(r14+C_COS),r26
	load	(r14+C_SIN),r27
	load	(r14+C_HOR),r0
	move	r0,r0
	store	r0,(r15+X_HOR)
	move	r0,r0
	load	(r14+C_FB),r0
	move	r0,r0
	store	r0,(r15+X_FB)
	move	r0,r0
	load	(r14+C_SPR),r0
	move	r0,r0
	store	r0,(r15+X_BASE)
	move	r0,r0
	load	(r14+C_NSPR),r0
	move	r0,r0
	store	r0,(r15+X_NSPR)
	movei	#VNV,r0
	load	(r0),r0
	move	r0,r0
	store	r0,(r15+X_NV)
	moveq	#0,r0
	store	r0,(r15)		; X_N
	store	r0,(r15+X_I)

; ═══════════ the sprites on view, far to near ═══════════
s_list:
	load	(r15+X_I),r10
	load	(r15+X_NSPR),r0
	cmp	r0,r10
	movei	#s_draw,r30
	jump	pl,(r30)
	nop
	load	(r15+X_BASE),r11
	move	r10,r0
	shlq	#5,r0
	move	r10,r1
	shlq	#4,r1
	add	r1,r0
	add	r0,r11			; the sprite: base + i * 48
	; (any sector: the column chains clip it, as Build does; a fence in the
	; void sector past the roof's edge was lost wherever that sector was
	; seen through another one first)
s_yes:
	move	r11,r0
	movei	#s_l1,r23
	movei	#s_view,r30
	jump	t,(r30)
	nop
s_l1:
	movei	#s_lnext,r30
	cmpq	#0,r1
	jump	eq,(r30)		; not on the screen
	nop
	load	(r15+X_ZA),r0
	load	(r15+X_ZB),r1
	add	r1,r0
	sharq	#1,r0			; its depth
	load	(r15),r1		; X_N
	movei	#MAXSPR,r2
	cmp	r2,r1
	jump	pl,(r30)		; full
	nop
	load	(r15+X_S),r11
	; insert: ORD/DEP stay sorted, deepest first
	move	r1,r2
	shlq	#2,r2
	movei	#ORD,r3
	add	r2,r3			; &ORD[n]
	movei	#DEP,r4
	add	r2,r4			; &DEP[n]
	movei	#s_put,r12
	movei	#s_ins,r13
s_ins:
	cmpq	#0,r1
	jump	eq,(r12)
	nop
	move	r4,r5
	subq	#4,r5
	load	(r5),r6			; DEP[j - 1]
	cmp	r0,r6			; it - d
	jr	pl,s_put		; deeper or level: it stays in front
	nop
	store	r6,(r4)
	move	r3,r7
	subq	#4,r7
	load	(r7),r8
	move	r8,r8
	store	r8,(r3)
	move	r7,r3
	move	r5,r4
	jump	t,(r13)
	subq	#1,r1
s_put:
	store	r0,(r4)
	store	r11,(r3)
	load	(r15),r1
	addq	#1,r1
	store	r1,(r15)
s_lnext:
	load	(r15+X_I),r0
	addq	#1,r0
	store	r0,(r15+X_I)
	movei	#s_list,r30
	jump	t,(r30)
	nop

; ═══════════ draw them ═══════════
s_draw:
	moveq	#0,r0
	store	r0,(r15+X_I)
s_dloop:
	load	(r15+X_I),r10
	load	(r15),r0		; X_N
	cmp	r0,r10
	movei	#s_done,r30
	jump	pl,(r30)
	nop
	move	r10,r0
	shlq	#2,r0
	movei	#ORD,r1
	add	r1,r0
	load	(r0),r11		; the sprite
	; its picture and heights into DV
	movei	#DV,r14
	move	r11,r0
	addq	#8,r0
	load	(r0),r1			; ztop
	addq	#4,r0
	load	(r0),r2			; zbot
	addq	#4,r0
	load	(r0),r3			; picture
	addq	#4,r0
	load	(r0),r4			; lh flags shade vis
	addq	#4,r0
	load	(r0),r5			; w << 16 | h
	addq	#12,r0
	load	(r0),r6			; axy << 16 | yrepeat
	sub	r28,r1
	sharq	#4,r1
	store	r1,(r14+Y_HTOP)
	sub	r28,r2
	sharq	#4,r2
	store	r2,(r14+Y_HBOT)
	move	r3,r3
	store	r3,(r14+Y_ADDR)
	move	r4,r7
	shrq	#24,r7
	store	r7,(r14+Y_LH)
	move	r4,r7
	shlq	#8,r7
	shrq	#24,r7
	store	r7,(r15+X_FLAGS)
	move	r4,r7
	shlq	#16,r7
	sharq	#24,r7
	store	r7,(r14+Y_SHADE)
	move	r4,r7
	shlq	#24,r7
	shrq	#24,r7
	store	r7,(r14+Y_VIS)
	move	r5,r7
	shrq	#16,r7
	store	r7,(r14+Y_W)
	move	r5,r7
	shlq	#16,r7
	shrq	#16,r7
	store	r7,(r14+Y_H)
	shlq	#16,r6
	shrq	#16,r6
	store	r6,(r14+Y_YREP)
	move	r11,r0
	movei	#s_d1,r23
	movei	#s_view,r30
	jump	t,(r30)
	nop
s_d1:
	movei	#s_dnext,r30
	cmpq	#0,r1
	jump	eq,(r30)
	nop
	; tn, td at the first column
	load	(r15+X_C1),r17
	move	r17,r17
	store	r17,(r15+X_X)
	move	r17,r5
	shlq	#1,r5
	addq	#1,r5
	movei	#COLS,r6
	sub	r6,r5
	load	(r15+X_ZAS),r9
	load	(r15+X_XAS),r8
	load	(r15+X_DXS),r10
	load	(r15+X_DZ),r11
	move	r5,r0
	imult	r9,r0
	move	r8,r1
	imult	r6,r1
	sub	r1,r0
	store	r0,(r15+X_TN)
	move	r10,r0
	imult	r6,r0
	move	r5,r1
	imult	r11,r1
	sub	r1,r0
	store	r0,(r15+X_TD)

; ── a column ──
s_col:
	; t (Q15) and Z, as W works them out
	load	(r15+X_TN),r19
	load	(r15+X_TD),r20
	move	r19,r5
	cmpq	#0,r5
	jr	pl,s_t1
	nop
	moveq	#0,r5
s_t1:
	cmp	r20,r5
	jr	mi,s_t2
	nop
	move	r20,r5
s_t2:
	move	r20,r7
	movei	#32767,r6
	movei	#s_t3,r8
	cmpq	#1,r7
	jump	mi,(r8)
	nop
	movei	#$10000,r8
	cmp	r8,r7
	jr	pl,s_tb
	nop
	shlq	#15,r5
	jr	t,s_td
	nop
s_tb:
	movei	#$100000,r8
	cmp	r8,r7
	jr	pl,s_tc
	nop
	shlq	#11,r5
	jr	t,s_td
	shrq	#4,r7
s_tc:
	shlq	#7,r5
	shrq	#8,r7
s_td:
	div	r7,r5
	move	r5,r6
	movei	#32767,r7
	cmp	r7,r6
	jr	mi,s_t3
	nop
	move	r7,r6
s_t3:
	store	r6,(r15+X_T15)
	load	(r15+X_DZ),r7
	imult	r6,r7
	sharq	#15,r7
	load	(r15+X_ZAS),r8
	add	r8,r7
	load	(r15+X_SH),r8
	neg	r8
	sh	r8,r7
	cmpq	#1,r7
	jr	pl,s_z1
	nop
	moveq	#1,r7
s_z1:
	store	r7,(r15+X_Z)
	; u across the picture
	load	(r14+Y_W),r8
	move	r6,r9
	mult	r8,r9
	shrq	#15,r9
	move	r8,r10
	subq	#1,r10
	cmp	r9,r10			; w - 1 - u
	jr	pl,s_u1
	nop
	move	r10,r9
s_u1:
	load	(r15+X_FLIP),r0
	cmpq	#0,r0
	jr	eq,s_u2
	nop
	sub	r9,r10
	move	r10,r9
s_u2:
	store	r9,(r15+X_U)
	; the first visit through this column (near to far, W's CHAIN) whose
	; wall lies behind the sprite: its open rows clip it
	load	(r15+X_X),r17
	move	r17,r2
	shlq	#7,r2
	movei	#CHAIN,r1
	add	r1,r2
	load	(r2),r1			; entries
	addq	#4,r2
	load	(r2),r4			; (sfind) the first entry, in flight
	load	(r15+X_Z),r7
	movei	#s_cnext,r30
	movei	#s_find,r9
	; (sfind) each entry's DRAM load is issued one entry ahead (the last one
	; reads a word past the chain: harmless, unused)
s_find:
	cmpq	#0,r1
	jump	eq,(r30)		; none: hidden here
	move	r4,r5			; (the delay slot) this entry: open rows, the wall's depth
	addq	#4,r2
	load	(r2),r4			; the next one
	subq	#1,r1
	move	r5,r6
	move	r5,r3
	shrq	#24,r5			; u0
	shlq	#8,r6
	shrq	#24,r6			; d0
	cmp	r6,r5
	jump	pl,(r9)			; closed
	shlq	#16,r3			; (the delay slot: harmless)
	shrq	#13,r3			; the wall's depth (x 8)
	addq	#8,r3			; (spclip) its upper bound: the depth was rounded down to
					; 8s, so a sprite 1 unit in front of its wall (a switch,
					; a sign, a crack) counted as behind it and vanished
	cmp	r3,r7			; Z - wall: >= 0, the wall is not behind it
	jump	pl,(r9)
	nop
	store	r5,(r14+Y_U0)
	store	r6,(r14+Y_D0)
	; its rows
	load	(r14+Y_HTOP),r11
	movei	#s_c1,r29
	movei	#s_row,r30
	jump	t,(r30)
	nop
s_c1:
	store	r12,(r14+Y_YTOP)
	load	(r14+Y_HBOT),r11
	movei	#s_c2,r29
	movei	#s_row,r30
	jump	t,(r30)
	nop
s_c2:
	move	r12,r1			; ybot
	load	(r14+Y_YTOP),r0		; ytop
	load	(r14+Y_U0),r2
	load	(r14+Y_D0),r3
	cmp	r2,r0			; ytop - u0
	jr	pl,s_r1
	nop
	move	r2,r0
s_r1:
	cmp	r3,r0			; r0 - d0
	jr	mi,s_r2
	nop
	move	r3,r0
s_r2:
	cmp	r2,r1
	jr	pl,s_r3
	nop
	move	r2,r1
s_r3:
	cmp	r3,r1
	jr	mi,s_r4
	nop
	move	r3,r1
s_r4:
	movei	#s_cnext,r30
	cmp	r1,r0			; r0 - r1
	jump	pl,(r30)		; nothing to draw
	nop
	; shade level
	load	(r15+X_Z),r10
	movei	#65535,r11
	cmp	r11,r10
	jr	mi,s_s1
	nop
	move	r11,r10
s_s1:
	move	r10,r11
	shrq	#2,r11
	load	(r14+Y_VIS),r12
	imult	r12,r11
	sharq	#12,r11
	load	(r14+Y_SHADE),r12
	add	r12,r11
	jr	pl,s_s2
	nop
	moveq	#0,r11
s_s2:
	moveq	#31,r12
	cmp	r12,r11
	jr	mi,s_s3
	nop
	move	r12,r11
s_s3:
	shrq	#3,r11			; (spr4) level 0..3: sprites keep 4 shade copies
	; its column: picture + ((u << 2 | level) >> lh) * h ((pack) columns at
	; their real height; lh 0, or 2 for a full-bright picture: u * h)
	load	(r15+X_U),r9
	shlq	#2,r9
	or	r11,r9
	load	(r14+Y_LH),r12
	sh	r12,r9
	load	(r14+Y_H),r12
	mult	r12,r9
	load	(r14+Y_ADDR),r12
	add	r12,r9
	; texels a row: Z 1638 / yrepeat (16.16; 4 x 65536 / FY)
	movei	#1638,r12
	mult	r12,r10
	load	(r14+Y_YREP),r12
	div	r12,r10
	move	r10,r8			; vstep
	; v at the first row: vstep * (r0 - ytop)
	load	(r14+Y_YTOP),r12
	move	r0,r13
	sub	r12,r13			; >= 0
	move	r8,r5
	shlq	#16,r5
	shrq	#16,r5
	mult	r13,r5
	move	r8,r6
	shrq	#16,r6
	mult	r13,r6
	shlq	#16,r6
	add	r6,r5			; v
	; where: screen + row * 160 + x
	move	r0,r13
	shlq	#5,r13
	move	r0,r12
	shlq	#7,r12
	add	r12,r13
	load	(r15+X_FB),r12
	add	r12,r13
	add	r17,r13
	sub	r0,r1			; rows
	load	(r14+Y_H),r7		; h
	movei	#PITCH,r3
	movei	#255,r11
	; the rows before v reaches h (after them the texel is clamped to h - 1:
	; one texel, drawn by the tail loop): ceil((h << 16 - v) / vstep)
	move	r7,r6
	shlq	#16,r6
	moveq	#0,r16
	cmp	r6,r5			; v - (h << 16)
	jr	pl,s_pn1
	nop
	sub	r5,r6
	add	r8,r6
	subq	#1,r6
	div	r8,r6
	or	r6,r6
	move	r6,r16
	cmp	r1,r16			; n1 - rows
	jr	mi,s_pn1
	nop
	move	r1,r16
s_pn1:
	sub	r16,r1			; the clamped tail
	load	(r15+X_FLAGS),r10
	subq	#1,r7			; h - 1
	movei	#s_gpu,r6
	cmpq	#SB_MIN,r16
	jump	mi,(r6)			; a short run: the GPU
	nop
	; ── the Blitter draws the n1 rows (r0 the first row, r17 x) ──
	; A1's base must be a phrase: the column's offset in it goes into x.
	; Straight: x = off + v. Flipped: texel h - 1 - (v >> 16) =
	; ((h - 1 + off) << 16 + 65535 - v) >> 16, stepping by -vstep
	moveq	#7,r2
	and	r9,r2			; offset
	btst	#3,r10
	jr	ne,s_bflip
	move	r9,r10			; (the delay slot) the tail's texel, flipped: row 0
	add	r7,r10			; straight: h - 1
	move	r2,r6
	shlq	#16,r6
	add	r5,r6			; x (16.16)
	move	r8,r12			; its step
	jr	t,s_bgo
	nop
s_bflip:
	move	r7,r6
	add	r2,r6
	shlq	#16,r6
	movei	#65535,r12
	add	r12,r6
	sub	r5,r6
	move	r8,r12
	neg	r12
s_bgo:
	sub	r2,r9			; A1_BASE: the phrase
	move	r6,r2
	shrq	#16,r2			; A1_PIXEL: (y 0) | x
	shlq	#16,r6
	shrq	#16,r6			; A1_FPIXEL: x frac
	move	r12,r18
	shrq	#16,r18			; A1_STEP: x a row, int
	shlq	#16,r12
	shrq	#16,r12			; A1_FSTEP
	move	r0,r19
	shlq	#16,r19
	or	r17,r19			; A2_PIXEL: (row << 16) | x
	move	r16,r20
	shlq	#16,r20
	addq	#1,r20			; B_COUNT: n1 rows of one pixel
	movei	#A1_BASE,r14
	movei	#BLIT_GUARD,r21
s_bw:
	load	(r14+BX_BCMD),r22
	subq	#1,r21
	jr	eq,s_bwd		; a wedged Blitter: a torn column, not a freeze
	nop
	btst	#0,r22
	jr	eq,s_bw
	nop
s_bwd:
	store	r9,(r14)		; A1_BASE
	store	r2,(r14+BX_A1PIXEL)
	store	r6,(r14+BX_A1FPIXEL)
	store	r18,(r14+BX_A1STEP)
	store	r12,(r14+BX_A1FSTEP)
	store	r19,(r14+BX_A2PIXEL)
	store	r20,(r14+BX_BCOUNT)
	movei	#BCMD_SPR,r22
	store	r22,(r14+BX_BCMD)	; go
	movei	#DV,r14			; r14 is DV again
	move	r16,r6			; the screen past them: + n1 * PITCH
	mult	r3,r6
	add	r6,r13
	movei	#s_tail,r30
	jump	t,(r30)
	nop
s_gpu:
	movei	#B_CMD,r21		; the Blitter idle first: a farther sprite's
	movei	#BLIT_GUARD,r22		; blit must not land over these pixels
s_wa:
	load	(r21),r20
	subq	#1,r22
	jr	eq,s_wad
	nop
	btst	#0,r20
	jr	eq,s_wa
	nop
s_wad:
	movei	#s_flip,r4
	btst	#3,r10
	jump	ne,(r4)
	nop
	move	r9,r10
	add	r7,r10			; the tail's texel: h - 1
	movei	#s_tail,r30
	cmpq	#0,r16
	jump	eq,(r30)
	nop
	movei	#s_pa,r4
s_pa:
	move	r5,r0
	shrq	#16,r0
	add	r9,r0
	loadb	(r0),r2
	add	r8,r5
	cmp	r11,r2
	jr	eq,s_pa1		; see-through
	subq	#1,r16
	storeb	r2,(r13)
s_pa1:
	jump	ne,(r4)
	add	r3,r13
	jump	t,(r30)
	nop
s_flip:
	move	r9,r10			; the tail's texel: h - 1 - (h - 1) = 0
	add	r7,r9			; flipped: column + h - 1 - tv
	movei	#s_tail,r30
	cmpq	#0,r16
	jump	eq,(r30)
	nop
	movei	#s_pb,r4
s_pb:
	move	r5,r2
	shrq	#16,r2
	move	r9,r0
	sub	r2,r0
	loadb	(r0),r2
	add	r8,r5
	cmp	r11,r2
	jr	eq,s_pb1
	subq	#1,r16
	storeb	r2,(r13)
s_pb1:
	jump	ne,(r4)
	add	r3,r13
s_tail:
	movei	#s_cnext,r30
	cmpq	#0,r1
	jump	eq,(r30)
	nop
	loadb	(r10),r2
	cmp	r11,r2
	jump	eq,(r30)
	nop
	movei	#B_CMD,r21		; the Blitter idle first: a farther sprite's
	movei	#BLIT_GUARD,r22		; blit must not land over these pixels
s_wb:
	load	(r21),r20
	subq	#1,r22
	jr	eq,s_wbd
	nop
	btst	#0,r20
	jr	eq,s_wb
	nop
s_wbd:
s_tl:
	storeb	r2,(r13)
	subq	#1,r1
	jr	ne,s_tl
	add	r3,r13

s_cnext:
	load	(r15+X_TN),r0
	load	(r15+X_ZAS),r1
	shlq	#1,r1
	add	r1,r0
	store	r0,(r15+X_TN)
	load	(r15+X_TD),r0
	load	(r15+X_DZ),r1
	shlq	#1,r1
	sub	r1,r0
	store	r0,(r15+X_TD)
	load	(r15+X_X),r0
	addq	#1,r0
	store	r0,(r15+X_X)
	load	(r15+X_C2),r1
	cmp	r0,r1			; c2 - x
	movei	#s_col,r30
	jump	pl,(r30)
	nop
s_dnext:
	load	(r15+X_I),r0
	addq	#1,r0
	store	r0,(r15+X_I)
	movei	#s_dloop,r30
	jump	t,(r30)
	nop

s_done:
	movei	#B_CMD,r21		; the Blitter idle first: a farther sprite's
	movei	#BLIT_GUARD,r22		; blit must not land over these pixels
s_wc:
	load	(r21),r20
	subq	#1,r22
	jr	eq,s_wcd
	nop
	btst	#0,r20
	jr	eq,s_wc
	nop
s_wcd:
	movei	#next_phase,r30
	jump	t,(r30)
	nop

; ═══════════ subroutines ═══════════

; r11 = a height against the eye -> r12 = its row at depth X_Z (r10, r13)
s_row:
	movei	#32767,r13
	cmp	r13,r11
	jr	mi,s_w1
	nop
	move	r13,r11
s_w1:
	not	r13
	cmp	r13,r11
	jr	pl,s_w2
	nop
	move	r13,r11
s_w2:
	movei	#FY,r12
	imult	r11,r12
	move	r12,r13
	abs	r13
	load	(r15+X_Z),r10
	shlq	#9,r10
	movei	#s_w3,r9
	cmp	r10,r13
	jump	mi,(r9)
	nop
	movei	#1000,r13
	btst	#31,r12
	jr	eq,s_w2b
	nop
	neg	r13
s_w2b:
	move	r13,r12
	jump	t,(r29)
	nop
s_w3:
	load	(r15+X_Z),r10
	btst	#31,r12
	jr	eq,s_w4
	nop
	div	r10,r13
	move	r13,r11
	load	(r15+X_HOR),r12
	sub	r11,r12
	jump	t,(r29)
	nop
s_w4:
	add	r10,r13
	subq	#1,r13
	div	r10,r13
	move	r13,r11
	load	(r15+X_HOR),r12
	add	r11,r12
	jump	t,(r29)
	nop

; a world point r2 = x, r3 = y -> view space r1 = X, r2 = Z (r3-r7)
s_xpt:
	sub	r24,r2
	sub	r25,r3
	move	r2,r4
	sharq	#2,r4
	move	r3,r5
	sharq	#2,r5
	move	r5,r1
	imult	r26,r1
	move	r4,r6
	imult	r27,r6
	sub	r6,r1
	sharq	#12,r1
	imult	r26,r4
	imult	r27,r5
	add	r5,r4
	sharq	#12,r4
	moveq	#3,r7
	and	r7,r2
	and	r7,r3
	move	r3,r5
	imult	r26,r5
	move	r2,r6
	imult	r27,r6
	sub	r6,r5
	sharq	#14,r5
	add	r5,r1
	imult	r26,r2
	imult	r27,r3
	add	r3,r2
	sharq	#14,r2
	add	r4,r2
	jump	t,(r29)
	nop

; r1 = X, r2 = Z (>= NEARZ) -> r3 = screen x in 1/256 columns (r4, r5)
s_proj:
	move	r1,r4
	abs	r4
	movei	#s_pin,r6
	cmp	r2,r4
	jump	mi,(r6)
	nop
	movei	#COLS*256,r3
	btst	#31,r1
	jr	eq,s_pret
	nop
	moveq	#0,r3
s_pret:
	jump	t,(r29)
	nop
s_pin:
	move	r2,r3
	movei	#65535,r5
s_pn:
	cmp	r5,r3
	jr	mi,s_pd
	nop
	shrq	#1,r4
	jr	t,s_pn
	shrq	#1,r3
s_pd:
	shlq	#16,r4
	div	r3,r4
	move	r4,r3
	movei	#80,r5
	mult	r5,r3
	shrq	#8,r3
	movei	#COLS*128,r5
	btst	#31,r1
	jr	ne,s_pneg
	nop
	add	r5,r3
	jr	t,s_pdone
	nop
s_pneg:
	sub	r3,r5
	move	r5,r3
s_pdone:
	jump	t,(r29)
	nop

; ── sprite r0 as a segment in view -> r1 = 1 if on the screen; X_C1, X_C2,
; X_SH, X_XAS, X_ZAS, X_DXS, X_DZ, X_ZA, X_ZB, X_FLIP. Returns through r23.
s_view:
	store	r0,(r15+X_S)
	move	r0,r10
	load	(r10),r8		; x
	addq	#4,r10
	load	(r10),r9		; y
	addq	#16,r10
	load	(r10),r11		; lh flags shade vis
	addq	#8,r10
	load	(r10),r12		; left << 16 | width
	addq	#4,r10
	load	(r10),r13		; sector << 16 | axx
	addq	#4,r10
	load	(r10),r10		; axy << 16 | yrepeat
	shlq	#8,r11
	shrq	#24,r11			; flags
	move	r11,r0
	shrq	#1,r0
	moveq	#1,r1
	and	r1,r0
	store	r0,(r15+X_FLIP)		; x-flipped
	movei	#s_v1,r1
	btst	#0,r11
	jump	ne,(r1)
	nop
	move	r13,r13
	move	r27,r13			; a face sprite: the camera's right (-sin, cos)
	neg	r13
	move	r10,r10
	move	r26,r10
	jr	t,s_v2
	nop
s_v1:
	shlq	#16,r13
	sharq	#16,r13			; axx
	sharq	#16,r10			; axy
s_v2:
	; P1 = pos + axis * left, P2 = P1 + axis * width
	move	r12,r0
	sharq	#16,r0			; left
	move	r0,r1
	imult	r13,r0
	sharq	#14,r0
	add	r0,r8			; x1
	imult	r10,r1
	sharq	#14,r1
	add	r1,r9			; y1
	shlq	#16,r12
	sharq	#16,r12			; width
	move	r12,r0
	imult	r13,r0
	sharq	#14,r0
	add	r8,r0			; x2
	imult	r10,r12
	sharq	#14,r12
	add	r9,r12			; y2
	store	r0,(r15+X_X2)		; (for now)
	store	r12,(r15+X_Z2)
	move	r8,r2
	move	r9,r3
	movei	#s_v3,r29
	movei	#s_xpt,r30
	jump	t,(r30)
	nop
s_v3:
	store	r1,(r15+X_X1)
	store	r2,(r15+X_Z1)
	load	(r15+X_X2),r2
	load	(r15+X_Z2),r3
	movei	#s_v4,r29
	movei	#s_xpt,r30
	jump	t,(r30)
	nop
s_v4:
	store	r1,(r15+X_X2)
	store	r2,(r15+X_Z2)
	; a wall sprite facing away: one-sided ones vanish, the rest turn round
	btst	#0,r11
	movei	#s_v5,r30
	jump	eq,(r30)
	nop
	load	(r15+X_X1),r3
	load	(r15+X_Z1),r4
	sharq	#4,r3
	sharq	#4,r4
	move	r1,r5
	sharq	#4,r5			; X2 >> 4
	move	r2,r6
	sharq	#4,r6			; Z2 >> 4
	imult	r6,r3			; X1 Z2
	imult	r5,r4			; X2 Z1
	sub	r4,r3
	jump	mi,(r30)		; facing
	nop
	btst	#2,r11
	movei	#s_vout,r30
	jump	ne,(r30)		; one-sided
	nop
	load	(r15+X_X1),r3
	load	(r15+X_Z1),r4
	store	r1,(r15+X_X1)
	store	r2,(r15+X_Z1)
	move	r3,r3
	store	r3,(r15+X_X2)
	move	r4,r4
	store	r4,(r15+X_Z2)
	load	(r15+X_FLIP),r0
	moveq	#1,r1
	xor	r1,r0
	store	r0,(r15+X_FLIP)
s_v5:
	load	(r15+X_X1),r1
	load	(r15+X_Z1),r2
	move	r3,r3
	load	(r15+X_X2),r3
	move	r4,r4
	load	(r15+X_Z2),r4
	; the near plane: Pa = (r8, r9), Pb = (r10, r11)
	movei	#NEARZ,r5
	move	r1,r8
	move	r2,r9
	move	r3,r10
	move	r4,r11
	cmp	r5,r2
	movei	#s_z1in,r30
	jump	pl,(r30)
	nop
	cmp	r5,r4
	movei	#s_vout,r30
	jump	mi,(r30)
	nop
	move	r5,r6
	sub	r2,r6
	move	r4,r12
	sub	r2,r12
	movei	#65535,r13
s_fan:
	cmp	r13,r12
	jr	mi,s_fad
	nop
	shrq	#1,r6
	jr	t,s_fan
	shrq	#1,r12
s_fad:
	shlq	#15,r6
	div	r12,r6
	move	r6,r13
	movei	#32767,r12
	cmp	r12,r13
	jr	mi,s_faok
	nop
	move	r12,r13
s_faok:
	move	r13,r6
	move	r3,r8
	sub	r1,r8
	MULF	r8,r6,r12,r13
	add	r1,r8
	move	r5,r9
	movei	#s_clipped,r30
	jump	t,(r30)
	nop
s_z1in:
	cmp	r5,r4
	movei	#s_clipped,r30
	jump	pl,(r30)
	nop
	move	r5,r12
	sub	r4,r12
	move	r2,r13
	sub	r4,r13
	movei	#65535,r0
s_fbn:
	cmp	r0,r13
	jr	mi,s_fbd
	nop
	shrq	#1,r12
	jr	t,s_fbn
	shrq	#1,r13
s_fbd:
	shlq	#15,r12
	div	r13,r12
	move	r12,r13
	movei	#32767,r12
	cmp	r12,r13
	jr	mi,s_fbok
	nop
	move	r12,r13
s_fbok:
	move	r1,r10
	sub	r3,r10
	MULF	r10,r13,r12,r0
	add	r3,r10
	move	r5,r11
s_clipped:
	movei	#s_vout,r30
	cmp	r8,r9
	jr	pl,s_nr
	nop
	cmp	r10,r11
	jump	mi,(r30)
	nop
s_nr:
	move	r8,r12
	add	r9,r12
	jr	pl,s_nl
	nop
	move	r10,r12
	add	r11,r12
	jump	mi,(r30)
	nop
s_nl:
	store	r8,(r15+X_XA)
	store	r9,(r15+X_ZA)
	store	r10,(r15+X_XB)
	store	r11,(r15+X_ZB)
	move	r8,r1
	move	r9,r2
	movei	#s_v6,r29
	movei	#s_proj,r30
	jump	t,(r30)
	nop
s_v6:
	movei	#127,r0
	add	r0,r3
	sharq	#8,r3
	jr	pl,s_c1ok
	nop
	moveq	#0,r3
s_c1ok:
	store	r3,(r15+X_C1)
	load	(r15+X_XB),r1
	load	(r15+X_ZB),r2
	movei	#s_v7,r29
	movei	#s_proj,r30
	jump	t,(r30)
	nop
s_v7:
	movei	#127,r0
	add	r0,r3
	sharq	#8,r3
	subq	#1,r3
	movei	#COLS-1,r0
	cmp	r3,r0
	jr	pl,s_c2ok
	nop
	move	r0,r3
s_c2ok:
	store	r3,(r15+X_C2)
	load	(r15+X_C1),r0
	cmp	r0,r3
	movei	#s_vout,r30
	jump	mi,(r30)
	nop
	; scaled ends, from the unclipped ends (t counts across the whole sprite)
	load	(r15+X_X1),r8
	load	(r15+X_Z1),r9
	load	(r15+X_X2),r10
	load	(r15+X_Z2),r11
	move	r8,r12
	abs	r12
	move	r9,r13
	abs	r13
	or	r13,r12
	move	r10,r13
	abs	r13
	or	r13,r12
	move	r11,r13
	abs	r13
	or	r13,r12
	moveq	#0,r13
	movei	#16384,r0
s_sh:
	cmp	r0,r12
	jr	mi,s_shd
	nop
	shrq	#1,r12
	addq	#1,r13
	jr	t,s_sh
	nop
s_shd:
	store	r13,(r15+X_SH)
	sha	r13,r8
	sha	r13,r9
	sha	r13,r10
	sha	r13,r11
	sub	r9,r11
	sub	r8,r10
	store	r8,(r15+X_XAS)
	store	r9,(r15+X_ZAS)
	store	r10,(r15+X_DXS)
	store	r11,(r15+X_DZ)
	moveq	#1,r1
	jump	t,(r23)
	nop
s_vout:
	moveq	#0,r1
	jump	t,(r23)
	nop
