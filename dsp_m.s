; dsp_m.s - (menu) Jerry during the difficulty menu: Grabbag (song.bin,
; xm2jag.py) mixed for the 68000's player (duke.c mus_*), and the screen's
; keeper as in dsp.s.
;
;     jas dsp_m.s --dsp --org 0xF1B000 -o dsp_m.bin --map dsp_m.map
;
; * the I2S interrupt (bank 0), once a sample at 16.0 kHz (SCLK 25): the next
;   sample from the ring (DRAM RING, 2048 longs, L << 16 | R) if the main loop
;   has written it (WRITTEN), else silence; PLAYED (DRAM) counts the ones out.
;   Then the screen's keeper (r0-r14), dsp.s's own code.
; * the main loop (bank 1): when the 68000's REQ (DRAM) is ahead of WRITTEN,
;   it mixes n samples (256 at most) of the NV voices (VTD in DRAM, copied
;   into VT: 8 longs each, written by the 68000 between requests: address of the next byte (0: silent), fraction
;   << 16, step's whole part, step's fraction << 16, end address, loop length
;   (0: one-shot, the voice stops at its end), left and right volume (0-4096))
;   into MIXBUF, each sample signed 8-bit from the cartridge, then the sums
;   >> MIXSH, saturated to 16 bits, into the ring at WRITTEN; WRITTEN += n,
;   also in DRAM (DONE), the voices' addresses and fractions back into VTD.
;   ref_mus.py does the same sums.

CLUT		equ	$F00400
VC		equ	$F00006
D_FLAGS		equ	$F1A100
L_I2S		equ	$F1A148
SCLK		equ	$F1A150
SMODE		equ	$F1A154
D_I2SENA	equ	$00000020
D_I2SCLR	equ	10		; bit number
LISTREQ		equ	$0017F000
FIELDS		equ	$0017F004
CLUT_REQ	equ	$0017F008
LIVE		equ	$0017F100
SHADOW		equ	$0017F180
STAGE		equ	$0017F200
CLUT_SH		equ	$0017F300
TOP_HL		equ	30
VMODE		equ	$F00028
VMODE_VIEW	equ	$06C7		; (mmain) the menus are 320 wide (PWIDTH 4) from the top, as the status bar
VMODE_BAR	equ	$06C7
SPLIT_HL	equ	414
D_DIVCTRL	equ	$F1A11C
REGPAGE		equ	$4000

MIXSH		equ	5		; ref_mus.py MIXSH
MIXBUF		equ	$F1C000		; 256 x (left, right) longs
VT		equ	$F1C800		; the voices, 8 longs each (copied in from VTD each request)
WRITTEN		equ	$F1CF08		; samples into the ring so far
STACK		equ	$F1CF80
PLAYED		equ	$00097000	; DRAM: samples out so far (duke.c MUS_PLAYED)
DONE		equ	$00097004	; (dram) DRAM: WRITTEN again, for the 68000 (duke.c MUS_DONE)
REQ		equ	$00097008	; (dram) DRAM: the samples the 68000 has asked for so far (MUS_REQ)
MNV_D		equ	$0009700C	; (dram) DRAM: voices (MUS_NVD)
VTD		equ	$00097100	; (dram) DRAM: the voices, 8 longs each, 32 at most (duke.c MVT)
MUS_CHUNK	equ	256
RING		equ	$00098000	; DRAM: 2048 longs (duke.c MUS_RING)

	.dsp
	.org	$F1B000

	movei	#start,r30		; 0
	jump	t,(r30)
	nop
	nop
	nop
	nop
	movei	#i2s_isr,r30		; 1: I2S, every sample
	jump	t,(r30)
	nop
	nop
	nop
	.org	$F1B060

start:
	movei	#D_FLAGS,r0
	moveq	#0,r1
	store	r1,(r0)			; bank 0, interrupts off
	movei	#STACK,r31
	movei	#WRITTEN,r22
	store	r1,(r22)
	moveq	#0,r20			; played
	movei	#RING,r21
	movei	#PLAYED,r23
	store	r1,(r23)
	movei	#DONE,r2
	store	r1,(r2)
	movei	#SCLK,r0
	moveq	#25,r1			; 26.59 MHz / 26 / 64 = 15.98 kHz
	store	r1,(r0)
	movei	#SMODE,r0
	moveq	#$15,r1			; INTERNAL | WSEN | FALLING
	store	r1,(r0)
	movei	#VC,r8			; the keeper's registers (as dsp.s)
	movei	#$7FF,r9
	movei	#TOP_HL,r10
	movei	#SPLIT_HL,r11
	movei	#VMODE,r12
	movei	#VMODE_VIEW,r13
	movei	#VMODE_BAR,r14
	moveq	#1,r7
	movei	#D_FLAGS,r0
	movei	#D_I2SENA|REGPAGE,r1
	store	r1,(r0)			; sound on; the main loop in bank 1
	nop
	nop
	nop
	nop

; ── the main loop (bank 1): mix on request ──
; (dram) Everything the 68000 and Jerry share is in DRAM: the 68000 writing
; into Jerry's RAM while he runs (the voices, the request) black-screened the
; console (mbox moved only the answer). REQ: the samples asked for so far;
; Jerry mixes REQ - WRITTEN (at most MUS_CHUNK, whatever he reads), copies
; the voices in from VTD first and their address and fraction back after.
m_poll:
	moveq	#31,r3
m_pause:
	subq	#1,r3
	jr	ne,m_pause
	nop
	movei	#REQ,r0
	load	(r0),r1			; samples asked for so far
	movei	#WRITTEN,r2
	load	(r2),r3
	sub	r3,r1			; n = asked - written
	jr	eq,m_poll
	nop
	jr	mi,m_poll		; (behind: never)
	nop
	movei	#MUS_CHUNK,r4
	cmp	r4,r1			; n - MUS_CHUNK
	jr	mi,m_n
	nop
	move	r4,r1			; at most MUS_CHUNK at a time
m_n:
	movei	#MNV_D,r5
	load	(r5),r13		; voices: 1 .. 32
	moveq	#31,r4
	addq	#1,r4
	cmp	r4,r13
	jr	mi,m_nv
	nop
	move	r4,r13
m_nv:
	cmpq	#0,r13
	jr	ne,m_nz
	nop
	moveq	#1,r13
m_nz:
	movei	#VTD,r4			; the voices from DRAM into VT
	movei	#VT,r5
	move	r13,r3
	shlq	#3,r3
m_cpv:
	load	(r4),r23
	addq	#4,r4
	store	r23,(r5)
	subq	#1,r3
	jr	ne,m_cpv
	addq	#4,r5
	movei	#MIXBUF,r2		; clear 2n longs
	move	r1,r3
	shlq	#1,r3
	moveq	#0,r4
m_clr:
	store	r4,(r2)
	subq	#1,r3
	jr	ne,m_clr
	addq	#4,r2
	movei	#VT,r14
	movei	#VTD,r26
	movei	#m_s,r21
	movei	#m_end,r22
	movei	#m_vnext,r20
m_voice:
	load	(r14),r6		; address
	cmpq	#0,r6
	jump	eq,(r20)
	nop
	load	(r14+1),r7		; fraction << 16
	load	(r14+2),r8		; step: whole
	load	(r14+3),r9		; step: fraction << 16
	load	(r14+4),r10		; end
	load	(r14+5),r11		; loop length
	load	(r14+6),r12		; left volume
	load	(r14+7),r15		; right volume
	movei	#MIXBUF,r16
	move	r1,r17
m_s:
	loadb	(r6),r18
	shlq	#24,r18
	sharq	#24,r18
	move	r18,r19
	imult	r12,r18
	imult	r15,r19
	load	(r16),r23
	add	r18,r23
	store	r23,(r16)
	addq	#4,r16
	load	(r16),r24
	add	r19,r24
	store	r24,(r16)
	addq	#4,r16
	add	r9,r7			; the fraction; its carry into the address
	addc	r8,r6
	cmp	r10,r6			; address - end
	jump	pl,(r22)		; at or past the end
	nop
m_cont:
	subq	#1,r17
	jump	ne,(r21)
	nop
	jr	t,m_store
	nop
m_end:
	cmpq	#0,r11
	jr	eq,m_off
	nop
	movei	#m_cont,r25
	jump	t,(r25)
	sub	r11,r6			; (delay slot) back by the loop
m_off:
	moveq	#0,r6			; one-shot: the voice stops
m_store:
	store	r6,(r26)		; back to DRAM: the address,
	move	r26,r27
	addq	#4,r27
	store	r7,(r27)		; the fraction
m_vnext:
	addq	#32,r14
	addq	#32,r26
	subq	#1,r13
	movei	#m_voice,r25
	jump	ne,(r25)
	nop

	movei	#MIXBUF,r16		; the sums into the ring
	movei	#WRITTEN,r2
	load	(r2),r3
	movei	#RING,r4
	move	r1,r17
	movei	#m_pk,r7
m_pk:
	load	(r16),r18
	addq	#4,r16
	load	(r16),r19
	addq	#4,r16
	sharq	#MIXSH,r18
	sat16s	r18
	sharq	#MIXSH,r19
	sat16s	r19
	shlq	#16,r18
	shlq	#16,r19
	shrq	#16,r19
	or	r19,r18
	move	r3,r5
	shlq	#21,r5
	shrq	#19,r5			; (written & 2047) * 4
	add	r4,r5
	store	r18,(r5)
	addq	#1,r3
	subq	#1,r17
	jump	ne,(r7)
	nop
	store	r3,(r2)			; WRITTEN (ours: the interrupt reads it)
	movei	#DONE,r5
	movei	#m_poll,r6
	jump	t,(r6)
	store	r3,(r5)			; (delay slot) DONE (DRAM): the 68000 waits for it


; ═════════ the interrupt: a sample from the ring, then the keeper ═════════
i2s_isr:
	movei	#D_FLAGS,r30
	load	(r30),r29		; first: the interrupted code's flags
	load	(r22),r24		; written
	moveq	#0,r25
	moveq	#0,r26
	cmp	r20,r24
	jr	eq,o_out		; nothing new: silence
	nop
	move	r20,r24
	shlq	#21,r24
	shrq	#19,r24
	add	r21,r24
	load	(r24),r25
	addq	#1,r20
	store	r20,(r23)		; PLAYED
	move	r25,r26
	sharq	#16,r25			; left
	shlq	#16,r26
	sharq	#16,r26			; right
o_out:
	movei	#L_I2S,r24
	store	r25,(r24)
	addq	#4,r24
	store	r26,(r24)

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

dsp_m_end:
