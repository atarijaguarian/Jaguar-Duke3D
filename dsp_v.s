; dsp_v.s - (jsplit) MADE BY mkdspv.py FROM gpu_v.s: do not edit.
; Overlay V run by Jerry's DSP a frame ahead (dsp.s jumps to v_start, the
; first instruction, at $F1B700; it ends at V_BACK).

	.include "gpu_defs.inc"

JV_PAD		equ	$1BC800		; V's spacing stores (SPANST on the GPU)
JV_CAM		equ	$1BC900		; the next frame's camera (duke.c)
JV_VNV		equ	$1BCA0C		; the visit count (duke.c copies it to VNV)
V_BACK		equ	$F1B060		; dsp.s: the done flag, then idle

	.dsp
	.org	$F1B700

; gpu_v.s - overlay V: which wall each screen column sees. ref.c's
; visibility(), step by step.
;
;     jas gpu_v.s --gpu --org 0xF03100 -o gpu_v.bin --map gpu_v.map
;
; Per column, in GPU RAM:
;   VOPEN = the sector the column now looks into and the depth of the portal
;           it looks through: (Z << 12) | sector ($FFF: closed)
;   VBEST = this visit's nearest wall there: (Z << 12) | wall
;           ($7FFFFFFF: none yet, $FFFFFFFF: not this visit's column)
; Visits (a sector and a window of columns) go breadth first from the
; camera's sector. A visit works on the columns open into its sector; each
; column goes to its nearest wall past the portal. Runs of columns one wall
; owns go to RUNS (T makes the SEG records from them); a portal's run opens
; its columns into the next sector and queues a visit for exactly them.
;
; Registers kept all through:
;   r15 VV   r24 camera x  r25 y  r26 cos  r27 sin
;   r28 VOPEN  r31 VBEST   r29 link   r30 jump target
; The wall loop: r19 its address; the column loop r17 x, r18 its last,
; r19 tn, r20 td, r21 tn's step, r22 td's step, r23 the wall's number.

VOPEN		equ	$F1C000
VBEST		equ	$F1C400
VV		equ	$F1C700		; 32 longs
NOT_MINE	equ	$FFFFFFFF
NO_WALL		equ	$7FFFFFFF
CLOSED		equ	$7FFFFFFF	; (Z $7FFFF, sector $FFF)

; VV slots (longs)
U_K		equ	0		; the visit being walked
U_NV		equ	1		; visits queued
U_RUNP		equ	2		; the RUNS write pointer
U_SECT		equ	3
U_VX1		equ	4		; its window
U_VX2		equ	5
U_W		equ	6		; the wall
U_WEND		equ	7
U_NSECT		equ	8		; sectors in the map
U_X1		equ	9
U_Z1		equ	10
U_XA		equ	11
U_ZA		equ	12
U_XB		equ	13
U_ZB		equ	14
U_C1		equ	15
U_C2		equ	16
U_SHST		equ	17		; the sector's cshade fshade cstat fstat
U_ZAS		equ	18
U_DZ		equ	19
U_S		equ	20
U_X		equ	21		; the run scan's column
U_CE		equ	22		; (wcache) the wall's cache entry
U_FRAME		equ	23		; (wcache) this frame's number, the entries' stamp
WCACHE		equ	$070000		; (wcache) per wall, 32 bytes: frame, c1 << 16 | c2 (not
					; clipped to a window; culled: $7FFFFFFF), xas << 16 | zas,
					; dxs << 16 | dz, shift, fa << 16 | fb (T reads them
					; too). The 68000 fills it with -1

v_start:
	movei	#VV,r15
	movei	#JV_CAM,r14
	load	(r14),r24
	load	(r14+C_Y),r25
	load	(r14+C_COS),r26
	load	(r14+C_SIN),r27
	load	(r14+C_NSECT),r0
	move	r0,r0
	store	r0,(r15+U_NSECT)
	load	(r14+C_FRAME),r0
	move	r0,r0
	store	r0,(r15+U_FRAME)
	move	r0,r0
	load	(r14+C_SECT),r1
	movei	#VOPEN,r28
	movei	#VBEST,r31
	; every column looks into the camera's sector, from depth 0
	move	r28,r2
	movei	#COLS,r3
v_init:
	store	r1,(r2)
	subq	#1,r3
	jr	ne,v_init
	addq	#4,r2
	movei	#VQUEUE,r2
	store	r1,(r2)
	movei	#COLS-1,r3
	addq	#4,r2
	store	r3,(r2)
	moveq	#1,r0
	store	r0,(r15+U_NV)
	moveq	#0,r0
	store	r0,(r15)		; U_K
	movei	#RUNS,r0
	store	r0,(r15+U_RUNP)

; ════════════════════════════ the visits ═══════════════════════════════
v_visit:
	; a few DRAM stores elsewhere first: its queue entry may be the last
	; thing stored (silicon can return the old value of a word just stored)
	movei	#JV_PAD,r0
	moveq	#8,r1
v_pad:
	store	r1,(r0)
	subq	#1,r1
	jr	ne,v_pad
	addq	#4,r0
	load	(r15),r10		; k
	load	(r15+U_NV),r0
	cmp	r0,r10
	movei	#v_finish,r30
	jump	pl,(r30)
	nop
	move	r10,r11
	shlq	#3,r11
	movei	#VQUEUE,r0
	add	r0,r11
	load	(r11),r12		; sector
	addq	#4,r11
	load	(r11),r13		; x1 << 16 | x2
	; check the entry (a stale word could ask for any window)
	movei	#v_vnext,r30
	load	(r15+U_NSECT),r1
	cmp	r1,r12
	jump	pl,(r30)
	nop
	move	r13,r1
	shrq	#16,r1			; x1
	move	r13,r2
	shlq	#16,r2
	shrq	#16,r2			; x2
	movei	#COLS-1,r3
	cmp	r2,r3
	jump	mi,(r30)
	nop
	cmp	r1,r2
	jump	mi,(r30)
	nop
	store	r12,(r15+U_SECT)
	store	r1,(r15+U_VX1)
	store	r2,(r15+U_VX2)
	; the visit into RUNS: $80000000 | sector, window, its number
	load	(r15+U_RUNP),r3
	movei	#$80000000,r4
	or	r12,r4
	store	r4,(r3)
	addq	#4,r3
	store	r13,(r3)
	addq	#4,r3
	store	r10,(r3)
	addq	#4,r3
	store	r3,(r15+U_RUNP)
	; its columns: the ones open into it
	move	r1,r4
	shlq	#2,r4
	move	r4,r5
	add	r28,r4			; &VOPEN[x1]
	add	r31,r5			; &VBEST[x1]
	sub	r1,r2
	addq	#1,r2			; columns
	movei	#$FFF,r6
	movei	#NO_WALL,r7
	movei	#NOT_MINE,r8
v_vc:
	load	(r4),r9
	and	r6,r9
	cmp	r12,r9
	jr	eq,v_vc1
	move	r7,r3			; (the delay slot: mine)
	move	r8,r3
v_vc1:
	store	r3,(r5)
	addq	#4,r4
	subq	#1,r2
	jr	ne,v_vc
	addq	#4,r5
	; its walls
	move	r12,r0
	shlq	#7,r0
	movei	#SECT,r1
	add	r1,r0
	move	r0,r14
	load	(r14),r1		; wallptr << 16 | wallnum
	move	r1,r2
	sharq	#16,r1
	shlq	#16,r2
	shrq	#16,r2
	add	r1,r2
	store	r1,(r15+U_W)
	store	r2,(r15+U_WEND)
	load	(r14+4),r0
	move	r0,r0
	store	r0,(r15+U_SHST)

; ═════════════════════════════ its walls ═══════════════════════════════
v_wall:
	load	(r15+U_W),r10
	load	(r15+U_WEND),r0
	cmp	r0,r10
	movei	#v_runs,r30
	jump	pl,(r30)
	nop
	move	r10,r19
	shlq	#5,r19
	movei	#WALL,r0
	add	r0,r19			; the wall's address
	; (wcache) what follows up to v_common depends on the wall and the camera
	; only: worked out once a frame, at the wall's first visit. (Read at a
	; later visit: v_pad's stores come between, so never a word just stored)
	movei	#WCACHE,r12
	move	r10,r0
	shlq	#5,r0
	add	r0,r12			; its entry
	store	r12,(r15+U_CE)
	load	(r12),r0		; the frame it is for
	load	(r15+U_FRAME),r1
	movei	#v_hit,r30
	cmp	r1,r0
	jump	eq,(r30)
	nop
	move	r19,r0
	movei	#v_w1,r29
	movei	#v_dist,r30
	jump	t,(r30)
	nop
v_w1:
	movei	#v_cull,r30
	cmpq	#1,r1
	jump	mi,(r30)		; it faces away
	nop
	move	r19,r0
	movei	#v_w2,r29
	movei	#v_xform,r30
	jump	t,(r30)
	nop
v_w2:
	store	r1,(r15+U_X1)
	store	r2,(r15+U_Z1)
	move	r19,r0
	addq	#8,r0
	load	(r0),r0
	sharq	#16,r0			; point2
	shlq	#5,r0
	movei	#WALL,r1
	add	r1,r0
	movei	#v_w3,r29
	movei	#v_xform,r30
	jump	t,(r30)
	nop
v_w3:
	move	r1,r3
	move	r2,r4
	load	(r15+U_X1),r1
	load	(r15+U_Z1),r2
	; ── the near plane ──  Pa = (r8, r9), Pb = (r10, r11)
	movei	#NEARZ,r5
	moveq	#0,r6			; (tcache) fa, fb: Pa, Pb as fractions of the
	movei	#32767,r7		; wall (Q15), as T works them out, for T
	move	r1,r8
	move	r2,r9
	move	r3,r10
	move	r4,r11
	cmp	r5,r2
	movei	#v_z1in,r30
	jump	pl,(r30)
	nop
	cmp	r5,r4
	movei	#v_cull,r30
	jump	mi,(r30)		; both behind
	nop
	move	r5,r6			; P1 behind
	sub	r2,r6
	move	r4,r12
	sub	r2,r12
	movei	#65535,r13
v_fan:
	cmp	r13,r12
	jr	mi,v_fad
	nop
	shrq	#1,r6
	jr	t,v_fan
	shrq	#1,r12
v_fad:
	shlq	#15,r6
	div	r12,r6
	move	r6,r13
	movei	#32767,r12
	cmp	r12,r13
	jr	mi,v_faok
	nop
	move	r12,r13
v_faok:
	move	r13,r6
	move	r3,r8
	sub	r1,r8
	MULF	r8,r6,r12,r13
	add	r1,r8			; Xa
	move	r5,r9			; Za = NEAR
	movei	#v_clipped,r30
	jump	t,(r30)
	nop
v_z1in:
	cmp	r5,r4
	movei	#v_clipped,r30
	jump	pl,(r30)
	nop
	move	r5,r12			; P2 behind
	sub	r4,r12
	move	r2,r13
	sub	r4,r13
	movei	#65535,r0
v_fbn:
	cmp	r0,r13
	jr	mi,v_fbd
	nop
	shrq	#1,r12
	jr	t,v_fbn
	shrq	#1,r13
v_fbd:
	shlq	#15,r12
	div	r13,r12
	move	r12,r13
	movei	#32767,r12
	cmp	r12,r13
	jr	mi,v_fbok
	nop
	move	r12,r13
v_fbok:
	move	r1,r10
	sub	r3,r10
	MULF	r10,r13,r12,r0
	add	r3,r10			; Xb
	move	r5,r11			; Zb = NEAR
	movei	#32767,r7
	sub	r13,r7			; fb
v_clipped:
	cmp	r8,r9			; Za - Xa
	jr	pl,v_nr
	nop
	cmp	r10,r11
	movei	#v_cull,r30
	jump	mi,(r30)		; both right of the view
	nop
v_nr:
	move	r8,r12
	add	r9,r12
	jr	pl,v_nl
	nop
	move	r10,r12
	add	r11,r12
	movei	#v_cull,r30
	jump	mi,(r30)		; both left of it
	nop
v_nl:
	store	r8,(r15+U_XA)
	store	r9,(r15+U_ZA)
	store	r10,(r15+U_XB)
	store	r11,(r15+U_ZB)
	move	r8,r1
	move	r9,r2
	movei	#v_w4,r29
	movei	#v_proj,r30
	jump	t,(r30)
	nop
v_w4:
	movei	#127,r0
	add	r0,r3
	sharq	#8,r3
	store	r3,(r15+U_C1)		; (wcache) not yet clipped to the window
	load	(r15+U_XB),r1
	load	(r15+U_ZB),r2
	movei	#v_w5,r29
	movei	#v_proj,r30
	jump	t,(r30)
	nop
v_w5:
	movei	#127,r0
	add	r0,r3
	sharq	#8,r3
	subq	#1,r3
	store	r3,(r15+U_C2)		; (wcache) not yet clipped to the window
	; scaled end points (as T's)
	load	(r15+U_XA),r8
	load	(r15+U_ZA),r9
	load	(r15+U_XB),r10
	load	(r15+U_ZB),r11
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
v_sh:
	cmp	r0,r12
	jr	mi,v_shd
	nop
	shrq	#1,r12
	addq	#1,r13
	jr	t,v_sh
	nop
v_shd:
	sha	r13,r8			; xas
	sha	r13,r9			; zas
	sha	r13,r10
	sha	r13,r11
	sub	r9,r11			; dz
	sub	r8,r10			; dxs
	; into the cache (the frame last)
	load	(r15+U_CE),r12
	load	(r15+U_C1),r0
	load	(r15+U_C2),r1
	shlq	#16,r0
	shlq	#16,r1
	shrq	#16,r1
	or	r1,r0
	move	r12,r1
	addq	#4,r1
	store	r0,(r1)			; c1 << 16 | c2
	move	r8,r0
	shlq	#16,r0
	move	r9,r2
	shlq	#16,r2
	shrq	#16,r2
	or	r2,r0
	addq	#4,r1
	store	r0,(r1)			; xas << 16 | zas
	move	r10,r0
	shlq	#16,r0
	move	r11,r2
	shlq	#16,r2
	shrq	#16,r2
	or	r2,r0
	addq	#4,r1
	store	r0,(r1)			; dxs << 16 | dz
	addq	#4,r1
	store	r13,(r1)		; shift
	move	r6,r0
	shlq	#16,r0
	or	r7,r0
	addq	#4,r1
	store	r0,(r1)			; (tcache) fa << 16 | fb
	load	(r15+U_FRAME),r0
	movei	#v_common,r30
	jump	t,(r30)
	store	r0,(r12)		; (the delay slot) the frame
; a wall that shows nowhere (faces away, behind, beside the view)
v_cull:
	load	(r15+U_CE),r12
	movei	#$7FFFFFFF,r0		; c1 32767, c2 -1: no columns in any window
	move	r12,r1
	addq	#4,r1
	store	r0,(r1)
	load	(r15+U_FRAME),r0
	movei	#v_wnext,r30
	jump	t,(r30)
	store	r0,(r12)
; seen already this frame
v_hit:
	move	r12,r1
	addq	#4,r1
	load	(r1),r0			; c1 << 16 | c2
	addq	#4,r1
	load	(r1),r8			; xas << 16 | zas
	addq	#4,r1
	load	(r1),r10		; dxs << 16 | dz
	addq	#4,r1
	load	(r1),r13		; shift
	move	r0,r3
	sharq	#16,r3
	store	r3,(r15+U_C1)
	shlq	#16,r0
	sharq	#16,r0
	store	r0,(r15+U_C2)
	move	r8,r9
	sharq	#16,r8
	shlq	#16,r9
	sharq	#16,r9
	move	r10,r11
	sharq	#16,r10
	shlq	#16,r11
	sharq	#16,r11
v_common:
	; this visit's columns of it
	load	(r15+U_C1),r17
	load	(r15+U_VX1),r0
	cmp	r0,r17
	jr	pl,v_c1ok
	nop
	move	r0,r17
v_c1ok:
	load	(r15+U_C2),r18
	load	(r15+U_VX2),r0
	cmp	r18,r0
	jr	pl,v_c2ok
	nop
	move	r0,r18
v_c2ok:
	cmp	r17,r18			; c2 - c1
	movei	#v_wnext,r30
	jump	mi,(r30)		; nothing left
	nop
	store	r13,(r15+U_S)
	store	r9,(r15+U_ZAS)
	store	r11,(r15+U_DZ)
	move	r17,r5
	shlq	#1,r5
	addq	#1,r5
	movei	#COLS,r6
	sub	r6,r5			; k1 = 2 c1 + 1 - COLS
	move	r5,r19
	imult	r9,r19
	move	r8,r12
	imult	r6,r12
	sub	r12,r19			; tn
	move	r10,r20
	imult	r6,r20
	move	r5,r0
	imult	r11,r0
	sub	r0,r20			; td
	move	r9,r21
	shlq	#1,r21			; tn's step
	move	r11,r22
	shlq	#1,r22
	neg	r22			; td's step
	load	(r15+U_W),r23

; ── a column: is this wall the nearest past the portal? ──
v_col:
	move	r17,r1
	shlq	#2,r1
	move	r1,r2
	add	r31,r1			; &VBEST[x]
	add	r28,r2			; &VOPEN[x]
	load	(r1),r3
	movei	#v_cnext,r30
	move	r3,r4
	addq	#1,r4
	jump	eq,(r30)		; not this visit's column
	nop
	; Z here, as W works it out: t = tn / td in Q15, then za + t dz
	move	r19,r5
	cmpq	#0,r5
	jr	pl,v_t1
	nop
	moveq	#0,r5
v_t1:
	cmp	r20,r5
	jr	mi,v_t2
	nop
	move	r20,r5
v_t2:
	move	r20,r7
	movei	#32767,r6
	movei	#v_t3,r8
	cmpq	#1,r7
	jump	mi,(r8)			; td <= 0: the far end
	nop
	movei	#$10000,r8
	cmp	r8,r7
	jr	pl,v_tb
	nop
	shlq	#15,r5
	jr	t,v_td
	nop
v_tb:
	movei	#$100000,r8
	cmp	r8,r7
	jr	pl,v_tc
	nop
	shlq	#11,r5
	jr	t,v_td
	shrq	#4,r7
v_tc:
	shlq	#7,r5
	shrq	#8,r7
v_td:
	div	r7,r5
	move	r5,r6
	movei	#32767,r7
	cmp	r7,r6
	jr	mi,v_t3
	nop
	move	r7,r6
v_t3:
	load	(r15+U_DZ),r7
	imult	r6,r7
	sharq	#15,r7
	load	(r15+U_ZAS),r8
	add	r8,r7
	load	(r15+U_S),r8
	neg	r8
	sh	r8,r7			; Z
	cmpq	#1,r7
	jr	pl,v_z1
	nop
	moveq	#1,r7
v_z1:
	movei	#$7FFFF,r8
	cmp	r8,r7
	jr	mi,v_z2
	nop
	move	r8,r7
v_z2:
	load	(r2),r9
	shrq	#12,r9			; the portal's depth here
	cmp	r9,r7			; Z - it
	jump	mi,(r30)		; (sdoor) in front of it; level with it counts (a sliding door's face lies on its doorway)
	nop
	shlq	#12,r7
	or	r23,r7			; (Z << 12) | wall
	cmp	r3,r7			; it - the best so far
	jump	pl,(r30)
	nop
	store	r7,(r1)
v_cnext:
	add	r21,r19
	add	r22,r20
	addq	#1,r17
	cmp	r17,r18			; last - x
	movei	#v_col,r30
	jump	pl,(r30)
	nop
v_wnext:
	load	(r15+U_W),r0
	addq	#1,r0
	store	r0,(r15+U_W)
	movei	#v_wall,r30
	jump	t,(r30)
	nop

; ═══════════════ runs of columns one wall owns, and new visits ═══════════════
v_runs:
	load	(r15+U_VX1),r0
	move	r0,r0
	store	r0,(r15+U_X)
v_rloop:
	load	(r15+U_X),r17
	load	(r15+U_VX2),r18
	cmp	r17,r18			; x2 - x
	movei	#v_vnext,r30
	jump	mi,(r30)
	nop
	move	r17,r1
	shlq	#2,r1
	add	r31,r1
	load	(r1),r3			; VBEST[x]
	movei	#v_rnext1,r30
	move	r3,r4
	addq	#1,r4
	jump	eq,(r30)		; not this visit's
	nop
	movei	#NO_WALL,r4
	cmp	r4,r3
	jr	ne,v_rown
	nop
	move	r17,r1			; no wall: closed from here
	shlq	#2,r1
	add	r28,r1
	movei	#CLOSED,r4
	store	r4,(r1)
	jump	t,(r30)
	nop
v_rown:
	movei	#$FFF,r5
	move	r3,r12
	and	r5,r12			; the owner
	move	r17,r13			; the run's first column
	movei	#v_rext,r14
	movei	#v_rend,r16
v_rext:
	cmp	r17,r18			; x2 - x
	jump	eq,(r16)		; at the window's end
	nop
	move	r17,r1
	addq	#1,r1
	shlq	#2,r1
	add	r31,r1
	load	(r1),r3			; VBEST[x + 1]
	move	r3,r4
	addq	#1,r4
	jr	eq,v_rend
	nop
	movei	#NO_WALL,r4
	cmp	r4,r3
	jr	eq,v_rend
	nop
	and	r5,r3
	cmp	r12,r3
	jr	ne,v_rend
	nop
	jump	t,(r14)
	addq	#1,r17
v_rend:
	; the run [r13, r17] of wall r12 into RUNS
	load	(r15+U_RUNP),r0
	store	r12,(r0)
	addq	#4,r0
	move	r13,r1
	shlq	#16,r1
	or	r17,r1
	store	r1,(r0)
	addq	#4,r0
	store	r0,(r15+U_RUNP)
	move	r17,r0
	addq	#1,r0
	store	r0,(r15+U_X)		; next: past the run
	; can its far side be open? r10 = the next sector, r11 = 1 if so
	move	r12,r0
	shlq	#5,r0
	movei	#WALL+12,r2
	add	r2,r0
	load	(r0),r2			; nextsector << 16 | cstat
	movei	#v_ropen,r9
	moveq	#0,r11
	move	r2,r10
	sharq	#16,r10
	jump	mi,(r9)			; solid
	nop
	btst	#5,r2
	jump	ne,(r9)			; one-way: solid
	nop
	move	r10,r0
	shlq	#7,r0
	movei	#SECT,r2
	add	r2,r0
	addq	#4,r0
	load	(r0),r3			; its ceiling
	addq	#4,r0
	load	(r0),r4			; its floor
	addq	#8,r0
	load	(r0),r5			; its shades and stats
	moveq	#1,r11
	cmp	r4,r3			; ceiling - floor
	jr	mi,v_ropen		; open
	nop
	load	(r15+U_SHST),r6
	and	r6,r5			; sky on both sides?
	movei	#$101,r6
	and	r6,r5
	jr	ne,v_ropen		; sky to sky: open
	nop
	moveq	#0,r11			; a shut door
v_ropen:
	; its columns now look into the next sector (from the wall's depth), or
	; are closed
	move	r13,r1
	move	r1,r2
	shlq	#2,r1
	move	r1,r3
	add	r31,r1			; &VBEST[a]
	add	r28,r3			; &VOPEN[a]
	movei	#$FFFFF000,r4
	movei	#CLOSED,r5
v_ro1:
	move	r5,r6
	cmpq	#0,r11
	jr	eq,v_ro2
	nop
	load	(r1),r6
	and	r4,r6
	or	r10,r6
v_ro2:
	store	r6,(r3)
	addq	#4,r1
	addq	#4,r3
	cmp	r2,r17			; b - i
	jr	ne,v_ro1
	addq	#1,r2
	; and a visit for exactly them
	movei	#v_rloop,r30
	cmpq	#0,r11
	jump	eq,(r30)
	nop
	load	(r15+U_NV),r0
	movei	#MAXVISITS,r1
	cmp	r1,r0
	jump	pl,(r30)		; the queue is full
	nop
	move	r0,r1
	shlq	#3,r1
	movei	#VQUEUE,r2
	add	r2,r1
	store	r10,(r1)
	addq	#4,r1
	move	r13,r2
	shlq	#16,r2
	or	r17,r2
	store	r2,(r1)
	addq	#1,r0
	store	r0,(r15+U_NV)
	jump	t,(r30)
	nop
v_rnext1:
	addq	#1,r17
	store	r17,(r15+U_X)
	movei	#v_rloop,r30
	jump	t,(r30)
	nop

v_vnext:
	load	(r15),r0
	addq	#1,r0
	store	r0,(r15)
	movei	#v_visit,r30
	jump	t,(r30)
	nop

v_finish:
	load	(r15+U_NV),r1		; (S wants the visit count)
	movei	#JV_VNV,r0
	store	r1,(r0)
	load	(r15+U_RUNP),r0
	moveq	#0,r1
	subq	#1,r1
	store	r1,(r0)
	movei	#V_BACK,r30
	jump	t,(r30)
	nop

; ═════════════════════════════ subroutines ═════════════════════════════
; (the same as T's)

; r0 = wall address -> r1 = the camera's distance in front of it (r2-r7)
v_dist:
	load	(r0),r2
	move	r0,r3
	addq	#4,r3
	load	(r3),r3
	move	r0,r5
	addq	#24,r5
	load	(r5),r5
	move	r0,r6
	addq	#28,r6
	load	(r6),r6
	sub	r24,r2
	sub	r25,r3
	shlq	#16,r5
	sharq	#16,r5
	sharq	#16,r6
	move	r2,r4
	sharq	#2,r4
	imult	r5,r4
	move	r3,r7
	sharq	#2,r7
	imult	r6,r7
	add	r7,r4
	sharq	#12,r4
	moveq	#3,r1
	and	r1,r2
	and	r1,r3
	imult	r5,r2
	imult	r6,r3
	add	r3,r2
	sharq	#14,r2
	add	r2,r4
	neg	r4
	move	r4,r1
	jump	t,(r29)
	nop

; r0 = wall address -> its first point in view space: r1 = X, r2 = Z (r3-r7)
v_xform:
	load	(r0),r2
	move	r0,r3
	addq	#4,r3
	load	(r3),r3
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
v_proj:
	move	r1,r4
	abs	r4
	cmp	r2,r4
	jr	mi,v_pin
	nop
	movei	#COLS*256,r3
	btst	#31,r1
	jr	eq,v_pret
	nop
	moveq	#0,r3
v_pret:
	jump	t,(r29)
	nop
v_pin:
	move	r2,r3
	movei	#65535,r5
v_pn:
	cmp	r5,r3
	jr	mi,v_pd
	nop
	shrq	#1,r4
	jr	t,v_pn
	shrq	#1,r3
v_pd:
	shlq	#16,r4
	div	r3,r4
	move	r4,r3
	movei	#80,r5
	mult	r5,r3
	shrq	#8,r3
	movei	#COLS*128,r5
	btst	#31,r1
	jr	ne,v_pneg
	nop
	add	r5,r3
	jr	t,v_pdone
	nop
v_pneg:
	sub	r3,r5
	move	r5,r3
v_pdone:
	jump	t,(r29)
	nop
