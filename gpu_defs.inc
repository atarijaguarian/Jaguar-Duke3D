; gpu_defs.inc - addresses and record layouts for the GPU code (engine.h's,
; keep in step).

G_FLAGS		equ	$F02100
G_DIVCTRL	equ	$F0211C
G_GO		equ	$0017F010	; the 68000's frame number: draw it
G_DONE		equ	$0017F028	; the last frame number drawn
OVTAB		equ	$0017F030	; V, T, W, P overlays: (DRAM address, longs) each (to $17F04F)
CAM		equ	$0017F080	; the camera block (32 longs)

; GPU RAM
CORE		equ	$F03000
CORE_VARS	equ	$F030F0		; 4 longs: frame, phase
OVL		equ	$F03100		; the overlays load here
W_CLIP		equ	$F03B00		; W: per column: cur top, cur bottom, pending top, pending bottom (bytes)
W_KEYS		equ	$F03D80		; W: per column: the visit's nearest wall so far, (Z << 12) | wall
TV		equ	$F03F00		; T's and P's variables (64 longs)
WV		equ	$F03A80		; W's variables (32 longs, below W_CLIP)

COLS		equ	160
ROWS		equ	166		; the 3D view, above the status bar
PITCH		equ	160		; one byte a column (wide pixels, VMODE PWIDTH 8)
FY		equ	160
NEARZ		equ	4
MAXVISITS	equ	256
MAXPERSECT	equ	24		; visits of one sector a frame (a safety net)

; DRAM
CMDS		equ	$0D0000
CMDS_END	equ	$0EFF00
PLANES		equ	$0F0000
RUNS		equ	$0A0000		; V -> T: visits and runs of columns one wall owns
PLANEBUF	equ	$020000		; to $06FFFF (MAXVISITS x PB_SIZE)
PB_SIZE		equ	1280
SECT		equ	$160000
WALL		equ	$16A000
SLOPE		equ	$17A000
VQUEUE		equ	$188000
SPANST		equ	$18C000
HOLES		equ	$18D000		; W -> S: per column, rows nothing drew (top << 24 | bottom << 16)
SECVIS		equ	$190000		; per sector: frame << 16 | its latest visit
CHAIN		equ	$198000		; W -> S: per column 32 longs: [0] n, then each visit through it, near to far
CH_MAX		equ	32
VNV		equ	$0017F060	; V -> S: visits queued
PTIME		equ	$0017F064	; phase start times (6 longs, to $17F07B): FIELDS << 16 | VC
PTIME2		equ	$0018BF00	; the last whole frame's

; camera block, longs
C_X		equ	0
C_Y		equ	1
C_Z		equ	2
C_COS		equ	3
C_SIN		equ	4
C_HOR		equ	5
C_SECT		equ	6
C_FB		equ	7
C_ANG		equ	8
C_SKYADDR	equ	9
C_TILES		equ	10
C_FRAME		equ	11
C_SKYV0		equ	12
C_NSECT		equ	13
C_SPR		equ	14
C_NSPR		equ	15

; records
R_END		equ	0
R_SEG		equ	1
R_VISIT		equ	2
SF_PORTAL	equ	1
SF_UPPER	equ	2
SF_LOWER	equ	4
SF_CSKY		equ	8
SF_FSKY		equ	16
SG_TYPE		equ	0
SG_X12		equ	1
SG_WALL		equ	2
SG_TN		equ	3
SG_DTN		equ	4
SG_TD		equ	5
SG_DTD		equ	6
SG_ZA		equ	7
SG_DZ		equ	8
SG_SHIFT	equ	9
SG_UA		equ	10
SG_DU		equ	11
SG_HC		equ	12
SG_DHC		equ	13
SG_HF		equ	14
SG_DHF		equ	15
SG_HNC		equ	16
SG_DHNC		equ	17
SG_HNF		equ	18
SG_DHNF		equ	19
SG_VIS		equ	20
SG_PARTA	equ	21
SG_PARTB	equ	25
SEG_LONGS	equ	29
VISIT_LONGS	equ	5
PL_PB		equ	0
PL_X12		equ	1
PL_H		equ	2
PL_ADDR		equ	3
PL_SIZE		equ	4
PL_U0		equ	5
PL_FU		equ	6
PL_RU		equ	7
PL_V0		equ	8
PL_FV		equ	9
PL_RV		equ	10
PL_SHADE	equ	11
PL_NF		equ	12		; sloped (PL_PB bit 0): the first wall's normal . forward (Q14)
PL_NR		equ	13		;   . right
PL_HEI		equ	14		;   heinum
PLANE_LONGS	equ	15

; sector record (bytes)
S_CEILZ		equ	4
S_FLOORZ	equ	8
S_CFRAME	equ	32
S_FFRAME	equ	48
SECT_SIZE	equ	128
WALL_SIZE	equ	32

; \1 = \1 * \2 / 32768, \2 in 0..32767; \3, \4 scratch (\1 may be any 32-bit
; signed value below 2^31)
	.macro	MULF
	move	\1,\3
	sharq	#16,\3
	imult	\2,\3
	shlq	#1,\3
	move	\1,\4
	shlq	#16,\4
	shrq	#16,\4
	mult	\2,\4
	shrq	#15,\4
	add	\4,\3
	move	\3,\1
	.endm

; ── the Blitter (W draws wall and sky columns with it) ──
A1_BASE		equ	$F02200
A1_FLAGS	equ	$F02204
A1_PIXEL	equ	$F0220C
A1_FPIXEL	equ	$F02218
A1_INC		equ	$F0221C
A1_FINC		equ	$F02220
A2_BASE		equ	$F02224
A2_FLAGS	equ	$F02228
A2_PIXEL	equ	$F02230
B_CMD		equ	$F02238
B_COUNT		equ	$F0223C
BLIT_GUARD	equ	200000		; spins before giving up on a busy Blitter
A1_STEP		equ	$F02210
A1_FSTEP	equ	$F02214
A2_STEP		equ	$F02234
; Jaguar Doom's R_DrawTexture recipe (proven on hardware): a column is an
; OUTER loop of one-pixel rows; A1 (the picture column, x = v) moves by
; A1_STEP + A1_FSTEP each row (UPDA1 | UPDA1F), A2 by A2_STEP = +1 row
A1F_COL		equ	$00023818	; PIXEL8 | WID128 | XADD0
A2F_COLUMN	equ	$00023A18	; PIXEL8 | WID160 | XADD0
BCMD_COL	equ	$01800F01	; SRCEN | UPDA1F | UPDA1 | UPDA2 | DSTA2 | LFU_REPLACE
; S's sprite columns: BCMD_COL + DCOMPEN, B_PATD all 255: a source pixel of 255
; (see-through) leaves the screen alone (the console's self-test passed, 2026-11-21)
BCMD_SPR	equ	$09800F01
B_PATD		equ	$F02268		; 2 longs
; P's floor spans (Jaguar Doom's r_phase7): one row, A1 by A1_INC/A1_FINC a
; pixel (XADDINC, set per span with the picture's width), A2 +1 a pixel
A2F_SPAN	equ	$00013A18	; PIXEL8 | WID160 | XADDPIX
BCMD_SPAN	equ	$01800801	; SRCEN | DSTA2 | LFU_REPLACE
