; gpu_nv.s - (jsplit) the stand-in for overlay V on a frame whose visits
; Jerry already worked out (dsp_v.s, a frame ahead): straight on to T.
; duke.c points OVTAB[0] at it (or at gpu_v.s when the GPU must do V).
;
;     jas gpu_nv.s --gpu --org 0xF03100 -o gpu_nv.bin --map gpu_nv.map

	.include "gpu_defs.inc"
	.include "gpu_core.inc"

	.gpu
	.org	OVL

nv_start:
	movei	#next_phase,r30
	jump	t,(r30)
	nop
	nop
