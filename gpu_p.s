; gpu_p.s - overlay P: the floors and ceilings. Each PLANE record's column
; ranges (W left them in the visit's plane buffer) become horizontal spans
; (Doom's MakeSpans), each drawn with its row's distance. ref.c's planes().
;
;     jas gpu_p.s --gpu --org 0xF03100 -o gpu_p.bin --map gpu_p.map
;
; Registers through a plane:
;   r14 PREC (the record)  r15 PV  r16 the next record  r17 x  r18 x2 + 1
;   r19 t1  r20 b1 (the last column's rows)  r21 t2  r22 b2 (this column's)
;   r23 the plane buffer  r24 0: ceiling, 1: floor  r25 horizon
;   r26 the screen  r27 SPANS  r28 y  r29 link  r30 jump target  r31 a limit

	.include "gpu_defs.inc"
	.include "gpu_core.inc"

SPANS		equ	$F03BE0		; per row: the column its span started (200 longs)
PREC		equ	$F03F00		; the PLANE record (15 longs)
PV		equ	$F03F40
PV_H		equ	6		; p_slope: the plane's height under the camera
PV_ROWS		equ	7		;   this column's rows
; per plane (p_pset), for p_span: slot 8 = A1_FLAGS, 9 = phrase offset
PV_HF		equ	10		; min(|H|, 32767) * FY
PV_VIS		equ	11
PV_SHD		equ	12
PV_D20		equ	13		; 20 << shift
PV_SH2		equ	14		; shift - 2
PV_NLH		equ	15		; -log2h
PV_FSH		equ	16		; 13 - log2h
PV_WM		equ	17		; wmask << (log2h + 3)
PV_HM		equ	18		; hmask
PV_BW		equ	19		; w << P_BSH
PV_BH		equ	20		; h << P_BSH
PV_H16		equ	21		; h << 16
PV_W16		equ	22		; w << 16
PV_E0		equ	23		; p_slope: e16 at or below this: Z clamped at 32767 (|H| FY 16 / 32767)
PV_FAR		equ	24		;   a ceiling column's far rows (drawn last)
PV_FRUN		equ	25		;   a floor column's far rows (drawn first)
PV_CF		equ	26		;   (ppipe) r24 (0 ceiling, 1 floor): r24 holds the next Z in ps_pix
PV_S16		equ	27		; (slopepc2) r16 and r27 kept here through a sloped plane
PV_S27		equ	28
PV_Z8		equ	29		; (slopepc2) the next piece's Z

; \1 = \1 / 160, towards zero (r1, r30)
	.macro	T160
	move	\1,r1
	abs	r1
	movei	#160,r30
	div	r30,r1
	sharq	#31,\1
	xor	\1,r1
	sub	\1,r1
	move	r1,\1
	.endm
P_LSH		equ	1		; log2h + 3
P_FSH		equ	2		; 13 - log2h (u's shift to its column offset)
P_BMIN		equ	8		; spans this long or longer go to the Blitter
P_BSH		equ	13		; ... if u, v step under (size << 16) >> (16 - P_BSH) a column

	.gpu
	.org	OVL

p_start:
	movei	#PV,r15
	movei	#CAM,r14
	load	(r14+C_HOR),r25
	load	(r14+C_FB),r26
	movei	#SPANS,r27
	movei	#PLANES,r16
	movei	#PREC,r14

p_plane:
	load	(r16),r0
	move	r0,r1
	addq	#1,r1
	movei	#p_done,r30
	jump	eq,(r30)		; $FFFFFFFF: the end
	nop
	movei	#PREC,r1
	move	r16,r2
	movei	#PLANE_LONGS,r3
p_copy:
	load	(r2),r4
	addq	#4,r2
	store	r4,(r1)
	addq	#4,r1
	subq	#1,r3
	jr	ne,p_copy
	nop
	movei	#PLANE_LONGS*4,r1
	add	r1,r16
	; what every span of this plane shares, worked out once
	load	(r14+PL_H),r0
	abs	r0
	movei	#32767,r1
	cmp	r1,r0
	jr	mi,pp_1
	nop
	move	r1,r0
pp_1:
	movei	#FY,r1
	imult	r1,r0
	store	r0,(r15+PV_HF)
	load	(r14+PL_SHADE),r0
	move	r0,r1
	shrq	#16,r1
	store	r1,(r15+PV_VIS)
	shlq	#16,r0
	sharq	#16,r0
	store	r0,(r15+PV_SHD)
	load	(r14+PL_SIZE),r5
	move	r5,r11
	shlq	#24,r11
	shrq	#24,r11			; texel shift (4 or 3)
	movei	#20,r12
	move	r11,r0
	neg	r0
	sh	r0,r12
	store	r12,(r15+PV_D20)
	subq	#2,r11
	store	r11,(r15+PV_SH2)
	move	r5,r10
	shrq	#16,r10			; log2h
	move	r10,r0
	neg	r0
	store	r0,(r15+PV_NLH)
	moveq	#14,r12			; (lv4) 14 - log2h: columns of 4 copies
	sub	r10,r12
	store	r12,(r15+PV_FSH)
	move	r5,r3
	shlq	#16,r3
	shrq	#24,r3			; log2w
	moveq	#1,r7
	move	r3,r4
	neg	r4
	sh	r4,r7
	subq	#1,r7			; wmask
	move	r10,r4
	addq	#2,r4			; (lv4) wmask << (log2h + 2)
	neg	r4
	sh	r4,r7
	store	r7,(r15+PV_WM)
	moveq	#1,r7
	move	r10,r4
	neg	r4
	sh	r4,r7
	subq	#1,r7
	store	r7,(r15+PV_HM)
	moveq	#1,r7
	move	r3,r4
	addq	#P_BSH,r4
	neg	r4
	sh	r4,r7
	store	r7,(r15+PV_BW)
	moveq	#1,r7
	move	r10,r4
	addq	#P_BSH,r4
	neg	r4
	sh	r4,r7
	store	r7,(r15+PV_BH)
	moveq	#1,r7
	move	r10,r4
	addq	#16,r4
	neg	r4
	sh	r4,r7
	store	r7,(r15+PV_H16)
	moveq	#1,r7
	move	r3,r4
	addq	#16,r4
	neg	r4
	sh	r4,r7
	store	r7,(r15+PV_W16)
	move	r10,r0			; A1: PIXEL8 | width 4h | XADDINC (lv4)
	addq	#2,r0
	shlq	#11,r0
	movei	#$30018,r1
	or	r1,r0
	store	r0,(r15+8)
	load	(r14),r23
	move	r23,r24
	shlq	#30,r24
	shrq	#31,r24			; 0 ceiling, 1 floor
	shrq	#2,r23
	shlq	#2,r23			; the plane buffer
	load	(r14+PL_X12),r17
	move	r17,r18
	shrq	#16,r17			; x1
	shlq	#16,r18
	shrq	#16,r18
	addq	#1,r18			; x2 + 1
	load	(r14),r0
	btst	#0,r0			; sloped: column by column
	movei	#p_slope,r30
	jump	ne,(r30)
	nop
	moveq	#0,r19
	moveq	#0,r20

; ── column x: this column's rows against the last's ──
p_col:
	moveq	#0,r21
	moveq	#0,r22
	movei	#p_c2,r30
	cmp	r17,r18			; x2 + 1 - x
	jump	eq,(r30)		; past the end: empty
	nop
	move	r17,r0
	shlq	#3,r0
	add	r23,r0
	load	(r0),r1			; ctop cbot ftop fbot
	cmpq	#0,r24
	jr	eq,p_c1
	nop
	shlq	#16,r1
p_c1:
	move	r1,r21
	shrq	#24,r21			; top
	move	r1,r22
	shlq	#8,r22
	shrq	#24,r22			; bottom
	cmp	r22,r21
	jr	mi,p_c2
	nop
	moveq	#0,r21			; empty
	moveq	#0,r22
p_c2:
	; rows [t1, min(b1, t2)) end here
	move	r20,r31
	cmp	r21,r31
	jr	mi,p_c3
	nop
	move	r21,r31
p_c3:
	move	r19,r28
	movei	#p_e1,r30
p_e1:
	movei	#p_e1d,r13
	cmp	r31,r28
	jump	pl,(r13)
	nop
	move	r28,r0
	movei	#p_e1r,r29
	movei	#p_end,r12
	jump	t,(r12)
	nop
p_e1r:
	addq	#1,r28
	jump	t,(r30)
	nop
p_e1d:
	; rows [max(b2, t1), b1) end here
	move	r22,r28
	cmp	r19,r28
	jr	pl,p_c4
	nop
	move	r19,r28
p_c4:
	movei	#p_e2,r30
p_e2:
	movei	#p_e2d,r13
	cmp	r20,r28
	jump	pl,(r13)
	nop
	move	r28,r0
	movei	#p_e2r,r29
	movei	#p_end,r12
	jump	t,(r12)
	nop
p_e2r:
	addq	#1,r28
	jump	t,(r30)
	nop
p_e2d:
	; rows [t2, min(b2, t1)) start here
	move	r22,r31
	cmp	r19,r31
	jr	mi,p_c5
	nop
	move	r19,r31
p_c5:
	move	r21,r28
p_s1:
	cmp	r31,r28
	jr	pl,p_s1d
	nop
	move	r28,r0
	shlq	#2,r0
	add	r27,r0
	store	r17,(r0)
	addq	#1,r28
	jr	t,p_s1
	nop
p_s1d:
	; rows [max(b1, t2), b2) start here
	move	r20,r28
	cmp	r21,r28
	jr	pl,p_c6
	nop
	move	r21,r28
p_c6:
p_s2:
	cmp	r22,r28
	jr	pl,p_s2d
	nop
	move	r28,r0
	shlq	#2,r0
	add	r27,r0
	store	r17,(r0)
	addq	#1,r28
	jr	t,p_s2
	nop
p_s2d:
	move	r21,r19
	move	r22,r20
	addq	#1,r17
	cmp	r17,r18			; x2 + 1 - x
	movei	#p_col,r30
	jump	pl,(r30)
	nop
	movei	#p_plane,r30
	jump	t,(r30)
	nop

p_done:
	; the last span's blit done before S draws on the screen
	movei	#B_CMD,r0
	movei	#BLIT_GUARD,r1
p_dw:
	load	(r0),r2
	subq	#1,r1
	jr	eq,p_dwd
	nop
	btst	#0,r2
	jr	eq,p_dw
	nop
p_dwd:
	movei	#next_phase,r30
	jump	t,(r30)
	nop

; ═══════════════ a sloped plane: column by column (ref.c slope_col) ═══════════════
; Down a column 1/Z of a plane is linear in the row: with t = 2x + 1 - 160,
;   e16 = +-((y - hor) * 16 - hz16), hz16 = ((HEI * Kn) >> 14) * 5 >> 3 (x FY / 256),
;   Z = |H| * FY * 16 / e16 (e16 <= 0, or past 32767: 32767),
;   u = U0 + (Z * Ku) >> (shift - 2), Ku = FU + RU * t / 160 (v likewise).
; Pixel loop: r0 Z  r1 r20 scratch  r2 hmask  r3 13 - log2h  r4 wmask << (log2h + 3)
;   r5 vis  r6 shade << 3  r7 shift - 2  r8 -log2h  r9 e16's step  r10 the screen
;   r11 picture  r12 U0  r13 V0  r19 rows left  r21 e16  r22 |H| * FY * 16
;   r28 Ku  r29 160  r30 the loop  r31 Kv
p_slope:
	store	r24,(r15+PV_CF)
	store	r16,(r15+PV_S16)	; (slopepc2) the pieces use r16, r27
	store	r27,(r15+PV_S27)
	load	(r14+PL_H),r0
	move	r0,r0
	store	r0,(r15+PV_H)
	abs	r0
	movei	#699000,r1
	cmp	r1,r0
	jr	mi,ps_a1
	nop
	move	r1,r0
ps_a1:
	move	r0,r22
	shlq	#11,r22
	shlq	#9,r0
	add	r0,r22			; |H| * 2560 (FY * 16)
	move	r22,r0
	movei	#32767,r1
	div	r1,r0
	or	r0,r0
	store	r0,(r15+PV_E0)
	load	(r14+PL_SHADE),r6
	move	r6,r5
	shrq	#16,r5			; vis
	shlq	#16,r6
	sharq	#16,r6
	shlq	#3,r6			; shade << 3 (sat8 below)
	load	(r14+PL_SIZE),r0
	move	r0,r7
	shlq	#24,r7
	shrq	#24,r7
	subq	#2,r7			; shift - 2
	move	r0,r8
	shrq	#16,r8			; log2h
	moveq	#14,r3			; (lv4)
	sub	r8,r3			; 14 - log2h
	moveq	#1,r2
	move	r8,r1
	neg	r1
	sh	r1,r2
	subq	#1,r2			; hmask
	move	r0,r1
	shlq	#16,r1
	shrq	#24,r1			; log2w
	moveq	#1,r4
	neg	r1
	sh	r1,r4
	subq	#1,r4			; wmask
	move	r8,r1
	addq	#2,r1			; (lv4)
	neg	r1
	sh	r1,r4			; << (log2h + 3)
	neg	r8			; -log2h
	load	(r14+PL_ADDR),r11
	load	(r14+PL_U0),r12
	load	(r14+PL_V0),r13
	movei	#160,r29

ps_col:
	movei	#ps_done,r30
	cmp	r17,r18			; x2 + 1 - x
	jump	eq,(r30)
	nop
	move	r17,r0
	shlq	#3,r0
	add	r23,r0
	load	(r0),r1			; ctop cbot ftop fbot
	load	(r15+PV_CF),r24
	cmpq	#0,r24
	jr	eq,ps_c1
	nop
	shlq	#16,r1
ps_c1:
	move	r1,r19
	shrq	#24,r19			; top
	shlq	#8,r1
	shrq	#24,r1			; bottom
	movei	#ps_cnext,r30
	sub	r19,r1			; rows
	jump	mi,(r30)
	nop
	jump	eq,(r30)
	nop
	store	r1,(r15+PV_ROWS)
	move	r17,r20
	shlq	#1,r20
	addq	#1,r20
	movei	#160,r0
	sub	r0,r20			; t
	load	(r14+PL_NR),r0		; Kn = NF + NR * t / 160
	imult	r20,r0
	T160	r0
	load	(r14+PL_NF),r1
	add	r1,r0
	load	(r14+PL_HEI),r1		; hz16
	imult	r0,r1
	sharq	#14,r1
	move	r1,r0
	shlq	#2,r1
	add	r0,r1
	sharq	#3,r1			; x 5 >> 3 (FY / 256)
	move	r19,r0			; e16 at the top row
	sub	r25,r0
	shlq	#4,r0
	sub	r1,r0
	load	(r15+PV_H),r1
	moveq	#16,r9
	cmpq	#0,r1
	jr	pl,ps_c2
	nop
	neg	r0			; a ceiling: above the eye
	neg	r9
	jr	t,ps_c3
	nop
ps_c2:
	jr	ne,ps_c3
	nop
	moveq	#0,r0			; at eye level: all far
	moveq	#0,r9
ps_c3:
	move	r0,r21
	load	(r14+PL_RU),r0		; Ku
	imult	r20,r0
	T160	r0
	load	(r14+PL_FU),r1
	add	r1,r0
	move	r0,r28
	load	(r14+PL_RV),r0		; Kv
	imult	r20,r0
	T160	r0
	load	(r14+PL_FV),r1
	add	r1,r0
	move	r0,r31
	move	r19,r10			; the screen: + top * 160 + x
	shlq	#5,r10
	move	r19,r0
	shlq	#7,r0
	add	r0,r10
	add	r26,r10
	add	r17,r10
	load	(r15+PV_ROWS),r19
	; Z = |H| FY 16 / e16 is clamped at 32767 exactly where e16 <= E0 (or
	; e16 < 1). e16 is linear down the column, so those rows are a run at one
	; end, all one texel: a floor's come first (e16 rising), a ceiling's last.
	moveq	#0,r0
	store	r0,(r15+PV_FAR)
	load	(r15+PV_E0),r0
	movei	#ps_fall,r30
	cmpq	#0,r9
	jump	eq,(r30)		; at eye level: all far
	nop
	movei	#ps_fceil,r30
	jump	mi,(r30)
	nop
	movei	#ps_main,r30
	move	r0,r20			; a floor: rows while e16 <= E0
	sub	r21,r20
	jump	mi,(r30)		; none
	nop
	shrq	#4,r20
	addq	#1,r20			; (E0 - e16) / 16 + 1
	cmp	r19,r20
	jr	mi,ps_ffar
	nop
ps_fall:
	move	r19,r20
ps_ffar:
	sub	r20,r19			; the rest
	store	r20,(r15+PV_FRUN)
	move	r20,r0
	shlq	#4,r0
	add	r0,r21			; e16 past them
	movei	#32767,r0
	move	r0,r1			; level: clamp(shade + (Z >> 2) * vis >> 16, 0, 31) >> 2
	shrq	#2,r1			;  = sat8((Z >> 2) * vis >> 13 + shade << 3) >> 5
	imult	r5,r1
	sharq	#13,r1
	add	r6,r1
	sat8	r1
	shrq	#6,r1			; (lv4) level 0..3
	sh	r8,r1
	add	r11,r1			; picture + level << log2h
	move	r0,r20			; u's column
	imult	r28,r20
	sha	r7,r20
	add	r12,r20
	sh	r3,r20
	and	r4,r20
	add	r20,r1
	move	r0,r20			; v's row
	imult	r31,r20
	sha	r7,r20
	add	r13,r20
	shrq	#16,r20
	and	r2,r20
	add	r20,r1
	loadb	(r1),r1
	load	(r15+PV_FRUN),r20
ps_ff:
	subq	#1,r20
	storeb	r1,(r10)
	jr	ne,ps_ff
	add	r29,r10
	movei	#ps_main,r30
	jump	t,(r30)
	nop
ps_fceil:
	move	r21,r20			; a ceiling: e16 falls; rows while e16 > E0
	sub	r0,r20
	addq	#15,r20
	sharq	#4,r20			; ceil((e16 - E0) / 16)
	movei	#ps_fall,r30
	cmpq	#1,r20
	jump	mi,(r30)		; none: all far
	nop
	cmp	r19,r20
	jr	mi,ps_cn
	nop
	move	r19,r20
ps_cn:
	move	r19,r0
	sub	r20,r0
	store	r0,(r15+PV_FAR)		; the far rows after them
	move	r20,r19
ps_main:
	movei	#ps_tail,r30
	cmpq	#0,r19
	jump	eq,(r30)
	nop
	; (slopepc2) while more than 8 rows are left, 8-row pieces: Z at the
	; piece's first row and 8 rows on (both in the run: Z < 32767), u and v
	; at both, then stepped (u8 - u0) >> 3 a row, the level the first row's;
	; the last 8 rows or fewer exactly, a divide each (ref.c slope_col)
	move	r22,r24
	div	r21,r24			; Z at the run's first row
ps_piece:
	moveq	#8,r0
	movei	#ps_exact,r30
	cmp	r0,r19			; rows - 8
	jump	mi,(r30)
	nop
	jump	eq,(r30)
	nop
	move	r9,r0
	shlq	#3,r0
	add	r0,r21			; e16 8 rows on
	move	r22,r1
	div	r21,r1			; Z8
	load	(r14+PL_U0),r12
	load	(r14+PL_V0),r13
	move	r24,r16			; u0 = U0 + (Z0 Ku) >> (shift - 2)
	imult	r28,r16
	sha	r7,r16
	add	r12,r16
	move	r24,r0			; v0
	imult	r31,r0
	sha	r7,r0
	add	r13,r0
	move	r24,r20			; the piece's level, from Z0
	shrq	#2,r20
	imult	r5,r20
	sharq	#13,r20
	add	r6,r20
	sat8	r20
	shrq	#6,r20			; (lv4) level 0..3
	sh	r8,r20
	add	r11,r20			; picture + level << log2h
	move	r0,r24			; v
	store	r1,(r15+PV_Z8)
	move	r1,r27			; du = (u8 - u0) >> 3
	imult	r28,r27
	sha	r7,r27
	add	r12,r27
	sub	r16,r27
	sharq	#3,r27
	move	r1,r0			; dv = (v8 - v0) >> 3
	imult	r31,r0
	sha	r7,r0
	add	r13,r0
	sub	r24,r0
	sharq	#3,r0
	move	r0,r13			; dv
	move	r20,r12			; the base
	moveq	#8,r20
	movei	#ps_p8,r30
ps_p8:
	move	r16,r0			; u's column
	sh	r3,r0
	and	r4,r0
	move	r24,r1			; v's row
	shrq	#16,r1
	and	r2,r1
	add	r1,r0
	add	r12,r0
	loadb	(r0),r0
	add	r27,r16
	add	r13,r24
	subq	#1,r20
	storeb	r0,(r10)
	jump	ne,(r30)
	add	r29,r10
	load	(r15+PV_Z8),r24		; the next piece's Z0
	subq	#8,r19
	movei	#ps_piece,r30
	jump	t,(r30)
	nop
ps_exact:
	load	(r14+PL_U0),r12		; (the pieces used r12, r13)
	load	(r14+PL_V0),r13
	; (ppipe) the divide runs a pixel ahead: the next Z is worked out (r24)
	; while this pixel's texel is found; the last pixel starts none (past the
	; end, e16 may be 0)
	move	r22,r24
	div	r21,r24			; the first Z (< 32767 here)
	add	r9,r21
	movei	#ps_last,r30
	subq	#1,r19			; the pixels before the last
	jump	eq,(r30)
	nop
	movei	#ps_pix,r30
ps_pix:
	move	r24,r0			; Z (waits for its divide)
	move	r22,r24
	div	r21,r24			; the next pixel's
	add	r9,r21
	move	r0,r1			; level: clamp(shade + (Z >> 2) * vis >> 16, 0, 31) >> 2
	shrq	#2,r1			;  = sat8((Z >> 2) * vis >> 13 + shade << 3) >> 5
	imult	r5,r1
	sharq	#13,r1
	add	r6,r1
	sat8	r1
	shrq	#6,r1			; (lv4) level 0..3
	sh	r8,r1
	add	r11,r1			; picture + level << log2h
	move	r0,r20			; u's column
	imult	r28,r20
	sha	r7,r20
	add	r12,r20
	sh	r3,r20
	and	r4,r20
	add	r20,r1
	move	r0,r20			; v's row
	imult	r31,r20
	sha	r7,r20
	add	r13,r20
	shrq	#16,r20
	and	r2,r20
	add	r20,r1
	loadb	(r1),r1
	subq	#1,r19
	storeb	r1,(r10)
	jump	ne,(r30)
	add	r29,r10
ps_last:
	move	r24,r0
	move	r0,r1			; level: clamp(shade + (Z >> 2) * vis >> 16, 0, 31) >> 2
	shrq	#2,r1			;  = sat8((Z >> 2) * vis >> 13 + shade << 3) >> 5
	imult	r5,r1
	sharq	#13,r1
	add	r6,r1
	sat8	r1
	shrq	#6,r1			; (lv4) level 0..3
	sh	r8,r1
	add	r11,r1			; picture + level << log2h
	move	r0,r20			; u's column
	imult	r28,r20
	sha	r7,r20
	add	r12,r20
	sh	r3,r20
	and	r4,r20
	add	r20,r1
	move	r0,r20			; v's row
	imult	r31,r20
	sha	r7,r20
	add	r13,r20
	shrq	#16,r20
	and	r2,r20
	add	r20,r1
	loadb	(r1),r1
	storeb	r1,(r10)
	add	r29,r10
ps_tail:
	load	(r15+PV_FAR),r20
	movei	#ps_cnext,r30
	cmpq	#0,r20
	jump	eq,(r30)
	nop
	movei	#32767,r0
	move	r0,r1			; level: clamp(shade + (Z >> 2) * vis >> 16, 0, 31) >> 2
	shrq	#2,r1			;  = sat8((Z >> 2) * vis >> 13 + shade << 3) >> 5
	imult	r5,r1
	sharq	#13,r1
	add	r6,r1
	sat8	r1
	shrq	#6,r1			; (lv4) level 0..3
	sh	r8,r1
	add	r11,r1			; picture + level << log2h
	move	r0,r20			; u's column
	imult	r28,r20
	sha	r7,r20
	add	r12,r20
	sh	r3,r20
	and	r4,r20
	add	r20,r1
	move	r0,r20			; v's row
	imult	r31,r20
	sha	r7,r20
	add	r13,r20
	shrq	#16,r20
	and	r2,r20
	add	r20,r1
	loadb	(r1),r1
	load	(r15+PV_FAR),r20
ps_tl:
	subq	#1,r20
	storeb	r1,(r10)
	jr	ne,ps_tl
	add	r29,r10

ps_cnext:
	addq	#1,r17
	movei	#ps_col,r30
	jump	t,(r30)
	nop
ps_done:
	load	(r15+PV_S16),r16	; (slopepc2) back
	load	(r15+PV_S27),r27
	movei	#p_plane,r30
	jump	t,(r30)
	nop

; row r0's span ends at column x - 1: from SPANS[r0]
p_end:
	move	r0,r1
	shlq	#2,r1
	add	r27,r1
	load	(r1),r1			; xl
	move	r17,r2
	subq	#1,r2			; xr

; ── one span: row r0, columns r1 .. r2 (r0-r12) ──
p_span:
	store	r29,(r15+5)
	move	r0,r3
	sub	r25,r3			; dy
	movei	#32767,r4		; dist (at the horizon: far)
	movei	#p_sp2,r12
	cmpq	#0,r3
	jump	eq,(r12)
	nop
	abs	r3
	load	(r15+PV_HF),r5		; min(|H|, 32767) * FY
	div	r3,r5
	or	r5,r5
	move	r5,r4
	movei	#32767,r6
	cmp	r6,r4
	jr	mi,p_sp2
	nop
	move	r6,r4
p_sp2:
	; r4 = dist. Shade level from it.
	move	r4,r6
	shrq	#2,r6
	load	(r15+PV_VIS),r7
	imult	r7,r6
	sharq	#16,r6
	load	(r15+PV_SHD),r5
	add	r5,r6
	jr	pl,p_sp3
	nop
	moveq	#0,r6
p_sp3:
	moveq	#31,r5
	cmp	r5,r6
	jr	mi,p_sp4
	nop
	move	r5,r6
p_sp4:
	shrq	#3,r6			; level (lv4: 0..3)
	store	r6,(r15+3)
	; per column steps: du = dist * right.U / (20 << shift)
	load	(r15+PV_D20),r12
	load	(r14+PL_RU),r6
	imult	r4,r6
	move	r6,r7
	abs	r7
	div	r12,r7
	or	r7,r7
	move	r7,r8			; |du|
	btst	#31,r6
	jr	eq,p_sp5
	nop
	neg	r8
p_sp5:
	load	(r14+PL_RV),r6
	imult	r4,r6
	move	r6,r7
	abs	r7
	div	r12,r7
	or	r7,r7
	move	r7,r9			; |dv|
	btst	#31,r6
	jr	eq,p_sp6
	nop
	neg	r9
p_sp6:
	; u at column r1's centre: U0 + dist * forward.U >> (shift - 2)
	;                          + du / 2 + du * (r1 - 80) (mod 2^32)
	move	r1,r13
	movei	#80,r5
	sub	r5,r13			; k = r1 - 80
	load	(r15+PV_SH2),r11
	load	(r14+PL_FU),r6
	imult	r4,r6
	sha	r11,r6
	load	(r14+PL_U0),r7
	add	r7,r6
	move	r8,r7
	sharq	#1,r7
	add	r7,r6
	move	r13,r5
	abs	r5
	move	r8,r7
	shlq	#16,r7
	shrq	#16,r7
	mult	r5,r7			; du's low half * |k|
	btst	#31,r13
	jr	eq,p_m1
	nop
	neg	r7
p_m1:
	move	r8,r5
	sharq	#16,r5
	imult	r13,r5
	shlq	#16,r5
	add	r5,r7
	add	r7,r6
	store	r6,(r15+4)		; u
	load	(r14+PL_FV),r6
	imult	r4,r6
	sha	r11,r6
	load	(r14+PL_V0),r7
	add	r7,r6
	move	r9,r7
	sharq	#1,r7
	add	r7,r6
	move	r13,r5
	abs	r5
	move	r9,r7
	shlq	#16,r7
	shrq	#16,r7
	mult	r5,r7
	btst	#31,r13
	jr	eq,p_m2
	nop
	neg	r7
p_m2:
	move	r9,r5
	sharq	#16,r5
	imult	r13,r5
	shlq	#16,r5
	add	r5,r7
	add	r7,r6			; v
	; the picture at this level: + level << log2h
	load	(r14+PL_ADDR),r11
	load	(r15+3),r12
	load	(r15+PV_NLH),r10	; -log2h
	sh	r10,r12
	add	r12,r11			; base
	load	(r15+PV_FSH),r12	; 13 - log2h
	load	(r15+PV_WM),r7		; wmask << (log2h + 3)
	load	(r15+PV_HM),r3		; hmask
	; the Blitter draws spans of 8+ columns whose u and v each step less than
	; an eighth of the picture a column (few wraps); the GPU the rest. The
	; same texels either way (p_blit), so ref.c needn't know.
	move	r2,r4
	sub	r1,r4			; columns - 1
	movei	#p_gpu,r13
	cmpq	#P_BMIN-1,r4
	jump	mi,(r13)
	nop
	load	(r15+PV_BW),r29		; w << P_BSH
	move	r8,r4
	abs	r4
	cmp	r29,r4
	jump	pl,(r13)
	nop
	load	(r15+PV_BH),r29		; h << P_BSH
	move	r9,r4
	abs	r4
	cmp	r29,r4
	jump	pl,(r13)
	nop
	movei	#p_blit,r13
	jump	t,(r13)
	nop
p_gpu:
	; where: screen + row * 160 + x
	move	r0,r10
	shlq	#5,r10
	shlq	#7,r0
	add	r0,r10
	add	r26,r10
	add	r1,r10
	sub	r1,r2
	addq	#1,r2			; columns
	load	(r15+4),r5		; u
	movei	#p_pix,r13
p_pix:
	move	r5,r0
	sh	r12,r0
	and	r7,r0
	move	r6,r1
	shrq	#16,r1
	and	r3,r1
	add	r1,r0
	add	r11,r0
	loadb	(r0),r1
	add	r8,r5
	add	r9,r6
	subq	#1,r2
	storeb	r1,(r10)
	jump	ne,(r13)
	addq	#1,r10
	load	(r15+5),r29
	jump	t,(r29)
	nop

; ── a span by the Blitter (Jaguar Doom's r_phase7): A1 walks the picture
; by A1_INC/A1_FINC a pixel (XADDINC), A2 the screen row. The picture is
; column-major, 8h bytes a column, so A1 is an 8h-wide window: y = u's
; column, x = the level's rows + v's row. The Blitter can't wrap, so a span
; is cut where u or v leaves the picture (as W's columns are for v).
; In: r0 row  r1 xl  r2 xr  r5 PL_SIZE  r6 v  r8 du  r9 dv  r10 -log2h
;     r11 picture + level << log2h  (r15+4) u
; Loop: r3 h << 16  r5 u  r6 v  r7 w << 16  r10 A2 (row << 16 | x)
;       r11 A1's base  r12 this blit  r13 columns left  r0-r2 r4 scratch
p_blit:
	sub	r1,r2
	addq	#1,r2
	move	r2,r13			; columns
	move	r0,r12
	shlq	#16,r12
	or	r1,r12			; A2: (row << 16) | x
	load	(r15+PV_H16),r3		; h << 16 (A1_FLAGS: p_plane's (r15+8))
	load	(r15+PV_W16),r7		; w << 16
	moveq	#7,r0			; the picture below a phrase: into A1's x
	and	r11,r0
	store	r0,(r15+9)
	sub	r0,r11
	move	r12,r10
	load	(r15+4),r5		; u
pb_loop:
	move	r7,r0
	subq	#1,r0
	and	r0,r5			; u within the picture
	move	r3,r0
	subq	#1,r0
	and	r0,r6			; v within its column
	move	r13,r12			; this blit: all that's left, or until u or v wraps
	movei	#pb_v,r4
	cmpq	#0,r8
	jump	eq,(r4)
	nop
	jr	mi,pb_un
	nop
	move	r7,r2			; u rising: ((w << 16) - u + du - 1) / du
	sub	r5,r2
	add	r8,r2
	subq	#1,r2
	div	r8,r2
	move	r2,r1
	jr	t,pb_um
	nop
pb_un:
	move	r8,r4			; u falling: u / |du| + 1
	neg	r4
	move	r5,r2
	div	r4,r2
	move	r2,r1
	addq	#1,r1
pb_um:
	cmp	r12,r1
	jr	pl,pb_v
	nop
	move	r1,r12
pb_v:
	movei	#pb_go,r4
	cmpq	#0,r9
	jump	eq,(r4)
	nop
	jr	mi,pb_vn
	nop
	move	r3,r2			; v likewise
	sub	r6,r2
	add	r9,r2
	subq	#1,r2
	div	r9,r2
	move	r2,r1
	jr	t,pb_vm
	nop
pb_vn:
	move	r9,r4
	neg	r4
	move	r6,r2
	div	r4,r2
	move	r2,r1
	addq	#1,r1
pb_vm:
	cmp	r12,r1
	jr	pl,pb_go
	nop
	move	r1,r12
pb_go:
	movei	#B_CMD,r4
	movei	#BLIT_GUARD,r2
pb_wait:
	load	(r4),r0
	subq	#1,r2
	jr	eq,pb_waited		; a wedged Blitter: a torn span, not a freeze
	nop
	btst	#0,r0			; bit 0 set = idle
	jr	eq,pb_wait
	nop
pb_waited:
	movei	#A1_BASE,r4
	store	r11,(r4)
	movei	#A1_FLAGS,r4
	load	(r15+8),r0
	store	r0,(r4)
	movei	#A2_BASE,r4
	store	r26,(r4)
	movei	#A2_FLAGS,r4
	movei	#A2F_SPAN,r0
	store	r0,(r4)
	movei	#A1_PIXEL,r4		; (u's column << 16) | x + v's row
	move	r5,r0
	shrq	#16,r0
	shlq	#16,r0
	move	r6,r1
	shrq	#16,r1
	load	(r15+9),r2
	add	r2,r1
	or	r1,r0
	store	r0,(r4)
	movei	#A1_FPIXEL,r4		; (u frac << 16) | v frac
	move	r5,r0
	shlq	#16,r0
	move	r6,r1
	shlq	#16,r1
	shrq	#16,r1
	or	r1,r0
	store	r0,(r4)
	movei	#A1_INC,r4		; (du int << 16) | dv int
	move	r8,r0
	shrq	#16,r0
	shlq	#16,r0
	move	r9,r1
	shrq	#16,r1
	or	r1,r0
	store	r0,(r4)
	movei	#A1_FINC,r4		; (du frac << 16) | dv frac
	move	r8,r0
	shlq	#16,r0
	move	r9,r1
	shlq	#16,r1
	shrq	#16,r1
	or	r1,r0
	store	r0,(r4)
	movei	#A2_PIXEL,r4
	store	r10,(r4)
	movei	#B_COUNT,r4
	move	r12,r0
	bset	#16,r0
	store	r0,(r4)			; one row of r12 pixels
	movei	#B_CMD,r4
	movei	#BCMD_SPAN,r0
	store	r0,(r4)			; go
	; on: x, and u, v by r12 steps
	add	r12,r10
	sub	r12,r13
	move	r8,r2
	shlq	#16,r2
	shrq	#16,r2
	mult	r12,r2
	move	r8,r0
	sharq	#16,r0
	imult	r12,r0
	shlq	#16,r0
	add	r0,r2
	add	r2,r5
	move	r9,r2
	shlq	#16,r2
	shrq	#16,r2
	mult	r12,r2
	move	r9,r0
	sharq	#16,r0
	imult	r12,r0
	shlq	#16,r0
	add	r0,r2
	add	r2,r6
	movei	#pb_loop,r0
	cmpq	#0,r13
	jump	ne,(r0)
	nop
	load	(r15+5),r29
	jump	t,(r29)
	nop
