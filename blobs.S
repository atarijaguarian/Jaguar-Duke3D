| blobs.S - (gcc) the GPU core, its overlays and the DSP program, for duke.c
	.section .rodata
	.balign	4
	.globl	gpu_blob
	.globl	gpu_blob_end
gpu_blob:
	.incbin	"gpu_core.bin"
gpu_blob_end:
	.balign	4
	.globl	ovl_nv
	.globl	ovl_nv_end
ovl_nv:
	.incbin	"gpu_nv.bin"
ovl_nv_end:
	.balign	4
	.globl	ovl_v
	.globl	ovl_v_end
ovl_v:
	.incbin	"gpu_v.bin"
ovl_v_end:
	.balign	4
	.globl	ovl_t
	.globl	ovl_t_end
ovl_t:
	.incbin	"gpu_t.bin"
ovl_t_end:
	.balign	4
	.globl	ovl_w
	.globl	ovl_w_end
ovl_w:
	.incbin	"gpu_w.bin"
ovl_w_end:
	.balign	4
	.globl	ovl_p
	.globl	ovl_p_end
ovl_p:
	.incbin	"gpu_p.bin"
ovl_p_end:
	.balign	4
	.globl	ovl_s
	.globl	ovl_s_end
ovl_s:
	.incbin	"gpu_s.bin"
ovl_s_end:
