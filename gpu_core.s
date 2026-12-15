; gpu_core.s - the GPU's resident part: waits for a frame, then runs the
; five overlays V, T, W, P, S (gpu_v.s, gpu_t.s, gpu_w.s, gpu_p.s, gpu_s.s) in turn, each
; copied from DRAM into OVL. An overlay ends by jumping to next_phase.
;
;     jas gpu_core.s --gpu --org 0xF03000 -o gpu_core.bin --map gpu_core.map
;
; The 68000 fills OVTAB (the overlays' DRAM addresses and sizes) before it
; starts the GPU, then puts a new frame number in G_GO (after filling the
; camera block). G_DONE gets the number when the frame is drawn. Only the
; 68000 writes G_GO and only the GPU writes G_DONE (a load straight after a
; store to the same DRAM word can return the old value on silicon).

	.include "gpu_defs.inc"

	.gpu
	.org	CORE

start:
	movei	#G_FLAGS,r0
	moveq	#0,r1
	store	r1,(r0)			; bank 0, interrupts off
	movei	#G_DIVCTRL,r0
	moveq	#0,r1
	store	r1,(r0)			; DIV: plain 32-bit integers (dividends kept in range;
					; jagemu's 16.16 mode is wider than silicon may be)
	movei	#CORE_VARS,r0
	moveq	#0,r1
	store	r1,(r0)			; the last frame done

idle:
	movei	#G_GO,r20
	movei	#CORE_VARS,r14
	load	(r14),r21
idle_poll:
	moveq	#31,r1
idle_pause:
	subq	#1,r1
	jr	ne,idle_pause
	nop
	load	(r20),r0
	cmp	r21,r0
	jr	eq,idle_poll
	nop
	store	r0,(r14)		; this frame
	moveq	#0,r1
	store	r1,(r14+1)		; phase 0: T

; ── the next overlay in (an overlay jumps here when it is done) ──
next_phase:
	movei	#CORE_VARS,r14
	load	(r14+1),r1		; phase
	; when it started, for timing: FIELDS << 16 | VC, at PTIME + phase * 4
	movei	#$0017F004,r2
	load	(r2),r3
	shlq	#16,r3
	movei	#$F00006,r2
	loadw	(r2),r4
	or	r4,r3
	move	r1,r2
	shlq	#2,r2
	movei	#PTIME,r4
	add	r4,r2
	store	r3,(r2)
	movei	#frame_done,r2
	cmpq	#5,r1
	jump	eq,(r2)
	nop
	move	r1,r2
	shlq	#3,r2
	movei	#OVTAB,r3
	add	r3,r2
	load	(r2),r4			; DRAM address
	addq	#4,r2
	load	(r2),r5			; longs
	addq	#1,r1
	store	r1,(r14+1)
	movei	#OVL,r6
	move	r6,r7
ovl_copy:
	load	(r4),r8
	addq	#4,r4
	store	r8,(r6)
	addq	#4,r6
	subq	#1,r5
	jr	ne,ovl_copy
	nop
	jump	t,(r7)
	nop

frame_done:
	move	r3,r9			; (the end time, just stored: not read back)
	movei	#PTIME,r1		; this frame's times, together, for a reader
	movei	#PTIME2,r2
	moveq	#5,r3
ft_copy:
	load	(r1),r4
	addq	#4,r1
	store	r4,(r2)
	subq	#1,r3
	jr	ne,ft_copy
	addq	#4,r2
	store	r9,(r2)
	load	(r14),r0
	movei	#G_DONE,r1
	store	r0,(r1)
	movei	#idle,r0
	jump	t,(r0)
	nop
