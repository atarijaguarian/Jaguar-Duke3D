; gpu_t.s - overlay T: the sectors on view, front to back -> SEG and VISIT
; records (CMDS) and PLANE records (PLANES). ref.c's traverse(), step by step.
;
;     jas gpu_t.s --gpu --org 0xF03100 -o gpu_t.bin --map gpu_t.map
;
; A breadth-first walk from the camera's sector: each visit is a sector and
; a window of columns (the portal it is seen through, clipped to its
; parent's window). Every wall of a visited sector that faces the camera is
; turned into view space, clipped at the near plane, projected, cut to the
; window, and written as a SEG record with what W needs per column. A portal
; wall queues its far sector with the wall's columns as the window.
;
; Registers kept all through:
;   r15 TV (variables)   r16 CMDS write pointer   r17 PLANES write pointer
;   r24 camera x   r25 y   r26 cos   r27 sin   r28 eye z (Q14 cos/sin)
;   r29 link (subroutines return through it)   r30 jump target
; Per wall: r19 its address, r20-r23 and r31 its longs 2-6.
; Subroutines use r0-r13 (t_plane and t_part r14 too).

	.include "gpu_defs.inc"
	.include "gpu_core.inc"

; TV slots (longs)
T_K		equ	0		; the visit being walked
T_NV		equ	1		; visits queued
T_SA		equ	2		; its sector's address
T_PB		equ	3		; its plane buffer
T_VX1		equ	4		; its window
T_VX2		equ	5
T_W		equ	6		; the wall
T_WEND		equ	7
T_CZ		equ	8		; ceiling z, floor z
T_FZ		equ	9
T_SHST		equ	10		; cshade fshade cstat fstat (bytes)
T_VIS		equ	11		; visibility factor (16 = normal)
T_TILES		equ	12
T_X1		equ	13
T_Z1		equ	14
T_X2		equ	15
T_Z2		equ	16
T_FA		equ	17		; Pa, Pb as fractions of the wall (Q15)
T_FB		equ	18
T_XA		equ	19
T_ZA		equ	20
T_XB		equ	21
T_ZB		equ	22
T_C1		equ	23
T_C2		equ	24
T_SECTN		equ	25
T_P2		equ	26
T_FRAME		equ	27		; (tcache) this frame's number: V's cache entries' stamp
WCACHE		equ	$070000		; (tcache) V's per-wall set-up (gpu_v.s), 32 bytes a wall
T_DFIRST	equ	28
T_FLAGS		equ	29
T_LW		equ	30
T_LH		equ	31

	.gpu
	.org	OVL

t_start:
	movei	#TV,r15
	movei	#CAM,r14
	load	(r14),r24
	load	(r14+C_Y),r25
	load	(r14+C_Z),r28
	load	(r14+C_COS),r26
	load	(r14+C_SIN),r27
	load	(r14+C_TILES),r0
	move	r0,r0
	store	r0,(r15+T_TILES)
	move	r0,r0
	load	(r14+C_FRAME),r0
	move	r0,r0
	store	r0,(r15+T_FRAME)
	move	r0,r0
	movei	#CMDS,r16
	movei	#PLANES,r17
	movei	#RUNS,r0
	store	r0,(r15)		; T_K: the next RUNS record

; ═══════════════════ V's records: a visit, or a run of a wall ═══════════════════
t_runs:
	load	(r15),r11
	load	(r11),r12
	move	r12,r0
	addq	#1,r0
	movei	#t_finish,r30
	jump	eq,(r30)		; $FFFFFFFF: the end
	nop
	addq	#4,r11
	load	(r11),r13		; x1 << 16 | x2
	addq	#4,r11
	move	r13,r1
	shrq	#16,r1
	move	r13,r2
	shlq	#16,r2
	shrq	#16,r2
	store	r1,(r15+T_VX1)		; the window (a run's columns)
	store	r2,(r15+T_VX2)
	btst	#31,r12
	movei	#t_visit,r30
	jump	ne,(r30)
	nop
	; a run: wall r12 over its columns
	store	r11,(r15)
	store	r12,(r15+T_W)
	move	r12,r10
	movei	#t_wall,r30
	jump	t,(r30)
	nop

; ════════════════════════════ a visit ═══════════════════════════════
t_visit:
	load	(r11),r10		; its number
	addq	#4,r11
	store	r11,(r15)
	shlq	#16,r12
	shrq	#16,r12			; its sector
	move	r12,r12
	store	r12,(r15+T_SECTN)
	move	r10,r1			; its plane buffer: PLANEBUF + k * 1280
	shlq	#10,r1
	move	r10,r2
	shlq	#8,r2
	add	r2,r1
	movei	#PLANEBUF,r2
	add	r2,r1
	store	r1,(r15+T_PB)
	; the VISIT record
	move	r16,r14
	movei	#R_VISIT<<24,r0
	store	r0,(r14)
	store	r13,(r14+1)
	store	r1,(r14+2)
	moveq	#0,r2
	store	r2,(r14+3)
	store	r12,(r14+4)
	addq	#20,r16
	; the sector
	move	r12,r0
	shlq	#7,r0
	movei	#SECT,r1
	add	r1,r0
	store	r0,(r15+T_SA)
	move	r0,r14
	load	(r14),r1		; wallptr << 16 | wallnum
	sharq	#16,r1
	move	r1,r1
	store	r1,(r15+T_W)
	load	(r14+1),r0
	move	r0,r0
	store	r0,(r15+T_CZ)
	move	r0,r0
	load	(r14+2),r0
	move	r0,r0
	store	r0,(r15+T_FZ)
	move	r0,r0
	load	(r14+4),r0
	move	r0,r0
	store	r0,(r15+T_SHST)
	move	r0,r0
	load	(r14+6),r0		; visibility, ...
	shrq	#24,r0
	addq	#16,r0
	shlq	#24,r0			; (visibility + 16) & 255, as Build: 240 is 0,
	shrq	#24,r0			; no fog (the theatre's entrance, sector 265)
	store	r0,(r15+T_VIS)
	; the camera's distance from the first wall (for slopes)
	load	(r15+T_W),r0
	shlq	#5,r0
	movei	#WALL,r1
	add	r1,r0
	movei	#t_v1,r29
	movei	#t_dist,r30
	jump	t,(r30)
	nop
t_v1:
	; kept to the sector's corners' range (S_DMIN, S_DMAX): a slope sampled
	; far outside its sector can come out at eye level
	load	(r15+T_SA),r2
	movei	#88,r3
	add	r3,r2
	load	(r2),r3			; dmin
	addq	#4,r2
	load	(r2),r4			; dmax
	cmp	r3,r1			; d - dmin
	jr	pl,t_dc1
	nop
	move	r3,r1
t_dc1:
	cmp	r4,r1			; d - dmax
	jr	mi,t_dc2
	nop
	move	r4,r1
t_dc2:
	store	r1,(r15+T_DFIRST)
	; its ceiling and floor, unless sky
	load	(r15+T_SHST),r1
	btst	#8,r1
	movei	#t_v2,r29
	jr	ne,t_v2
	nop
	moveq	#0,r0
	movei	#t_plane,r30
	jump	t,(r30)
	nop
t_v2:
	load	(r15+T_SHST),r1
	btst	#0,r1
	movei	#t_runs,r29
	movei	#t_runs,r30
	jump	ne,(r30)
	nop
	moveq	#1,r0
	movei	#t_plane,r30
	jump	t,(r30)
	nop

; ═════════════════════ a wall over its run (r10) ═══════════════════════
t_wall:
	move	r10,r19
	shlq	#5,r19
	movei	#WALL,r0
	add	r0,r19			; the wall's address
	; (tcache) V worked out this wall's facing, view-space ends, near-plane
	; clip, columns and scaled ends this frame (every wall of a run did pass
	; V): take them from its cache. (Its own way below, if the stamp is old)
	movei	#WCACHE,r12
	move	r10,r0
	shlq	#5,r0
	add	r0,r12			; its entry
	load	(r12),r0
	load	(r15+T_FRAME),r1
	movei	#t_hit,r30
	cmp	r1,r0
	jump	eq,(r30)
	nop
	move	r19,r0
	movei	#t_w1,r29
	movei	#t_dist,r30
	jump	t,(r30)
	nop
t_w1:
	movei	#t_wnext,r30
	cmpq	#1,r1
	jump	mi,(r30)		; D <= 0: it faces away
	nop
	move	r19,r0
	addq	#8,r0
	load	(r0),r20		; point2 << 16 | nextwall
	addq	#4,r0
	load	(r0),r21		; nextsector << 16 | cstat
	addq	#4,r0
	load	(r0),r22		; picnum << 16 | overpicnum
	addq	#4,r0
	load	(r0),r23		; shade, pal, xrepeat, yrepeat
	addq	#4,r0
	load	(r0),r31		; xpanning, ypanning, nx
	move	r19,r0
	movei	#t_w2,r29
	movei	#t_xform,r30
	jump	t,(r30)
	nop
t_w2:
	store	r1,(r15+T_X1)
	store	r2,(r15+T_Z1)
	move	r20,r0
	sharq	#16,r0
	store	r0,(r15+T_P2)
	shlq	#5,r0
	movei	#WALL,r1
	add	r1,r0
	movei	#t_w3,r29
	movei	#t_xform,r30
	jump	t,(r30)
	nop
t_w3:
	store	r1,(r15+T_X2)
	store	r2,(r15+T_Z2)
	move	r1,r3
	move	r2,r4
	load	(r15+T_X1),r1
	load	(r15+T_Z1),r2
	; ── the near plane ──  Pa = (r8, r9) at fraction r6, Pb = (r10, r11) at r7
	movei	#NEARZ,r5
	moveq	#0,r6
	movei	#32767,r7
	move	r1,r8
	move	r2,r9
	move	r3,r10
	move	r4,r11
	cmp	r5,r2			; Z1 - NEAR
	movei	#t_z1in,r30
	jump	pl,(r30)
	nop
	cmp	r5,r4
	movei	#t_wnext,r30
	jump	mi,(r30)		; both behind
	nop
	move	r5,r6			; P1 behind: Pa where the wall crosses the plane
	sub	r2,r6
	move	r4,r12
	sub	r2,r12
	movei	#65535,r13		; (n << 15) / d, d brought under 16 bits
t_fan:
	cmp	r13,r12
	jr	mi,t_fad
	nop
	shrq	#1,r6
	jr	t,t_fan
	shrq	#1,r12
t_fad:
	shlq	#15,r6
	div	r12,r6
	move	r6,r13
	movei	#32767,r12
	cmp	r12,r13
	jr	mi,t_faok
	nop
	move	r12,r13
t_faok:
	move	r13,r6			; fa
	move	r3,r8
	sub	r1,r8
	MULF	r8,r6,r12,r13
	add	r1,r8			; Xa
	move	r5,r9			; Za = NEAR
	movei	#t_clipped,r30
	jump	t,(r30)
	nop
t_z1in:
	cmp	r5,r4
	movei	#t_clipped,r30
	jump	pl,(r30)
	nop
	move	r5,r12			; P2 behind
	sub	r4,r12
	move	r2,r13
	sub	r4,r13
	movei	#65535,r0
t_fbn:
	cmp	r0,r13
	jr	mi,t_fbd
	nop
	shrq	#1,r12
	jr	t,t_fbn
	shrq	#1,r13
t_fbd:
	shlq	#15,r12
	div	r13,r12
	move	r12,r13
	movei	#32767,r12
	cmp	r12,r13
	jr	mi,t_fbok
	nop
	move	r12,r13
t_fbok:
	move	r1,r10
	sub	r3,r10
	MULF	r10,r13,r12,r0
	add	r3,r10			; Xb
	move	r5,r11			; Zb = NEAR
	movei	#32767,r7
	sub	r13,r7			; fb
t_clipped:
	; ── wholly outside the 90-degree view? ──
	cmp	r8,r9			; Za - Xa
	jr	pl,t_nr
	nop
	cmp	r10,r11
	movei	#t_wnext,r30
	jump	mi,(r30)		; both right of it
	nop
t_nr:
	move	r8,r12
	add	r9,r12
	jr	pl,t_nl
	nop
	move	r10,r12
	add	r11,r12
	movei	#t_wnext,r30
	jump	mi,(r30)		; both left of it
	nop
t_nl:
	store	r6,(r15+T_FA)
	store	r7,(r15+T_FB)
	store	r8,(r15+T_XA)
	store	r9,(r15+T_ZA)
	store	r10,(r15+T_XB)
	store	r11,(r15+T_ZB)
	; ── columns: [ceil(sxa - 1/2), ceil(sxb - 1/2) - 1], cut to the window ──
	move	r8,r1
	move	r9,r2
	movei	#t_w4,r29
	movei	#t_proj,r30
	jump	t,(r30)
	nop
t_w4:
	movei	#127,r0
	add	r0,r3
	sharq	#8,r3
	load	(r15+T_VX1),r0
	cmp	r0,r3			; c1 - vx1
	jr	pl,t_c1ok
	nop
	move	r0,r3
t_c1ok:
	store	r3,(r15+T_C1)
	load	(r15+T_XB),r1
	load	(r15+T_ZB),r2
	movei	#t_w5,r29
	movei	#t_proj,r30
	jump	t,(r30)
	nop
t_w5:
	movei	#127,r0
	add	r0,r3
	sharq	#8,r3
	subq	#1,r3
	load	(r15+T_VX2),r0
	cmp	r3,r0			; vx2 - c2
	jr	pl,t_c2ok
	nop
	move	r0,r3
t_c2ok:
	store	r3,(r15+T_C2)
	load	(r15+T_C1),r0
	cmp	r0,r3			; c2 - c1
	movei	#t_wnext,r30
	jump	mi,(r30)		; nothing left
	nop

	; ═══ the SEG record (r14 = r16) ═══
	move	r16,r14
	; scaled end points: shift until all fit 14 bits
	load	(r15+T_XA),r8
	load	(r15+T_ZA),r9
	load	(r15+T_XB),r10
	load	(r15+T_ZB),r11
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
t_sh:
	cmp	r0,r12
	jr	mi,t_shd
	nop
	shrq	#1,r12
	addq	#1,r13
	jr	t,t_sh
	nop
t_shd:
	store	r13,(r14+SG_SHIFT)
	sha	r13,r8			; xas
	sha	r13,r9			; zas
	sha	r13,r10			; xbs
	sha	r13,r11			; zbs
	sub	r9,r11			; dz
	sub	r8,r10			; dxs
t_shd2:
	load	(r15+T_C1),r5
	shlq	#1,r5
	addq	#1,r5
	movei	#COLS,r6
	sub	r6,r5			; k1 = 2 c1 + 1 - COLS
	move	r5,r7
	imult	r9,r7
	move	r8,r12
	imult	r6,r12
	sub	r12,r7			; tn
	move	r10,r12
	imult	r6,r12
	move	r5,r0
	imult	r11,r0
	sub	r0,r12			; td
	store	r7,(r14+SG_TN)
	move	r9,r0
	shlq	#1,r0
	store	r0,(r14+SG_DTN)
	store	r12,(r14+SG_TD)
	move	r11,r0
	shlq	#1,r0
	neg	r0
	store	r0,(r14+SG_DTD)
	store	r9,(r14+SG_ZA)
	store	r11,(r14+SG_DZ)
	; u: xrepeat * 8 texels across the wall (x 16)
	move	r23,r5
	shlq	#16,r5
	shrq	#24,r5
	shlq	#3,r5			; xr8
	load	(r15+T_FA),r6
	mult	r5,r6
	shrq	#11,r6			; ua4
	load	(r15+T_FB),r7
	mult	r5,r7
	shrq	#11,r7			; ub4
	btst	#3,r21			; cstat & 8: flipped
	jr	eq,t_nfx
	nop
	shlq	#4,r5
	subq	#1,r5
	move	r5,r0
	sub	r6,r0
	move	r0,r6
	sub	r7,r5
	move	r5,r7
t_nfx:
	store	r6,(r14+SG_UA)
	sub	r6,r7
	store	r7,(r14+SG_DU)
	; heights at Pa, Pb: own ceiling and floor (slope offsets blended)
	load	(r15+T_W),r0
	shlq	#3,r0
	movei	#SLOPE,r1
	add	r1,r0
	load	(r0),r2			; s1c
	addq	#4,r0
	load	(r0),r3			; s1f
	load	(r15+T_P2),r0
	shlq	#3,r0
	add	r1,r0
	load	(r0),r4			; s2c
	addq	#4,r0
	load	(r0),r5			; s2f
	load	(r15+T_CZ),r0
	add	r0,r2			; ceiling z at P1
	add	r0,r4			; and P2
	load	(r15+T_FZ),r0
	add	r0,r3
	add	r0,r5
	movei	#t_w6,r29
	movei	#t_hpair,r30
	jump	t,(r30)
	nop
t_w6:
	store	r8,(r14+SG_HC)
	store	r9,(r14+SG_DHC)
	move	r3,r2
	move	r5,r4
	movei	#t_w7,r29
	movei	#t_hpair,r30
	jump	t,(r30)
	nop
t_w7:
	store	r8,(r14+SG_HF)
	store	r9,(r14+SG_DHF)
	load	(r15+T_VIS),r0
	move	r0,r0
	store	r0,(r14+SG_VIS)
	; flags: the sector's sky
	moveq	#0,r12
	load	(r15+T_SHST),r1
	btst	#8,r1
	jr	eq,t_nfc
	nop
	moveq	#SF_CSKY,r12
t_nfc:
	btst	#0,r1
	jr	eq,t_nff
	nop
	move	r0,r0
	moveq	#SF_FSKY,r0
	or	r0,r12
t_nff:
	store	r12,(r15+T_FLAGS)
	; portal: nextsector >= 0 and not a one-way (cstat & 32) wall
	move	r21,r0
	movei	#t_solid,r30
	cmpq	#0,r0
	jump	mi,(r30)
	nop
	btst	#5,r21
	jump	ne,(r30)
	nop

	; ═══ portal ═══
	move	r21,r0
	sharq	#16,r0			; nextsector
	shlq	#7,r0
	movei	#SECT,r1
	add	r1,r0
	move	r0,r13			; its address
	store	r13,(r15+T_X2)		; (kept through t_hpair)
	move	r20,r0			; nextwall
	shlq	#16,r0
	sharq	#16,r0
	move	r0,r10
	shlq	#3,r10
	movei	#SLOPE,r1
	add	r1,r10			; SLOPE[nw]
	shlq	#5,r0
	movei	#WALL,r1
	add	r1,r0
	move	r0,r18			; nwa
	addq	#8,r0
	load	(r0),r0
	sharq	#16,r0			; nw's point2
	shlq	#3,r0
	movei	#SLOPE,r1
	add	r1,r0
	load	(r0),r2			; n1c (at P1)
	addq	#4,r0
	load	(r0),r3			; n1f
	load	(r10),r4		; n2c (at P2)
	addq	#4,r10
	load	(r10),r5		; n2f
	move	r13,r0
	addq	#4,r0
	load	(r0),r1			; nceil
	addq	#4,r0
	load	(r0),r11		; nfloor
	add	r1,r2
	add	r1,r4
	add	r11,r3
	add	r11,r5
	store	r1,(r15+T_X1)		; (kept: the neighbour's ceiling and floor)
	store	r11,(r15+T_Z1)
	movei	#t_w8,r29
	movei	#t_hpair,r30
	jump	t,(r30)
	nop
t_w8:
	store	r8,(r14+SG_HNC)
	store	r9,(r14+SG_DHNC)
	move	r3,r2
	move	r5,r4
	movei	#t_w9,r29
	movei	#t_hpair,r30
	jump	t,(r30)
	nop
t_w9:
	store	r8,(r14+SG_HNF)
	store	r9,(r14+SG_DHNF)
	; upper / lower walls unless both skies
	load	(r15+T_X2),r0
	addq	#16,r0
	load	(r0),r1			; the neighbour's shades and stats
	load	(r15+T_SHST),r2
	and	r2,r1			; both
	load	(r15+T_FLAGS),r12
	moveq	#SF_PORTAL,r0
	or	r0,r12
	btst	#8,r1
	jr	ne,t_nup
	nop
	moveq	#SF_UPPER,r0
	or	r0,r12
t_nup:
	btst	#0,r1
	jr	ne,t_nlo
	nop
	moveq	#SF_LOWER,r0
	or	r0,r12
t_nlo:
	store	r12,(r15+T_FLAGS)
	; part A: the upper wall (own picture); pegged (cstat & 4) to our ceiling, else the next one's
	move	r22,r0
	sharq	#16,r0			; picnum
	move	r31,r1
	shrq	#24,r1			; xpanning
	move	r31,r2
	shlq	#8,r2
	shrq	#24,r2			; ypanning
	move	r23,r3
	sharq	#24,r3			; shade
	move	r23,r4
	shlq	#24,r4
	shrq	#24,r4			; yrepeat
	load	(r15+T_X1),r5		; nceil
	btst	#2,r21
	jr	eq,t_pa1
	nop
	move	r5,r5
	load	(r15+T_CZ),r5
t_pa1:
	move	r21,r6
	movei	#256,r7
	and	r7,r6			; flipped
	movei	#SG_PARTA*4,r14
	add	r16,r14
	movei	#t_w10,r29
	movei	#t_part,r30
	jump	t,(r30)
	nop
t_w10:
	; part B: the lower wall; with cstat & 2 the next wall's picture, panning, shade, flags
	move	r19,r9
	btst	#1,r21
	jr	eq,t_pb1
	nop
	move	r18,r9
t_pb1:
	move	r9,r0
	addq	#12,r0
	load	(r0),r10		; its nextsector << 16 | cstat
	addq	#4,r0
	load	(r0),r0
	sharq	#16,r0			; picnum
	move	r9,r1
	addq	#24,r1
	load	(r1),r7			; xpanning, ypanning
	move	r7,r1
	shrq	#24,r1
	move	r7,r2
	shlq	#8,r2
	shrq	#24,r2
	move	r9,r3
	addq	#20,r3
	load	(r3),r3
	sharq	#24,r3			; shade
	move	r23,r4
	shlq	#24,r4
	shrq	#24,r4			; our yrepeat
	load	(r15+T_Z1),r5		; nfloor
	btst	#2,r10
	jr	eq,t_pb2
	nop
	move	r5,r5
	load	(r15+T_CZ),r5
t_pb2:
	move	r10,r6
	movei	#256,r7
	and	r7,r6
	movei	#SG_PARTB*4,r14
	add	r16,r14
	movei	#t_w11,r29
	movei	#t_part,r30
	jump	t,(r30)
	nop
t_w11:
	movei	#t_segdone,r30		; (V queued the far side)
	jump	t,(r30)
	nop

; (tcache) the wall from V's cache (r12 its entry): its longs, then c1 c2
; (cut to the run), fa fb, the scaled ends and shift; on at t_shd2
t_hit:
	move	r19,r0
	addq	#8,r0
	load	(r0),r20		; point2 << 16 | nextwall
	addq	#4,r0
	load	(r0),r21		; nextsector << 16 | cstat
	addq	#4,r0
	load	(r0),r22		; picnum << 16 | overpicnum
	addq	#4,r0
	load	(r0),r23		; shade, pal, xrepeat, yrepeat
	addq	#4,r0
	load	(r0),r31		; xpanning, ypanning, nx
	move	r12,r1
	addq	#4,r1
	load	(r1),r3			; c1 << 16 | c2
	addq	#4,r1
	load	(r1),r8			; xas << 16 | zas
	addq	#4,r1
	load	(r1),r10		; dxs << 16 | dz
	addq	#4,r1
	load	(r1),r13		; shift
	addq	#4,r1
	load	(r1),r6			; fa << 16 | fb
	move	r20,r0
	sharq	#16,r0
	store	r0,(r15+T_P2)
	move	r6,r7
	shrq	#16,r6
	store	r6,(r15+T_FA)
	shlq	#16,r7
	shrq	#16,r7
	store	r7,(r15+T_FB)
	move	r3,r2
	sharq	#16,r2			; c1, cut to the window
	load	(r15+T_VX1),r0
	cmp	r0,r2
	jr	pl,t_hc1
	nop
	move	r0,r2
t_hc1:
	store	r2,(r15+T_C1)
	shlq	#16,r3
	sharq	#16,r3			; c2
	load	(r15+T_VX2),r0
	cmp	r3,r0
	jr	pl,t_hc2
	nop
	move	r0,r3
t_hc2:
	store	r3,(r15+T_C2)
	movei	#t_wnext,r30
	cmp	r2,r3			; c2 - c1
	jump	mi,(r30)		; nothing left
	nop
	move	r8,r9
	sharq	#16,r8			; xas
	shlq	#16,r9
	sharq	#16,r9			; zas
	move	r10,r11
	sharq	#16,r10			; dxs
	shlq	#16,r11
	sharq	#16,r11			; dz
	move	r16,r14
	move	r13,r13			; (settled: stored by index)
	movei	#t_shd2,r30
	jump	t,(r30)
	store	r13,(r14+SG_SHIFT)

t_solid:
	move	r22,r0			; a one-way wall shows its overpicnum
	cmpq	#0,r21
	jr	mi,t_sop
	nop
	shlq	#16,r0
	jr	t,t_sop2
	nop
t_sop:
	nop
t_sop2:
	sharq	#16,r0
	move	r31,r1
	shrq	#24,r1
	move	r31,r2
	shlq	#8,r2
	shrq	#24,r2
	move	r23,r3
	sharq	#24,r3
	move	r23,r4
	shlq	#24,r4
	shrq	#24,r4
	load	(r15+T_CZ),r5		; pegged to the ceiling, or (cstat & 4) the floor
	btst	#2,r21
	jr	eq,t_so1
	nop
	move	r5,r5
	load	(r15+T_FZ),r5
t_so1:
	move	r21,r6
	movei	#256,r7
	and	r7,r6
	movei	#SG_PARTA*4,r14
	add	r16,r14
	movei	#t_segdone,r29
	movei	#t_part,r30
	jump	t,(r30)
	nop

t_segdone:
	move	r16,r14
	load	(r15+T_FLAGS),r0
	movei	#R_SEG<<24,r1
	or	r1,r0
	store	r0,(r14)
	load	(r15+T_C1),r0
	shlq	#16,r0
	load	(r15+T_C2),r1
	or	r1,r0
	store	r0,(r14+SG_X12)
	load	(r15+T_W),r0
	move	r0,r0
	store	r0,(r14+SG_WALL)
	move	r0,r0
	movei	#SEG_LONGS*4,r0
	add	r0,r16
	movei	#CMDS_END,r0
	cmp	r0,r16
	movei	#t_finish,r30
	jump	pl,(r30)		; the list is full
	nop
t_wnext:
	movei	#t_runs,r30
	jump	t,(r30)
	nop

t_finish:
	moveq	#R_END,r0
	store	r0,(r16)
	moveq	#0,r0
	subq	#1,r0
	store	r0,(r17)
	movei	#next_phase,r30
	jump	t,(r30)
	nop

; ═════════════════════════════ subroutines ═════════════════════════════

; r0 = wall address -> r1 = the camera's distance in front of it (r2-r7)
t_dist:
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
	sharq	#16,r5			; nx
	sharq	#16,r6			; ny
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
t_xform:
	load	(r0),r2
	move	r0,r3
	addq	#4,r3
	load	(r3),r3
	sub	r24,r2			; dx
	sub	r25,r3			; dy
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
	add	r5,r1			; X
	imult	r26,r2
	imult	r27,r3
	add	r3,r2
	sharq	#14,r2
	add	r4,r2			; Z
	jump	t,(r29)
	nop

; r1 = X, r2 = Z (>= NEARZ) -> r3 = screen x in 1/256 columns (r4, r5)
t_proj:
	move	r1,r4
	abs	r4
	cmp	r2,r4			; |X| - Z
	jr	mi,t_pin
	nop
	movei	#COLS*256,r3
	btst	#31,r1
	jr	eq,t_pret
	nop
	moveq	#0,r3
t_pret:
	jump	t,(r29)
	nop
t_pin:
	move	r2,r3		; (|X| << 16) / Z, Z brought under 16 bits
	movei	#65535,r5
t_pn:
	cmp	r5,r3
	jr	mi,t_pd
	nop
	shrq	#1,r4
	jr	t,t_pn
	shrq	#1,r3
t_pd:
	shlq	#16,r4
	div	r3,r4
	move	r4,r3
	movei	#80,r5
	mult	r5,r3
	shrq	#8,r3
	movei	#COLS*128,r5
	btst	#31,r1
	jr	ne,t_pneg
	nop
	add	r5,r3
	jr	t,t_pdone
	nop
t_pneg:
	sub	r3,r5
	move	r5,r3
t_pdone:
	jump	t,(r29)
	nop

; r2 = z at P1, r4 = z at P2 -> r8 = height at Pa against the eye (>> 4),
; r9 = its change to Pb (clamped to 16 bits). r6, r7, r12, r13 scratch.
t_hpair:
	sub	r2,r4			; z2 - z1
	load	(r15+T_FA),r6
	move	r4,r8
	MULF	r8,r6,r12,r13
	add	r2,r8			; z at Pa
	load	(r15+T_FB),r6
	move	r4,r9
	MULF	r9,r6,r12,r13
	add	r2,r9			; z at Pb
	sub	r28,r8
	sharq	#4,r8
	sub	r28,r9
	sharq	#4,r9
	sub	r8,r9
	movei	#32767,r6
	cmp	r6,r9
	jr	mi,t_hp1
	nop
	move	r6,r9
t_hp1:
	not	r6			; -32768
	cmp	r6,r9
	jr	pl,t_hp2
	nop
	move	r6,r9
t_hp2:
	jump	t,(r29)
	nop

; a wall part at r14: r0 picnum, r1 xpanning, r2 ypanning, r3 shade,
; r4 yrepeat, r5 the z its texture hangs from, r6 nonzero: upside down
; (r7-r12)
t_part:
	load	(r15+T_TILES),r7
	shlq	#3,r0
	add	r0,r7
	load	(r7),r8			; the picture
	addq	#4,r7
	load	(r7),r9			; log2w << 24 | log2h << 16
	move	r9,r10
	shrq	#24,r10			; log2w
	shlq	#8,r9
	shrq	#24,r9			; log2h
	; v at the eye's height: (eye - z) * yrepeat * 32 + ypanning << (log2h + 8)
	move	r28,r11
	sub	r5,r11
	move	r4,r12
	shlq	#5,r12
	move	r11,r0
	sharq	#16,r0
	imult	r12,r0
	shlq	#16,r0
	shlq	#16,r11
	shrq	#16,r11
	mult	r12,r11
	add	r0,r11
	move	r9,r0
	addq	#8,r0
	neg	r0
	sh	r0,r2
	add	r2,r11
	cmpq	#0,r6
	jr	eq,t_pnf
	nop
	neg	r11
	neg	r4
t_pnf:
	store	r8,(r14)
	moveq	#1,r0
	neg	r10
	sh	r10,r0
	subq	#1,r0			; width mask
	shlq	#24,r9
	or	r9,r0
	shlq	#16,r1
	or	r1,r0
	store	r0,(r14+1)
	store	r11,(r14+2)
	shlq	#16,r4
	shlq	#16,r3
	shrq	#16,r3
	or	r3,r4
	store	r4,(r14+3)
	jump	t,(r29)
	nop

; queue a visit: r1 sector, r2 x1, r3 x2, r4 parent's plane buffer, r5 its
; portal wall. Not if the sector's latest visit (this frame) has the window
; already. (r6-r9)
; texture axis \1 (ax << 16 | ay) with origin r13, r3 -> r4 = (cam - O).A,
; r5 = forward.A, r6 = right.A (r2, r7, r8)
	.macro	AXIS
	move	\1,r7
	sharq	#16,r7
	move	\1,r8
	shlq	#16,r8
	sharq	#16,r8
	move	r24,r2
	sub	r13,r2
	move	r2,r4
	sharq	#2,r4
	imult	r7,r4
	move	r25,r5
	sub	r3,r5
	move	r5,r6
	sharq	#2,r6
	imult	r8,r6
	add	r6,r4
	sharq	#12,r4
	moveq	#3,r6
	and	r6,r2
	and	r6,r5
	imult	r7,r2
	imult	r8,r5
	add	r5,r2
	sharq	#14,r2
	add	r2,r4
	move	r26,r5
	imult	r7,r5
	move	r27,r2
	imult	r8,r2
	add	r2,r5
	sharq	#14,r5
	move	r26,r6
	imult	r8,r6
	move	r27,r2
	imult	r7,r2
	sub	r2,r6
	sharq	#14,r6
	.endm

; a PLANE record at r17 for the visit's ceiling (r0 = 0) or floor (r0 = 1)
t_plane:
	move	r17,r14
	load	(r15+T_SA),r1
	move	r1,r2
	addq	#4,r2
	cmpq	#0,r0
	jr	eq,t_l1
	nop
	addq	#4,r2
t_l1:
	load	(r2),r3			; z
	move	r1,r2
	addq	#28,r2
	load	(r2),r4			; ceiling heinum << 16 | floor heinum
	cmpq	#0,r0
	jr	ne,t_l2
	nop
	sharq	#16,r4
	jr	t,t_l3
	nop
t_l2:
	shlq	#16,r4
	sharq	#16,r4
t_l3:
	load	(r15+T_DFIRST),r5	; the slope at the camera: z += dfirst * heinum >> 8
	move	r5,r6
	sharq	#8,r6
	imult	r4,r6
	shlq	#24,r5
	shrq	#24,r5
	imult	r4,r5
	sharq	#8,r5
	add	r5,r6
	add	r6,r3
	sub	r28,r3
	sharq	#4,r3
	store	r3,(r14+PL_H)
	load	(r15+T_PB),r2
	move	r0,r4
	shlq	#1,r4
	or	r4,r2
	store	r2,(r14)
	load	(r15+T_VX1),r2
	shlq	#16,r2
	load	(r15+T_VX2),r4
	or	r4,r2
	store	r2,(r14+PL_X12)
	; the picture
	move	r1,r2
	addq	#12,r2
	load	(r2),r4
	cmpq	#0,r0
	jr	ne,t_l4
	nop
	sharq	#16,r4
	jr	t,t_l5
	nop
t_l4:
	shlq	#16,r4
	shrq	#16,r4
t_l5:
	shlq	#3,r4
	load	(r15+T_TILES),r2
	add	r2,r4
	load	(r4),r5
	move	r5,r5
	store	r5,(r14+PL_ADDR)
	addq	#4,r4
	load	(r4),r6
	move	r6,r7
	shrq	#24,r7			; log2w
	shlq	#8,r6
	shrq	#24,r6			; log2h
	store	r7,(r15+T_LW)
	store	r6,(r15+T_LH)
	; texel size: 16 units, 8 if smooshed (stat & 8)
	load	(r15+T_SHST),r8
	cmpq	#0,r0
	jr	ne,t_l6
	nop
	shrq	#8,r8
t_l6:
	moveq	#4,r9
	btst	#3,r8
	jr	eq,t_l7
	nop
	moveq	#3,r9
t_l7:
	move	r6,r2
	shlq	#16,r2
	shlq	#8,r7
	or	r7,r2
	or	r9,r2
	store	r2,(r14+PL_SIZE)
	; shade, visibility
	load	(r15+T_SHST),r4
	cmpq	#0,r0
	jr	eq,t_l8
	nop
	shlq	#8,r4
t_l8:
	sharq	#24,r4
	shlq	#16,r4
	shrq	#16,r4
	load	(r15+T_VIS),r2		; x 64 / 5: Build fades planes at 4/5 of
	shlq	#6,r2			; the walls' rate (a shade per 1280 units of
	moveq	#5,r3			; depth, walls 1024); P shifts 16, not 12
	div	r3,r2
	move	r2,r3
	shlq	#16,r3
	or	r4,r3
	store	r3,(r14+PL_SHADE)
	; panning
	movei	#64,r2
	add	r1,r2
	load	(r2),r10		; cxpan cypan fxpan fypan
	cmpq	#0,r0
	jr	eq,t_l9
	nop
	shlq	#16,r10
t_l9:
	; the texture's axes and origin
	movei	#S_CFRAME,r2
	cmpq	#0,r0
	jr	eq,t_l10
	nop
	movei	#S_FFRAME,r2
t_l10:
	add	r1,r2
	load	(r2),r11		; U
	addq	#4,r2
	load	(r2),r12		; V
	addq	#4,r2
	load	(r2),r13		; Ox
	addq	#4,r2
	load	(r2),r3			; Oy
	AXIS	r11
	; U0 = (cam - O).U << (16 - shift) + xpanning << (log2w + 8)
	moveq	#16,r2
	sub	r9,r2
	neg	r2
	sh	r2,r4
	move	r10,r2
	shrq	#24,r2
	load	(r15+T_LW),r7
	addq	#8,r7
	neg	r7
	sh	r7,r2
	add	r2,r4
	store	r4,(r14+PL_U0)
	store	r5,(r14+PL_FU)
	store	r6,(r14+PL_RU)
	AXIS	r12
	moveq	#16,r2
	sub	r9,r2
	neg	r2
	sh	r2,r4
	move	r10,r2
	shlq	#8,r2
	shrq	#24,r2
	load	(r15+T_LH),r7
	addq	#8,r7
	neg	r7
	sh	r7,r2
	add	r2,r4
	store	r4,(r14+PL_V0)
	store	r5,(r14+PL_FV)
	store	r6,(r14+PL_RV)
	; a slope: P draws it pixel by pixel from the plane through the first
	; wall's line: its height under the camera (not clamped), heinum, and the
	; wall's normal against the view
	move	r1,r2
	addq	#28,r2
	load	(r2),r4			; ceiling heinum << 16 | floor heinum
	cmpq	#0,r0
	jr	ne,t_s1
	nop
	sharq	#16,r4
	jr	t,t_s2
	nop
t_s1:
	shlq	#16,r4
	sharq	#16,r4
t_s2:
	store	r4,(r14+PL_HEI)
	moveq	#0,r5
	moveq	#0,r6
	movei	#t_s3,r30
	cmpq	#0,r4
	jump	eq,(r30)		; flat
	nop
	move	r4,r9			; heinum
	load	(r1),r2			; wallptr << 16 | wallnum
	sharq	#16,r2
	shlq	#5,r2
	movei	#WALL,r3
	add	r3,r2			; the first wall
	load	(r2),r13		; its first point
	addq	#4,r2
	load	(r2),r3
	addq	#20,r2
	load	(r2),r11		; xpan ypan nx
	shlq	#16,r11
	addq	#4,r2
	load	(r2),r12		; ny sect
	shrq	#16,r12
	or	r12,r11			; nx << 16 | ny
	AXIS	r11			; r4 = (cam - P1).n, r5 = n.forward, r6 = n.right
	move	r4,r7			; z + d * heinum >> 8
	sharq	#8,r7
	imult	r9,r7
	shlq	#24,r4
	shrq	#24,r4
	imult	r9,r4
	sharq	#8,r4
	add	r4,r7
	move	r1,r2
	addq	#4,r2
	cmpq	#0,r0
	jr	eq,t_s4
	nop
	addq	#4,r2
t_s4:
	load	(r2),r3
	add	r7,r3
	sub	r28,r3
	sharq	#4,r3
	store	r3,(r14+PL_H)		; against the eye, under the camera
	load	(r14),r3
	bset	#0,r3
	store	r3,(r14)		; sloped
t_s3:
	store	r5,(r14+PL_NF)
	store	r6,(r14+PL_NR)
	movei	#PLANE_LONGS*4,r2
	add	r2,r17
	jump	t,(r29)
	nop
