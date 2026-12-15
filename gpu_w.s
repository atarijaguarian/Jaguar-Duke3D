; gpu_w.s - overlay W: the walls and the sky, column by column, from T's
; SEG records; each visit's ceiling and floor rows into its plane buffer.
; ref.c's walls().
;
;     jas gpu_w.s --gpu --org 0xF03100 -o gpu_w.bin --map gpu_w.map
;
; Per column, in GPU RAM: W_CLIP = the rows still open (top, bottom) and the
; ones the visit's wall leaves open behind it (committed when the next visit
; starts). V gave each column of a visit to exactly one wall, so W just draws.
;
; Registers in the column loop:
;   r14 WSEG (the record)  r15 WV  r16 the next record  r17 x  r18 x2
;   r19 tn  r20 dtn  r21 td  r22 dtd  r23 W_CLIP  r24 w_col  r25 horizon
;   r26 32768  r27 the visit's plane buffer  r28 flags  r29 link
;   r30 jump target  r31 the column's plane buffer entry

	.include "gpu_defs.inc"
	.include "gpu_core.inc"

WSEG		equ	$F03A00		; the SEG record being drawn (29 longs)
; the Blitter's registers as long offsets from A1_BASE ($F02200), for
; store (r14+n) with r14 = A1_BASE in w_blitcol (jr4, JagRacer's way)
BX_A1PIXEL	equ	3		; $F0220C
BX_A1STEP	equ	4		; $F02210
BX_A1FSTEP	equ	5		; $F02214
BX_A1FPIXEL	equ	6		; $F02218
BX_A2PIXEL	equ	12		; $F02230
BX_BCMD		equ	14		; $F02238
BX_BCOUNT	equ	15		; $F0223C
; WV slots
V_PX1		equ	0		; the visit's window
V_PX2		equ	1
V_PPB		equ	2		; its plane buffer (for the commit)
V_Z		equ	3
V_U4		equ	4
V_VIS		equ	5
V_X		equ	6
V_SKYA0		equ	7
V_SKYV0		equ	8
V_SKYADDR	equ	9
V_YC		equ	10
V_YF		equ	11
V_U0		equ	12
V_D0		equ	13
V_PWALL		equ	14
V_CLIPA		equ	15
V_T15		equ	16
V_NU		equ	17
V_ND		equ	18
V_PBW		equ	19		; the column's plane word, kept over w_sky (its blits use r13)
V_UD		equ	20
V_PARTS		equ	21		; (wedge) the SEG record's PARTA in DRAM (PARTB 16 bytes on)		; (jr6) the column's open rows, u0 << 24 | d0 << 16

	.gpu
	.org	OVL

w_start:
	movei	#WV,r15
	movei	#CAM,r14
	load	(r14+C_HOR),r25
	load	(r14+C_FB),r26
	load	(r14+C_SKYADDR),r0
	move	r0,r0
	store	r0,(r15+V_SKYADDR)
	move	r0,r0
	load	(r14+C_SKYV0),r0
	move	r0,r0
	store	r0,(r15+V_SKYV0)
	move	r0,r0
	load	(r14+C_ANG),r0		; the sky: (ang - 159 * 1.6) << 16
	shlq	#16,r0
	movei	#16672358,r1
	sub	r1,r0
	store	r0,(r15+V_SKYA0)
	movei	#W_CLIP,r23
	movei	#w_col,r24		; (wedge) the column loop's address, for w_cnext
	movei	#COLS,r0
	movei	#$00A600A6,r1		; open: rows 0 .. ROWS (166)
	move	r23,r2
	movei	#W_KEYS,r3		; and each column's chain empty (its count
	moveq	#0,r4			; here in GPU RAM, CHAIN's [0] at the end:
w_init:					; a DRAM store read straight back is stale)
	store	r1,(r2)
	store	r4,(r3)
	addq	#4,r3
	addq	#4,r2
	subq	#1,r0
	jr	ne,w_init
	nop
	; the Blitter, for columns: A1 a picture column, A2 this frame's screen
	; (the last frame's last blit must be done first)
	movei	#B_CMD,r0
	movei	#BLIT_GUARD,r1
w_bw:
	load	(r0),r2
	subq	#1,r1
	jr	eq,w_bwd
	nop
	btst	#0,r2
	jr	eq,w_bw
	nop
w_bwd:
	movei	#A1_FLAGS,r0
	movei	#A1F_COL,r1
	store	r1,(r0)
	movei	#A2_BASE,r0
	store	r26,(r0)
	movei	#32768,r26		; (wedge) r26 = 32768 from here: the rows' clamp
	movei	#A2_FLAGS,r0
	movei	#A2F_COLUMN,r1
	store	r1,(r0)
	movei	#A2_STEP,r0
	movei	#$10000,r1		; a row down after each pixel
	store	r1,(r0)
	moveq	#0,r0
	store	r0,(r15)
	subq	#1,r0
	store	r0,(r15+V_PX2)		; no visit yet
	movei	#CMDS,r16
	movei	#WSEG,r14

; ═════════════════════════════ the records ═════════════════════════════
w_next:
	load	(r16),r0
	shrq	#24,r0
	movei	#w_seg,r30
	cmpq	#R_SEG,r0
	jump	eq,(r30)
	nop
	movei	#w_visit,r30
	cmpq	#R_VISIT,r0
	jump	eq,(r30)
	nop
	movei	#w_end,r29
	movei	#w_commit,r30
	jump	t,(r30)
	nop
w_end:
	; the last column's blit done before P and S draw on the screen
	movei	#B_CMD,r0
	movei	#BLIT_GUARD,r1
w_ew:
	load	(r0),r2
	subq	#1,r1
	jr	eq,w_ewd
	nop
	btst	#0,r2
	jr	eq,w_ew
	nop
w_ewd:
	; the rows still open in each column were drawn by nothing (a column V
	; lost at a portal's corner, or past the visit limit): S fills them
	movei	#HOLES,r1
	move	r23,r2
	movei	#COLS,r3
w_hcopy:
	load	(r2),r4
	addq	#4,r2
	subq	#1,r3
	store	r4,(r1)
	jr	ne,w_hcopy
	addq	#4,r1
	; the chains' counts into CHAIN[x][0] for S
	movei	#W_KEYS,r2
	movei	#CHAIN,r1
	movei	#COLS,r3
	movei	#CH_MAX*4,r5
w_ccopy:
	load	(r2),r4
	addq	#4,r2
	subq	#1,r3
	store	r4,(r1)
	jr	ne,w_ccopy
	add	r5,r1
	movei	#next_phase,r30
	jump	t,(r30)
	nop

; ── a visit: commit the last one, then open this one's window ──
w_visit:
	movei	#w_v1,r29
	movei	#w_commit,r30
	jump	t,(r30)
	nop
w_v1:
	move	r16,r0
	addq	#4,r0
	load	(r0),r1			; x1 << 16 | x2
	addq	#4,r0
	load	(r0),r27		; its plane buffer
	addq	#4,r0
	load	(r0),r12		; the parent's
	addq	#4,r0
	load	(r0),r13		; its portal wall
	addq	#20,r16
	move	r1,r2
	shrq	#16,r2			; x1
	shlq	#16,r1
	shrq	#16,r1			; x2
	store	r2,(r15)
	store	r1,(r15+V_PX2)
	move	r27,r27
	store	r27,(r15+V_PPB)
	move	r13,r13
	store	r13,(r15+V_PWALL)
	; its plane entries empty; pending rows = current (V gave each of its
	; columns to one wall: no column is drawn twice in a visit)
	move	r1,r3
	sub	r2,r3
	addq	#1,r3			; columns
	move	r2,r4
	shlq	#3,r4
	add	r27,r4			; &pb[x1]
	move	r2,r5
	shlq	#2,r5
	add	r23,r5			; &CLIP[x1]
	moveq	#0,r6
w_vclr:
	store	r6,(r4)
	move	r4,r9
	addq	#4,r9
	store	r6,(r9)
	addq	#8,r4
	load	(r5),r7
	shrq	#16,r7
	move	r7,r8
	shlq	#16,r8
	or	r7,r8
	store	r8,(r5)
	subq	#1,r3
	jr	ne,w_vclr
	addq	#4,r5
	movei	#w_next,r30
	jump	t,(r30)
	nop

; ── a SEG record: into WSEG, then its columns ──
w_seg:
	; (wedge) the per-segment longs straight into registers; only ZA .. DHNF
	; (SG_ZA .. SG_DHNF, 13 longs, read every column) copied into WSEG; the
	; parts stay in DRAM (w_part reads them through V_PARTS)
	move	r16,r1
	load	(r1),r28		; flags (low byte)
	addq	#4,r1
	load	(r1),r17		; x1 << 16 | x2
	addq	#8,r1			; (SG_WALL: not needed)
	load	(r1),r19		; tn
	addq	#4,r1
	load	(r1),r20		; dtn
	addq	#4,r1
	load	(r1),r21		; td
	addq	#4,r1
	load	(r1),r22		; dtd
	addq	#4,r1			; SG_ZA
	movei	#WSEG+SG_ZA*4,r0
	load	(r1),r3
	addq	#4,r1
	load	(r1),r4
	addq	#4,r1
	load	(r1),r5
	addq	#4,r1
	load	(r1),r6
	addq	#4,r1
	load	(r1),r7
	addq	#4,r1
	load	(r1),r8
	addq	#4,r1
	load	(r1),r9
	addq	#4,r1
	load	(r1),r10
	addq	#4,r1
	store	r3,(r0)
	addq	#4,r0
	store	r4,(r0)
	addq	#4,r0
	store	r5,(r0)
	addq	#4,r0
	store	r6,(r0)
	addq	#4,r0
	store	r7,(r0)
	addq	#4,r0
	store	r8,(r0)
	addq	#4,r0
	store	r9,(r0)
	addq	#4,r0
	store	r10,(r0)
	addq	#4,r0
	load	(r1),r3
	addq	#4,r1
	load	(r1),r4
	addq	#4,r1
	load	(r1),r5
	addq	#4,r1
	load	(r1),r6
	addq	#4,r1
	load	(r1),r7
	addq	#4,r1			; SG_VIS
	load	(r1),r8
	addq	#4,r1			; SG_PARTA
	store	r3,(r0)
	addq	#4,r0
	store	r4,(r0)
	addq	#4,r0
	store	r5,(r0)
	addq	#4,r0
	store	r6,(r0)
	addq	#4,r0
	store	r7,(r0)			; (8 + 5 = SG_DHNF - SG_ZA + 1: change both if it changes)
	move	r8,r8
	store	r8,(r15+V_VIS)
	movei	#WSEG+SG_PARTA*4,r0
	store	r0,(r15+V_PARTS)
	load	(r1),r3
	addq	#4,r1
	load	(r1),r4
	addq	#4,r1
	load	(r1),r5
	addq	#4,r1
	load	(r1),r6
	addq	#4,r1
	load	(r1),r7
	addq	#4,r1
	load	(r1),r8
	addq	#4,r1
	load	(r1),r9
	addq	#4,r1
	load	(r1),r10
	store	r3,(r0)
	addq	#4,r0
	store	r4,(r0)
	addq	#4,r0
	store	r5,(r0)
	addq	#4,r0
	store	r6,(r0)
	addq	#4,r0
	store	r7,(r0)
	addq	#4,r0
	store	r8,(r0)
	addq	#4,r0
	store	r9,(r0)
	addq	#4,r0
	store	r10,(r0)
	movei	#SEG_LONGS*4,r0
	add	r0,r16
	shlq	#24,r28
	shrq	#24,r28			; flags
	move	r17,r18
	shrq	#16,r17			; x1
	shlq	#16,r18
	shrq	#16,r18			; x2
	store	r17,(r15+V_X)

; ═════════════════════════════ a column ════════════════════════════════
w_col:	; (V_X stored by the caller: w_cnext does it in its delay slot)
	; (wedge) the column's values stay in registers: r3 u0, r4 d0, r5 the
	; open rows' word (u0 << 24 | d0 << 16), r6 t (Q15), r10 Z, r7 yc, r8 yf;
	; they go to WV only around a call (w_part, w_sky clobber r0-r13)
	move	r17,r1
	shlq	#2,r1
	add	r23,r1			; &CLIP[x]
	load	(r1),r5
	movei	#w_cnext,r30
	move	r5,r3
	shrq	#24,r3			; u0
	move	r5,r4
	shlq	#8,r4
	shrq	#24,r4			; d0
	cmp	r4,r3
	jump	pl,(r30)		; closed
	shrq	#16,r5			; (the delay slot: harmless when closed)
	shlq	#16,r5			; u0 << 24 | d0 << 16
	; t = tn / td (clamped to 0..1), as Q15; td <= 0: the ray runs along
	; the wall: far end
	move	r21,r7
	movei	#32767,r6
	movei	#w_tz,r8
	cmpq	#1,r7
	jump	mi,(r8)
	nop
	move	r19,r6
	cmpq	#0,r6
	jr	pl,w_t1
	nop
	moveq	#0,r6
w_t1:
	cmp	r21,r6
	jr	mi,w_t2
	nop
	move	r21,r6
w_t2:
	; (n << 15) / td in integer steps that fit 32 bits: td < 2^16, < 2^20, < 2^24
	movei	#$10000,r8
	cmp	r8,r7
	jr	pl,w_tb
	nop
	shlq	#15,r6
	jr	t,w_tz
	div	r7,r6
w_tb:
	movei	#$100000,r8
	cmp	r8,r7
	jr	pl,w_tc
	nop
	shlq	#11,r6
	shrq	#4,r7
	jr	t,w_tz
	div	r7,r6
w_tc:
	shlq	#7,r6
	shrq	#8,r7
	div	r7,r6
w_tz:
	load	(r14+SG_DZ),r10
	load	(r14+SG_DU),r11
	movei	#32767,r8
	cmp	r8,r6
	jr	mi,w_t3
	nop
	move	r8,r6
w_t3:
	; Z = (za + t dz) << shift
	imult	r6,r10
	sharq	#15,r10
	load	(r14+SG_ZA),r8
	add	r8,r10
	load	(r14+SG_SHIFT),r8
	neg	r8
	sh	r8,r10
	cmpq	#1,r10
	jr	pl,w_z1
	imult	r6,r11			; (the delay slot: u's product)
	moveq	#1,r10
w_z1:
	; u (x 16)
	sharq	#15,r11
	load	(r14+SG_UA),r8
	add	r8,r11
	store	r11,(r15+V_U4)
	; the ceiling's row here
	load	(r14+SG_DHC),r11
	imult	r6,r11
	sharq	#15,r11
	load	(r14+SG_HC),r12
	add	r12,r11
	add	r26,r11			; to -32768 .. 32767: sat16 of + 32768
	sat16	r11
	sub	r26,r11
	movei	#FY,r12
	imult	r11,r12			; n = H * FY
	move	r12,r13
	abs	r13
	move	r10,r0
	shlq	#9,r0
	cmp	r0,r13			; |n| - (Z << 9)
	jr	pl,wr_x1		; (rare: off the screen)
	btst	#31,r12
	jr	eq,wr_b1
	nop
	div	r10,r13			; above the eye: hor - floor(a / Z)
	move	r25,r12
	jr	t,wr_c1
	sub	r13,r12
wr_b1:
	add	r10,r13			; below: hor + ceil(a / Z)
	subq	#1,r13
	div	r10,r13
	move	r25,r12
	jr	t,wr_c1
	add	r13,r12
wr_x1:
	sharq	#31,r12			; off the screen: -1 above the eye, 1024 below
	bset	#10,r12
wr_c1:
	cmp	r3,r12
	jr	pl,wr_d1
	nop
	move	r3,r12
wr_d1:
	cmp	r12,r4			; d0 - r12
	jr	pl,wr_e1
	nop
	move	r4,r12
wr_e1:
	move	r12,r7			; yc
	; the floor's
	load	(r14+SG_DHF),r11
	imult	r6,r11
	sharq	#15,r11
	load	(r14+SG_HF),r12
	add	r12,r11
	add	r26,r11			; to -32768 .. 32767: sat16 of + 32768
	sat16	r11
	sub	r26,r11
	movei	#FY,r12
	imult	r11,r12			; n = H * FY
	move	r12,r13
	abs	r13
	move	r10,r0
	shlq	#9,r0
	cmp	r0,r13			; |n| - (Z << 9)
	jr	pl,wr_x2		; (rare: off the screen)
	btst	#31,r12
	jr	eq,wr_b2
	nop
	div	r10,r13			; above the eye: hor - floor(a / Z)
	move	r25,r12
	jr	t,wr_c2
	sub	r13,r12
wr_b2:
	add	r10,r13			; below: hor + ceil(a / Z)
	subq	#1,r13
	div	r10,r13
	move	r25,r12
	jr	t,wr_c2
	add	r13,r12
wr_x2:
	sharq	#31,r12			; off the screen: -1 above the eye, 1024 below
	bset	#10,r12
wr_c2:
	cmp	r3,r12
	jr	pl,wr_d2
	nop
	move	r3,r12
wr_d2:
	cmp	r12,r4			; d0 - r12
	jr	pl,wr_e2
	nop
	move	r4,r12
wr_e2:
	cmp	r7,r12			; yf - yc
	jr	pl,w_c5
	nop
	move	r7,r12
w_c5:
	move	r12,r8			; yf
	move	r17,r31
	shlq	#3,r31
	add	r27,r31			; &pb[x]
	; for the sprites: the rows open when the visit began, the wall's depth
	move	r10,r0
	shrq	#3,r0
	sat16	r0			; up to $FFFF
w_zq:
	or	r5,r0
	move	r31,r2
	addq	#4,r2
	store	r0,(r2)
	; and onto the column's chain (CHAIN + x * 128 + n * 4, n from 1; the
	; count in W_KEYS[x] until w_end)
	movei	#W_KEYS-W_CLIP,r2
	add	r1,r2			; &W_KEYS[x]
	load	(r2),r9			; n
	movei	#CH_MAX-1,r11
	cmp	r11,r9			; n - 31
	jr	pl,w_chd		; full: deeper visits left off
	nop
	addq	#1,r9
	store	r9,(r2)
	move	r17,r2
	shlq	#7,r2
	shlq	#2,r9
	add	r9,r2
	movei	#CHAIN,r9
	add	r9,r2
	store	r0,(r2)
w_chd:
	; the plane word: ctop << 24 | cbot << 16 | ftop << 8 | fbot (a sky's
	; rows drawn now instead, its half 0: w_skyc)
	move	r3,r13
	shlq	#8,r13
	or	r7,r13
	shlq	#8,r13
	or	r8,r13
	shlq	#8,r13
	or	r4,r13
	move	r28,r0
	shlq	#27,r0
	shrq	#30,r0			; SF_CSKY | SF_FSKY
	movei	#w_skyc,r30
	jump	ne,(r30)
	nop
w_c9:
	store	r13,(r31)
	; ── the wall ──
	movei	#w_solid,r30
	btst	#0,r28			; SF_PORTAL
	jump	eq,(r30)
	move	r3,r9			; (the delay slot) nu = u0
	move	r4,r2			; nd = d0
	movei	#w_pl,r30
	btst	#1,r28			; SF_UPPER
	jump	eq,(r30)
	nop
	; the upper wall: yc .. ync
	load	(r14+SG_DHNC),r11
	imult	r6,r11
	sharq	#15,r11
	load	(r14+SG_HNC),r12
	add	r12,r11
	add	r26,r11			; to -32768 .. 32767: sat16 of + 32768
	sat16	r11
	sub	r26,r11
	movei	#FY,r12
	imult	r11,r12			; n = H * FY
	move	r12,r13
	abs	r13
	move	r10,r0
	shlq	#9,r0
	cmp	r0,r13			; |n| - (Z << 9)
	jr	pl,wr_x3		; (rare: off the screen)
	btst	#31,r12
	jr	eq,wr_b3
	nop
	div	r10,r13			; above the eye: hor - floor(a / Z)
	move	r25,r12
	jr	t,wr_c3
	sub	r13,r12
wr_b3:
	add	r10,r13			; below: hor + ceil(a / Z)
	subq	#1,r13
	div	r10,r13
	move	r25,r12
	jr	t,wr_c3
	add	r13,r12
wr_x3:
	sharq	#31,r12			; off the screen: -1 above the eye, 1024 below
	bset	#10,r12
wr_c3:
	cmp	r3,r12
	jr	pl,wr_d3
	nop
	move	r3,r12
wr_d3:
	cmp	r12,r4			; d0 - r12
	jr	pl,wr_e3
	nop
	move	r4,r12
wr_e3:
	move	r7,r9			; nu = max(yc, ync)
	cmp	r12,r7			; yc - ync
	movei	#w_pl,r30
	jump	pl,(r30)		; none
	nop
	move	r12,r9
	store	r10,(r15+V_Z)
	store	r6,(r15+V_T15)
	store	r3,(r15+V_U0)
	store	r4,(r15+V_D0)
	store	r5,(r15+V_UD)
	store	r8,(r15+V_YF)
	store	r9,(r15+V_NU)
	move	r7,r0
	move	r12,r1
	load	(r15+V_PARTS),r2
	movei	#w_pu1,r29
	movei	#w_part,r30
	jump	t,(r30)
	cmp	r1,r0			; (the delay slot: w_part's first test)
w_pu1:
	load	(r15+V_Z),r10
	load	(r15+V_T15),r6
	load	(r15+V_U0),r3
	load	(r15+V_D0),r4
	load	(r15+V_UD),r5
	load	(r15+V_YF),r8
	load	(r15+V_NU),r9
	move	r4,r2			; nd = d0
w_pl:
	movei	#w_pe,r30
	btst	#2,r28			; SF_LOWER
	jump	eq,(r30)
	nop
	; the lower wall: ynf .. yf
	load	(r14+SG_DHNF),r11
	imult	r6,r11
	sharq	#15,r11
	load	(r14+SG_HNF),r12
	add	r12,r11
	add	r26,r11			; to -32768 .. 32767: sat16 of + 32768
	sat16	r11
	sub	r26,r11
	movei	#FY,r12
	imult	r11,r12			; n = H * FY
	move	r12,r13
	abs	r13
	move	r10,r0
	shlq	#9,r0
	cmp	r0,r13			; |n| - (Z << 9)
	jr	pl,wr_x4		; (rare: off the screen)
	btst	#31,r12
	jr	eq,wr_b4
	nop
	div	r10,r13			; above the eye: hor - floor(a / Z)
	move	r25,r12
	jr	t,wr_c4
	sub	r13,r12
wr_b4:
	add	r10,r13			; below: hor + ceil(a / Z)
	subq	#1,r13
	div	r10,r13
	move	r25,r12
	jr	t,wr_c4
	add	r13,r12
wr_x4:
	sharq	#31,r12			; off the screen: -1 above the eye, 1024 below
	bset	#10,r12
wr_c4:
	cmp	r3,r12
	jr	pl,wr_d4
	nop
	move	r3,r12
wr_d4:
	cmp	r12,r4			; d0 - r12
	jr	pl,wr_e4
	nop
	move	r4,r12
wr_e4:
	move	r8,r2			; nd = min(yf, ynf)
	cmp	r8,r12			; ynf - yf
	movei	#w_pe,r30
	jump	pl,(r30)		; none
	nop
	move	r12,r2
	store	r10,(r15+V_Z)
	store	r5,(r15+V_UD)
	store	r9,(r15+V_NU)
	store	r12,(r15+V_ND)
	move	r12,r0
	move	r8,r1
	load	(r15+V_PARTS),r2
	addq	#16,r2			; PARTB
	movei	#w_pl1,r29
	movei	#w_part,r30
	jump	t,(r30)
	cmp	r1,r0			; (the delay slot: w_part's first test)
w_pl1:
	load	(r15+V_UD),r5
	load	(r15+V_NU),r9
	load	(r15+V_ND),r2
w_pe:
	cmp	r9,r2			; nd - nu
	jr	pl,w_pe1
	nop
	move	r9,r2
w_pe1:
	shlq	#8,r9
	or	r9,r5
	or	r2,r5			; pending rows: nu .. nd
	move	r17,r1
	shlq	#2,r1
	add	r23,r1
	store	r5,(r1)

w_cnext:
	add	r20,r19
	add	r22,r21
	addq	#1,r17
	cmp	r17,r18			; x2 - x
	jump	pl,(r24)		; w_col
	store	r17,(r15+V_X)		; (the delay slot: harmless on the way out)
	movei	#w_next,r30
	jump	t,(r30)
	nop

; a wall: rows yc .. yf; closed behind it
w_solid:
	store	r10,(r15+V_Z)
	move	r7,r0
	move	r8,r1
	load	(r15+V_PARTS),r2
	movei	#w_so1,r29
	movei	#w_part,r30
	jump	t,(r30)
	cmp	r1,r0			; (the delay slot: w_part's first test)
w_so1:
	move	r17,r1
	shlq	#2,r1
	add	r23,r1
	load	(r1),r2
	shrq	#16,r2
	shlq	#16,r2
	movei	#ROWS<<8,r3
	or	r3,r2
	store	r2,(r1)
	movei	#w_cnext,r30
	jump	t,(r30)
	nop

; a sky ceiling and/or floor: its rows drawn now, its half of the plane word 0.
; (wedge) First the quick case: no sky rows in this column (u0 >= yc for the
; ceiling, yf >= d0 for the floor): the half zeroed, nothing drawn
w_skyc:
	btst	#3,r28			; SF_CSKY
	jr	eq,w_kq1
	nop
	shlq	#16,r13
	shrq	#16,r13
	cmp	r7,r3			; u0 - yc
	jr	mi,w_kslow		; rows to draw
	nop
w_kq1:
	btst	#4,r28			; SF_FSKY
	jr	eq,w_kq2
	nop
	shrq	#16,r13
	shlq	#16,r13
	cmp	r4,r8			; yf - d0
	jr	mi,w_kslow
	nop
w_kq2:
	movei	#w_c9,r30
	jump	t,(r30)
	nop
w_kslow:				; (the masks below are the same: harmless twice)
	store	r3,(r15+V_U0)
	store	r4,(r15+V_D0)
	store	r5,(r15+V_UD)
	store	r6,(r15+V_T15)
	store	r7,(r15+V_YC)
	store	r8,(r15+V_YF)
	store	r10,(r15+V_Z)
	store	r13,(r15+V_PBW)
	btst	#3,r28			; SF_CSKY
	jr	eq,w_kyf
	nop
	move	r3,r0
	move	r7,r1
	movei	#w_ky1,r29
	movei	#w_sky,r30
	jump	t,(r30)
	cmp	r1,r0			; (the delay slot: w_sky's first test)
w_ky1:
	load	(r15+V_PBW),r13
	shlq	#16,r13
	shrq	#16,r13
	store	r13,(r15+V_PBW)
w_kyf:
	btst	#4,r28			; SF_FSKY
	jr	eq,w_kyd
	nop
	load	(r15+V_YF),r0
	load	(r15+V_D0),r1
	movei	#w_ky2,r29
	movei	#w_sky,r30
	jump	t,(r30)
	cmp	r1,r0			; (the delay slot: w_sky's first test)
w_ky2:
	load	(r15+V_PBW),r13
	shrq	#16,r13
	shlq	#16,r13
	store	r13,(r15+V_PBW)
w_kyd:
	load	(r15+V_U0),r3
	load	(r15+V_D0),r4
	load	(r15+V_UD),r5
	load	(r15+V_T15),r6
	load	(r15+V_YC),r7
	load	(r15+V_YF),r8
	load	(r15+V_Z),r10
	load	(r15+V_PBW),r13
	movei	#w_c9,r30
	jump	t,(r30)
	nop

; ═════════════════════════════ subroutines ═════════════════════════════

; commit the visit's window: pending rows -> current (r0-r6)
w_commit:
	load	(r15),r0
	load	(r15+V_PX2),r1
	cmp	r0,r1
	jr	pl,w_cm0
	nop
	jump	t,(r29)			; no visit yet
	nop
w_cm0:
	sub	r0,r1
	addq	#1,r1
	move	r0,r2
	shlq	#2,r2
	add	r23,r2			; &CLIP[x1]
w_cm1:
	load	(r2),r5
	shlq	#16,r5
	move	r5,r6
	shrq	#16,r6
	or	r6,r5
	store	r5,(r2)
	addq	#4,r2
	subq	#1,r1
	jr	ne,w_cm1
	nop
	jump	t,(r29)
	nop

; the sky: rows r0 .. r1 - 1 of column V_X
w_sky:
	jr	mi,w_sk0		; (flags: cmp r1,r0 in the caller's delay slot)
	load	(r15+V_X),r2		; (the delay slot)
	jump	t,(r29)
	nop
w_sk0:
	move	r2,r3
	shlq	#1,r3
	add	r2,r3
	shlq	#16,r3			; 3x << 16
	movei	#13107,r4
	mult	r2,r4
	add	r4,r3			; x * 3.2 << 16
	load	(r15+V_SKYA0),r4
	add	r4,r3
	shrq	#17,r3
	movei	#1023,r4
	and	r4,r3
	shlq	#8,r3			; 256 rows a column (assets.py SKY_ROWS)
	load	(r15+V_SKYADDR),r4
	add	r4,r3			; its column
	movei	#65536,r4		; a texel a row (FY 160; was 160 / 192)
	move	r0,r5
	shlq	#16,r5
	load	(r15+V_SKYV0),r6
	add	r6,r5			; v
	move	r3,r9			; its column
	move	r4,r8			; v a row
	moveq	#8,r7			; 256 rows (assets.py SKY_ROWS)
	movei	#w_blitcol,r30
	jump	t,(r30)			; (it returns to w_sky's caller)
	nop

; a wall part: rows r0 .. r1 - 1 of column V_X, part at r2 (in WSEG)
w_part:
	jr	mi,w_pt0		; (flags: cmp r1,r0 in the caller's delay slot)
	load	(r2),r3			; picture (the delay slot)
	jump	t,(r29)
	nop
w_pt0:
	addq	#4,r2
	load	(r2),r4			; log2h << 24 | xpan << 16 | width mask
	addq	#4,r2
	load	(r2),r5			; v at the eye
	addq	#4,r2
	load	(r2),r6			; yrepeat << 16 | shade
	move	r4,r7
	shrq	#24,r7			; log2h
	move	r4,r8
	shlq	#8,r8
	shrq	#24,r8			; xpan
	shlq	#16,r4
	shrq	#16,r4			; width mask
	load	(r15+V_U4),r9
	sharq	#4,r9
	add	r8,r9
	and	r4,r9			; u
	load	(r15+V_Z),r10
	sat16	r10			; Z up to 65535 (Z >= 1)
w_pt1:
	; shade level: clamp(shade + (Z >> 2) * vis >> 12, 0, 31) >> 2, 0 .. 7,
	; no branches: = sat8((Z >> 2) * vis >> 9 + shade << 3) >> 5
	move	r10,r11
	shrq	#2,r11
	load	(r15+V_VIS),r12
	imult	r12,r11
	sharq	#9,r11
	move	r6,r12
	shlq	#16,r12
	sharq	#13,r12			; shade << 3
	add	r12,r11
	sat8	r11
	shrq	#6,r11			; (lv4) level 0..3: walls keep 4 shade copies
w_pt3:
	; its column: picture + ((u << 3 | level) << log2h)
	shlq	#2,r9			; (lv4) (u << 2 | level) << log2h
	or	r11,r9
	move	r7,r12
	neg	r12
	sh	r12,r9
	add	r3,r9
	; v per row: Z * |yrepeat| / (FY * 128), 16.16
	move	r6,r11
	sharq	#16,r11
	move	r11,r12
	abs	r12
	mult	r10,r12
	shlq	#4,r12			; x 65536 / (FY * 128) = x 16 / 5
	moveq	#5,r13
	div	r13,r12
	move	r0,r4			; (while the divide runs) row - horizon
	sub	r25,r4
	move	r12,r8
	btst	#31,r11
	jr	eq,w_pt4
	nop
	neg	r8
w_pt4:
	; v at the first row: vref + vstep * (r0 - horizon)
	move	r4,r11
	move	r11,r12
	abs	r12
	move	r8,r13
	shlq	#16,r13
	shrq	#16,r13
	mult	r12,r13
	btst	#31,r11
	jr	eq,w_pt5
	nop
	neg	r13
w_pt5:
	move	r8,r12
	sharq	#16,r12
	imult	r11,r12
	shlq	#16,r12
	add	r12,r13
	add	r13,r5			; v
	; (falls into w_blitcol, which returns to w_part's caller)

; ── a column by the Blitter: rows r0 .. r1 - 1 of column V_X, from the
; picture column at r9 (2^r7 rows); v = r5 (16.16), r8 = v per row (signed).
; Split where v leaves the column (the Blitter can't wrap). (r2-r6, r10-r13)
w_blitcol:
	sub	r0,r1			; rows left
	move	r7,r11
	addq	#16,r11
	neg	r11
	moveq	#1,r10
	sh	r11,r10			; rows << 16
	move	r10,r11
	subq	#1,r11			; its mask
wb_loop:
	and	r11,r5			; v within the column
	move	r1,r6			; rows this blit: all, or until v wraps
	cmpq	#0,r8
	movei	#wb_go,r13
	jump	eq,(r13)
	nop
	jr	mi,wb_neg
	nop
	move	r10,r2			; v rising: ((rows << 16) - v + vstep - 1) / vstep
	sub	r5,r2
	add	r8,r2
	subq	#1,r2
	div	r8,r2
	move	r2,r3
	jr	t,wb_min
	nop
wb_neg:
	move	r8,r4			; v falling: v / |vstep| + 1
	neg	r4
	move	r5,r2
	div	r4,r2
	move	r2,r3
	addq	#1,r3
wb_min:
	cmp	r1,r3			; that - rows left
	jr	pl,wb_go
	nop
	move	r3,r6
wb_go:
	; (jr4, JagRacer's way) every register value first, while the last
	; blit may still run; then wait; then only stores, through r14 = the
	; Blitter's base ($F02200, indexed in longs), put back to WSEG on the way out
	move	r5,r2
	shrq	#16,r2			; A1_PIXEL: (y 0) | v int
	move	r5,r3
	shlq	#16,r3
	shrq	#16,r3			; A1_FPIXEL: v frac
	move	r8,r4
	shrq	#16,r4			; A1_STEP: (y 0) | v a row, int
	move	r8,r7
	shlq	#16,r7
	shrq	#16,r7			; A1_FSTEP
	move	r0,r12
	shlq	#16,r12
	load	(r15+V_X),r13
	or	r13,r12			; A2_PIXEL: (row << 16) | x
	movei	#A1_BASE,r14
	movei	#BLIT_GUARD,r13
wb_wait:
	load	(r14+BX_BCMD),r30
	subq	#1,r13
	jr	eq,wb_waited		; a wedged Blitter: a torn column, not a freeze
	nop
	btst	#0,r30			; bit 0 set = idle
	jr	eq,wb_wait
	nop
wb_waited:
	store	r9,(r14)		; A1_BASE
	store	r2,(r14+BX_A1PIXEL)
	store	r3,(r14+BX_A1FPIXEL)
	store	r4,(r14+BX_A1STEP)
	store	r7,(r14+BX_A1FSTEP)
	store	r12,(r14+BX_A2PIXEL)
	move	r6,r13
	shlq	#16,r13
	addq	#1,r13			; r6 rows of one pixel
	movei	#BCMD_COL,r30
	store	r13,(r14+BX_BCOUNT)
	store	r30,(r14+BX_BCMD)	; go
	; on: rows, and v by rows * vstep
	add	r6,r0
	sub	r6,r1
	move	r8,r2
	shlq	#16,r2
	shrq	#16,r2
	mult	r6,r2
	move	r8,r3
	sharq	#16,r3
	imult	r6,r3
	shlq	#16,r3
	add	r3,r2
	add	r2,r5
	movei	#wb_loop,r13
	cmpq	#0,r1
	jump	ne,(r13)
	nop
	movei	#WSEG,r14		; r14 is W's record pointer again
	jump	t,(r29)
	nop
