; dsp.s - Jerry's DSP: the screen's keeper, the sound mixer and ((jsplit))
; overlay V a frame ahead of the GPU.
;
;     jas dsp.s --dsp --org 0xF1B000 -o dsp.bin --map dsp.map
;
; (jsplit) Two register banks:
;   * the I2S interrupt (bank 0, which the hardware selects for it), once a
;     sample at 10.9 kHz (SCLK 37): the mixer (r15-r29, plus r30/r31 which
;     the hardware uses) as before, then the screen's keeper (r0-r14), which
;     was the main loop: VMODE PWIDTH 4 for the status bar at SPLIT_HL
;     (waiting there inside the interrupt when it comes within 4 half-lines),
;     and at the top of every field (VC < TOP_HL) PWIDTH 8 for the view, a new
;     object list from the 68000 (LISTREQ) into LIVE and SHADOW, else SHADOW
;     -> LIVE (the OP spends a bitmap's height and data pointer as it draws
;     it), the CLUT if CLUT_REQ, FIELDS + 1 (the 68000's clock).
;   * the main loop (bank 1): idle until the 68000 puts a new stamp in VREQ,
;     then overlay V (dsp_v.s at $F1B700, made from gpu_v.s by mkdspv.py) for
;     the next frame's camera (JV_CAM); V ends at v_back, which stores the
;     stamp in JV_DONE (DRAM) for the 68000.
;
; Sounds (assets.py D_SOUND): n, then per sound [offset from the item, samples];
; each a stream of 4-bit IMA ADPCM nibbles (low nibble first) from predictor 0,
; index 0, at the mixer's rate. The 68000's queue (SNDQ, DRAM): [0] requests
; made so far, [1] the D_SOUND item's address, [4 + (n & 15)] request n:
; sound | volume (0-256) << 16. The mixer keeps how many it took (QTAIL).

VC		equ	$F00006
CLUT		equ	$F00400
D_FLAGS		equ	$F1A100
L_I2S		equ	$F1A148
SCLK		equ	$F1A150
SMODE		equ	$F1A154
D_I2SENA	equ	$00000020
D_I2SCLR	equ	10		; bit number
LISTREQ		equ	$0017F000	; 1: a new list is in STAGE
FIELDS		equ	$0017F004
CLUT_REQ	equ	$0017F008
LIVE		equ	$0017F100	; 32 longs: the 3D view, the pistol, STOP
SHADOW		equ	$0017F180	; 32 longs
STAGE		equ	$0017F200	; 32 longs, written by the 68000
CLUT_SH		equ	$0017F300
SNDQ		equ	$0017F500	; (audio) the 68000's sound requests
TOP_HL		equ	30
VMODE		equ	$F00028
VMODE_VIEW	equ	$0EC7		; PWIDTH 8: the 160-wide 3D view (each pixel two wide)
VMODE_BAR	equ	$06C7		; PWIDTH 4: the 320-wide status bar
SPLIT_HL	equ	414
BOTTOM_HL	equ	SPLIT_HL

NVOICE		equ	5			; (amb) 0 Duke, 1-3 effects in turn, 4 ambience
VOICES		equ	$F1CE00		; 5 x 8 longs: ptr, left, pred, index, phase, byte, vol, duck ((duck) 0/1: shift right)
QTAIL		equ	$F1CF00		; requests taken ((amb) past the 5th voice)
QNEXT		equ	$F1CF04		; the voice the next one gets (round robin)
STACK		equ	$F1CE00		; grows down, below VOICES
D_DIVCTRL	equ	$F1A11C
REGPAGE		equ	$4000		; D_FLAGS: register bank 1
VREQ		equ	$F1CF10		; (jsplit) the 68000's request stamp for V
VLAST		equ	$F1CF14		; the stamp being (or last) worked
JV_DONE		equ	$1BCA08		; DRAM: the stamp of the V finished (duke.c)
V_ENTRY		equ	$F1B700		; dsp_v.s's v_start

	.dsp
	.org	$F1B000

; ── interrupt vectors: 16 bytes each ──────────────────────────────────────
	movei	#start,r30		; 0: (the 68000 starts us here)
	jump	t,(r30)
	nop
	nop
	nop
	nop				; (16 bytes: vector 1 is at $F1B010)
	movei	#i2s_isr,r30		; 1: I2S, every sample
	jump	t,(r30)
	nop
	nop
	nop
	.org	$F1B060

; (jsplit) dsp_v.s ends here (its V_BACK, $F1B060): bank 1
v_back:
	movei	#VLAST,r0
	load	(r0),r1
	movei	#JV_DONE,r0
	store	r1,(r0)		; the 68000 waits for this stamp
	movei	#idle,r0
	jump	t,(r0)
	nop

start:
	movei	#D_FLAGS,r0
	moveq	#0,r1
	store	r1,(r0)			; bank 0, interrupts off
	movei	#D_DIVCTRL,r0
	store	r1,(r0)			; DIV: plain 32-bit integers (V divides as the GPU's)
	movei	#STACK,r31
	movei	#VOICES,r0		; silence
	moveq	#NVOICE*8/4,r1
	shlq	#2,r1
	moveq	#0,r2
st_clr:
	store	r2,(r0)
	addq	#4,r0
	subq	#1,r1
	jr	ne,st_clr
	nop
	movei	#SNDQ,r0
	load	(r0),r1			; requests already made: taken
	movei	#QTAIL,r0
	store	r1,(r0)
	addq	#4,r0
	moveq	#1,r3			; (dline) QNEXT: the effects' voices are 1-3; from 0 the first
	store	r3,(r0)			; effect after a boot took Duke's voice (the knuckle crack cut his line)
	movei	#SCLK,r0
	moveq	#31,r1
	addq	#6,r1			; 37: 26.59 MHz / 38 / 64 = 10.9 kHz (Duke's 11 kHz)
	store	r1,(r0)
	movei	#SMODE,r0
	moveq	#$15,r1			; INTERNAL | WSEN | FALLING
	store	r1,(r0)

	; the keeper's registers (bank 0, r0-r14: the interrupt's from now on)
	movei	#VC,r8
	movei	#$7FF,r9
	movei	#TOP_HL,r10
	movei	#SPLIT_HL,r11
	movei	#VMODE,r12
	movei	#VMODE_VIEW,r13
	movei	#VMODE_BAR,r14
	moveq	#1,r7			; waiting for the top of a field
	movei	#D_FLAGS,r0
	movei	#D_I2SENA|REGPAGE,r1
	store	r1,(r0)			; sound on; this loop in bank 1
	nop
	nop
	nop
	nop

; ── the main loop (bank 1): V on request ──
idle:
	movei	#VREQ,r0
	movei	#VLAST,r1
idle_poll:
	moveq	#31,r3
idle_pause:
	subq	#1,r3
	jr	ne,idle_pause
	nop
	load	(r0),r2
	load	(r1),r4
	cmp	r2,r4
	jr	eq,idle_poll
	nop
	store	r2,(r1)			; VLAST: the stamp v_back reports
	movei	#V_ENTRY,r0
	jump	t,(r0)
	nop


; ═════════════════════════ the mixer (r15-r29) ═════════════════════════
i2s_isr:
	movei	#D_FLAGS,r30
	load	(r30),r29		; first: the interrupted code's ALU flags

	; a new request: into the next voice (round robin)
	movei	#SNDQ,r18
	load	(r18),r19		; requests made
	movei	#QTAIL,r20
	load	(r20),r21		; taken
	movei	#q_none,r22
	cmp	r19,r21
	jump	eq,(r22)
	nop
	move	r21,r22
	shlq	#28,r22
	shrq	#26,r22			; (taken & 15) * 4
	add	r18,r22
	addq	#16,r22
	load	(r22),r23		; sound | volume << 16
	addq	#1,r21
	store	r21,(r20)
	move	r20,r26
	addq	#4,r26			; QNEXT
	load	(r26),r24		; (mix) the voice: 1-3 in turn; a request with bit 31
	move	r24,r25			; set (Duke's own voice) always gets voice 0
	addq	#1,r25
	cmpq	#4,r25
	jr	ne,q_rr
	nop
	moveq	#1,r25
q_rr:
	btst	#30,r23			; (amb) bit 30: the ambience voice (4)
	jr	eq,q_n30
	nop
	move	r24,r25			; QNEXT not moved
	moveq	#4,r24
q_n30:
	btst	#31,r23
	jr	eq,q_norm
	nop
	move	r24,r25			; Duke: QNEXT not moved,
	moveq	#0,r24			; voice 0
q_norm:
	store	r25,(r26)
	shlq	#5,r24			; 32 bytes a voice
	movei	#VOICES,r15
	add	r24,r15
	move	r23,r24
	shlq	#16,r24
	shrq	#13,r24			; sound * 8
	move	r18,r25
	addq	#4,r25
	load	(r25),r25		; D_SOUND
	move	r25,r26
	addq	#4,r26
	add	r24,r26
	load	(r26),r27		; its offset
	addq	#4,r26
	load	(r26),r28		; its samples
	add	r25,r27
	moveq	#0,r19
	store	r19,(r15+1)		; (silent while it is set up)
	store	r27,(r15)		; ptr
	store	r19,(r15+2)		; predictor
	store	r19,(r15+3)		; index
	store	r19,(r15+4)		; phase
	shlq	#2,r23			; (mix) bits 31 ((amb) and 30) off
	shrq	#18,r23
	store	r23,(r15+6)		; volume
	move	r28,r28
	store	r28,(r15+1)		; samples: it plays
q_none:

	movei	#VOICES,r15
	load	(r15+1),r18		; (duck) Duke's voice (0) playing: voices 1-4 ((level) at a quarter: he stays on top)
	moveq	#0,r19
	store	r19,(r15+7)
	cmpq	#0,r18
	jr	eq,dk_set
	nop
	moveq	#2,r19
dk_set:
	store	r19,(r15+15)
	store	r19,(r15+23)
	store	r19,(r15+31)
	movei	#VOICES+4*32+28,r20	; (amb) the ambience voice too
	store	r19,(r20)
	moveq	#0,r16			; mix
	moveq	#NVOICE,r17
v_loop:
	load	(r15+1),r18		; samples left
	movei	#v_next,r25
	cmpq	#0,r18
	jump	eq,(r25)
	nop
	subq	#1,r18
	store	r18,(r15+1)
	load	(r15+4),r19		; phase: 0 low nibble of a new byte, 1 its high
	cmpq	#0,r19
	jr	ne,v_hi
	nop
	load	(r15),r21
	loadb	(r21),r20		; the next byte (the cartridge)
	move	r20,r20
	store	r20,(r15+5)
	move	r20,r22			; low nibble
	moveq	#1,r19
	jr	t,v_have
	nop
v_hi:
	load	(r15+5),r22
	shrq	#4,r22			; high nibble
	load	(r15),r21
	addq	#1,r21
	store	r21,(r15)
	moveq	#0,r19
v_have:
	store	r19,(r15+4)
	shlq	#28,r22
	shrq	#28,r22			; n
	load	(r15+3),r23		; index
	move	r23,r24
	shlq	#2,r24
	movei	#steptab,r25
	add	r25,r24
	load	(r24),r24		; step
	move	r24,r25
	shrq	#3,r25			; diff = step / 8
	btst	#2,r22
	jr	eq,v_b1
	move	r24,r26
	add	r24,r25			; + step
v_b1:
	btst	#1,r22
	jr	eq,v_b0
	shrq	#1,r26
	add	r26,r25			; + step / 2
v_b0:
	btst	#0,r22
	jr	eq,v_bs
	shrq	#1,r26
	add	r26,r25			; + step / 4
v_bs:
	load	(r15+2),r26		; predictor
	btst	#3,r22
	jr	eq,v_add
	nop
	neg	r25
v_add:
	add	r25,r26
	movei	#32767,r27
	cmp	r27,r26
	jr	mi,v_c1
	nop
	move	r27,r26
v_c1:
	not	r27			; -32768
	cmp	r27,r26
	jr	pl,v_c2
	nop
	move	r27,r26
v_c2:
	store	r26,(r15+2)
	move	r22,r27			; index + idxtab[n & 7]
	shlq	#29,r27
	shrq	#27,r27
	movei	#idxtab,r28
	add	r28,r27
	load	(r27),r27
	add	r27,r23
	jr	pl,v_i1
	nop
	moveq	#0,r23
v_i1:
	movei	#88,r27
	cmp	r27,r23
	jr	mi,v_i2
	nop
	move	r27,r23
v_i2:
	store	r23,(r15+3)
	load	(r15+6),r27		; volume ((snd) bit 13, the request's bit 29: Duke's own weapon, never ducked)
	move	r27,r28
	bclr	#13,r27
	imult	r27,r26
	sharq	#8,r26
	btst	#13,r28
	jr	ne,v_nodk
	nop
	load	(r15+7),r27		; (duck)
	sha	r27,r26
v_nodk:
	add	r26,r16
v_next:
	addq	#32,r15
	subq	#1,r17
	movei	#v_loop,r25
	jump	ne,(r25)
	nop

	sharq	#1,r16			; half: 4 full-scale voices, room before the clip
	movei	#32767,r18		; the mix to 16 bits
	cmp	r18,r16
	jr	mi,m_lo
	nop
	move	r18,r16
m_lo:
	not	r18
	cmp	r18,r16
	jr	pl,m_out
	nop
	move	r18,r16
m_out:
	movei	#L_I2S,r18
	store	r16,(r18)		; left
	addq	#4,r18
	store	r16,(r18)		; right

	; (jsplit) the screen's keeper (r0-r14), once the sample is out
	loadw	(r8),r0
	and	r9,r0
	movei	#k_top,r1
	or	r7,r7
	jump	ne,(r1)			; state 1: waiting for the top of a field
	nop
	movei	#k_split,r2
	cmp	r11,r0			; state 0: vc - split
	jump	pl,(r2)
	nop
	move	r11,r1
	subq	#4,r1
	cmp	r1,r0			; within 4 half-lines: wait for it here
	movei	#k_end,r2
	jump	mi,(r2)
	nop
k_spin:
	moveq	#20,r1
k_sp:
	subq	#1,r1
	jr	ne,k_sp
	nop
	loadw	(r8),r0
	and	r9,r0
	cmp	r11,r0
	jr	mi,k_spin
	nop
k_split:
	storew	r14,(r12)		; the status bar: PWIDTH 4 (320 wide)
	moveq	#1,r7
	movei	#k_end,r2
	jump	t,(r2)
	nop
k_top:
	cmp	r10,r0			; vc - top
	movei	#k_end,r2
	jump	pl,(r2)
	nop
	storew	r13,(r12)		; the 3D view: PWIDTH 8 (160 wide pixels)
	movei	#LISTREQ,r1
	load	(r1),r5
	or	r5,r5
	movei	#k_old,r6
	jump	eq,(r6)
	nop
	movei	#STAGE,r1
	movei	#LIVE,r2
	movei	#SHADOW,r3
	movei	#32,r4
k_new:
	load	(r1),r6
	addq	#4,r1
	store	r6,(r2)
	addq	#4,r2
	store	r6,(r3)
	subq	#1,r4
	jr	ne,k_new
	addq	#4,r3
	moveq	#0,r5
	movei	#LISTREQ,r1
	store	r5,(r1)
	movei	#k_clut,r6
	jump	t,(r6)
	nop
k_old:
	movei	#SHADOW,r1
	movei	#LIVE,r2
	movei	#32,r3
k_copy:
	load	(r1),r4
	addq	#4,r1
	store	r4,(r2)
	subq	#1,r3
	jr	ne,k_copy
	addq	#4,r2
k_clut:
	movei	#CLUT_REQ,r6
	load	(r6),r5
	movei	#k_fields,r4
	or	r5,r5
	jump	eq,(r4)
	nop
	movei	#CLUT_SH,r1
	movei	#CLUT,r2
	movei	#256,r3
k_cl:
	loadw	(r1),r4
	addq	#2,r1
	storew	r4,(r2)
	subq	#1,r3
	jr	ne,k_cl
	addq	#2,r2
	moveq	#0,r5
	store	r5,(r6)
k_fields:
	movei	#FIELDS,r5
	load	(r5),r6
	addq	#1,r6
	store	r6,(r5)
	moveq	#0,r7			; waiting for the split
k_end:

	; Return. The flags go back LAST, in the jump's delay slot (risport_v12)
	bclr	#3,r29			; IMASK off
	bset	#D_I2SCLR,r29		; and this interrupt's latch
	load	(r31),r28
	addq	#2,r28			; past the interrupted instruction
	addq	#4,r31
	jump	t,(r28)
	store	r29,(r30)		; (delay slot) flags back: Z/N/C, IMASK clear

	.long
steptab:
	.long	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45
	.long	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307
	.long	337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066
	.long	2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899
	.long	15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
idxtab:
	.long	$FFFFFFFF, $FFFFFFFF, $FFFFFFFF, $FFFFFFFF, 2, 4, 6, 8
dsp_end:
