#!/usr/bin/env python3
# mkdspv.py - (jsplit) dsp_v.s from gpu_v.s: overlay V as Jerry's program, run
# by dsp.s's main loop (register bank 1, the I2S interrupt in bank 0) a frame
# ahead of the GPU. The same instructions; only these change:
#   VOPEN, VBEST, VV       -> DSP RAM ($F1C000, $F1C400, $F1C700)
#   CAM                    -> JV_CAM, the 68000's copy of the NEXT frame's camera
#   VNV                    -> JV_VNV (the 68000 copies it to VNV before G_GO:
#                             S of the frame being drawn still reads VNV)
#   SPANST (V's pad stores, -> JV_PAD (P uses SPANST meanwhile)
#    which only space out
#    DRAM stores)
#   next_phase (the end)   -> V_BACK in dsp.s ($F1B060): done, back to idle
# RUNS, VQUEUE and WCACHE stay: T (their only GPU reader) has finished with
# them before the 68000 starts Jerry (GPU phase >= 3), and the 68000's
# things_to_gpu has read VQUEUE by then too.
#
#     python3 mkdspv.py gpu_v.s dsp_v.s
import re
import sys

src = open(sys.argv[1]).read()

HEAD = """; dsp_v.s - (jsplit) MADE BY mkdspv.py FROM gpu_v.s: do not edit.
; Overlay V run by Jerry's DSP a frame ahead (dsp.s jumps to v_start, the
; first instruction, at $F1B700; it ends at V_BACK).

	.include "gpu_defs.inc"

JV_PAD		equ	$1BC800		; V's spacing stores (SPANST on the GPU)
JV_CAM		equ	$1BC900		; the next frame's camera (duke.c)
JV_VNV		equ	$1BCA0C		; the visit count (duke.c copies it to VNV)
V_BACK		equ	$F1B060		; dsp.s: the done flag, then idle

	.dsp
	.org	$F1B700

"""

body = src
reps = [
    (r'^\s*\.include\s+"gpu_defs\.inc"\s*$', ''),
    (r'^\s*\.include\s+"gpu_core\.inc"\s*$', ''),
    (r'^\s*\.gpu\s*$', ''),
    (r'^\s*\.org\s+OVL\s*$', ''),
    (r'^VOPEN\s+equ\s+\$F03B00', 'VOPEN\t\tequ\t$F1C000'),
    (r'^VBEST\s+equ\s+\$F03D80', 'VBEST\t\tequ\t$F1C400'),
    (r'^VV\s+equ\s+\$F03A80', 'VV\t\tequ\t$F1C700'),
]
for pat, new in reps:
    body, n = re.subn(pat, new, body, flags=re.M)
    if n != 1:
        sys.exit("mkdspv: %r matched %d times" % (pat, n))
for sym, new, want in [('SPANST', 'JV_PAD', 1), ('CAM', 'JV_CAM', 1), ('VNV', 'JV_VNV', 1),
                       ('next_phase', 'V_BACK', 1)]:
    body, n = re.subn(r'#%s\b' % sym, '#' + new, body)
    if n != want:
        sys.exit("mkdspv: #%s found %d times, not %d" % (sym, n, want))
if not re.search(r'^v_start:', body, flags=re.M):
    sys.exit("mkdspv: no v_start")
open(sys.argv[2], 'w').write(HEAD + body)
