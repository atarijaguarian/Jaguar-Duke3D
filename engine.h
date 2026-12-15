/* engine.h - the renderer's memory layout and record formats, shared by
 * duke.c (68000), ref.c (the host-side reference renderer) and, by hand, the
 * GPU overlays (gpu_*.s: keep the numbers there in step).
 *
 * The frame, all on the GPU, in three overlays:
 *   T  traverse: sectors front to back from the camera's, through portals
 *      (each visit has a window of screen columns); walls into view space,
 *      culled, near-clipped, projected -> SEG records (CMDS) and the visit's
 *      floor/ceiling -> PLANE records (PLANES)
 *   W  walls: each SEG column by column (the visit's nearest wall wins a
 *      column; its ceiling and floor rows go to the visit's plane buffer;
 *      sky drawn straight away); clip rows per column in GPU RAM
 *   P  planes: each PLANE's rows from its plane buffer -> spans, textured
 *
 * Screen: COLS = 160 columns of 2 pixels (each stored as one 16-bit word),
 * ROWS = 200 rows, 8 bits a pixel, 320 bytes a row.
 */
#ifndef ENGINE_H
#define ENGINE_H

#define COLS   160
#define ROWS   166                      /* the 3D view, above the status bar (34 rows) */
#define VIEW_MID 83                     /* its middle row: the horizon looking ahead, the crosshair */
#define PITCH  160                      /* one byte a column: the OP's wide pixels (VMODE PWIDTH 8) double it */
#define FY     160                      /* rows per unit of Z/Z (Build's own at 320 x 200: was 192, 1.2x taller) */
#define NEARZ  4                        /* (16 left doorways empty: a portal can be inches away) */

/* ?? DRAM ?? */
#define DATA_BASE 0x820000u /* (cart) */             /* data.bin in the cartridge */
#define FB0    0x100000u                /* three screens, 64000 bytes each */
#define FB1    0x110000u
#define FB2    0x120000u
#define CMDS   0x0D0000u                /* T -> W: VISIT and SEG records (to $0EFFFF) */
#define CMDS_END 0x0EFF00u
#define PLANES 0x0F0000u                /* T -> P: PLANE records (to $0FFFFF) */
#define PLANES_END 0x0FFF00u
#define PLANEBUF 0x020000u              /* per visit: COLS x 8 bytes, MAXVISITS of them (to $06FFFF; at $130000 they ran into the map and the mailboxes) */
#define PB_SIZE (COLS * 8)
#define WCACHE 0x070000u                /* V: per wall per frame (32 bytes): frame, c1 << 16 | c2, xas zas, dxs dz, shift (to $07FFFF) */
#define RUNS   0x0A0000u                /* V -> T: visits and runs of columns one wall owns (to $0BFEFF) */
#define RUNS_END 0x0BFE00u
#define MAXVISITS 256
#define MAXPERSECT 24                   /* visits of one sector a frame (a safety net) */
#define SECT   0x160000u                /* the map, copied from the cartridge (40 KB) */
#define WALL   0x16A000u
#define SLOPE  0x17A000u                /* to $17DC80 */
#define VCACHE 0x180000u                /* per wall: X, Z, frame stamp (12 bytes) */
#define VQUEUE 0x188000u                /* T's visit queue: 16 bytes each */
#define SPANST 0x18C000u                /* P: the span start column of each row (longs) */
#define HOLES  0x18D000u                /* W -> S: per column, the rows nothing drew (top << 24 | bottom << 16) */
#define SECVIS 0x190000u                /* T: per sector, frame << 16 | its latest visit */
#define CHAIN  0x198000u                /* W -> S: per column (CH_MAX longs): [0] entries, then each
                                           visit through it, near to far: the rows open when the
                                           visit began and its wall's depth (as the plane buffer's
                                           second long). S draws a sprite in the first one whose
                                           wall lies behind it (Build's clipping: any sector) */
#define CH_MAX 32
#define SPRITES 0x1B0000u               /* the sprite list, 48 bytes each (the game may move them) */
#define VNV    0x17F060u                /* V -> S: visits queued */
#define MAXSPR  64
#define CAM    0x17F080u                /* the camera block (68000 -> GPU), 16 longs */

/* sector record (128 bytes) */
#define S_WALLPTR 0
#define S_WALLNUM 2
#define S_CEILZ   4
#define S_FLOORZ  8
#define S_CPIC    12
#define S_FPIC    14
#define S_CSHADE  16
#define S_FSHADE  17
#define S_CSTAT   18
#define S_FSTAT   19
#define S_LOTAG   20
#define S_HITAG   22
#define S_VIS     24
#define S_CHEI    28
#define S_FHEI    30
#define S_CFRAME  32                    /* Ux Uy Vx Vy (Q14 shorts), Ox Oy (longs) */
#define S_FFRAME  48
#define S_CXPAN   64
#define S_CYPAN   65
#define S_FXPAN   66
#define S_FYPAN   67
#define S_DMIN    88                    /* its corners' nearest and farthest distance from */
#define S_DMAX    92                    /*   its first wall's line (slopes: T clamps the camera's) */
#define SECT_SIZE 128

/* wall record (32 bytes) */
#define W_X       0
#define W_Y       4
#define W_POINT2  8
#define W_NEXTWALL 10
#define W_NEXTSECT 12
#define W_CSTAT   14
#define W_PIC     16
#define W_OVERPIC 18
#define W_SHADE   20
#define W_PAL     21
#define W_XREP    22
#define W_YREP    23
#define W_XPAN    24
#define W_YPAN    25
#define W_NX      26                    /* unit normal into the sector, Q14 */
#define W_NY      28
#define W_SECT    30
#define WALL_SIZE 32

/* the camera block, longs */
#define C_X      0
#define C_Y      1
#define C_Z      2                      /* the eye */
#define C_COS    3                      /* Q14 */
#define C_SIN    4
#define C_HOR    5                      /* the horizon row (the eye's height lies between rows HOR-1 and HOR) */
#define C_SECT   6
#define C_FB     7                      /* the screen to draw */
#define C_ANG    8                      /* 0..2047 */
#define C_SKYADDR 9                     /* the sky picture */
#define C_TILES  10                     /* the tile table */
#define C_FRAME  11                     /* the frame number (vertex cache stamp) */
#define C_SKYV0  12
#define C_NSECT  13                     /* sectors in the map (T checks its queue) */
#define C_SPR    14                     /* the sprite list (DRAM) */
#define C_NSPR   15                     /* and its length */
#define C_LONGS  16

/* SEG record, longs (T -> W) */
#define R_SEG   1
#define R_VISIT 2
#define R_END   0
#define SF_PORTAL 1                     /* flags (long 0, low byte) */
#define SF_UPPER  2                     /* draw the upper wall */
#define SF_LOWER  4                     /* draw the lower wall */
#define SF_CSKY   8                     /* the sector's ceiling is sky */
#define SF_FSKY   16
#define SG_TYPE   0                     /* R_SEG << 24 | flags */
#define SG_X12    1                     /* x1 << 16 | x2, inclusive */
#define SG_WALL   2
#define SG_TN     3                     /* t = tn/td along Pa..Pb at column x1 */
#define SG_DTN    4
#define SG_TD     5
#define SG_DTD    6
#define SG_ZA     7                     /* Za (scaled), Zb - Za, the scale shift */
#define SG_DZ     8
#define SG_SHIFT  9
#define SG_UA     10                    /* u x 16 at Pa (panning in), and its change to Pb */
#define SG_DU     11
#define SG_HC     12                    /* heights against the eye (xy units) at Pa, and their change: */
#define SG_DHC    13                    /*   own ceiling, own floor, next ceiling, next floor */
#define SG_HF     14
#define SG_DHF    15
#define SG_HNC    16
#define SG_DHNC   17
#define SG_HNF    18
#define SG_DHNF   19
#define SG_VIS    20                    /* the sector's visibility factor (16 = normal) */
#define SG_PARTA  21                    /* the upper (or whole) wall: */
#define SG_PARTB  25                    /* the lower wall */
#define PT_ADDR   0                     /*   picture */
#define PT_SIZE   1                     /*   log2h << 16 | wmask */
#define PT_VREF   2                     /*   v at the eye's height, 16.16 texels */
#define PT_VSC    3                     /*   yrepeat (negative: flipped) << 16 | shade & 0xFFFF */
#define SEG_LONGS 29

/* VISIT record */
#define VI_TYPE   0                     /* R_VISIT << 24 */
#define VI_X12    1
#define VI_PB     2                     /* its plane buffer */
#define VI_PPB    3                     /* the parent visit's plane buffer (0: none) */
#define VI_PWALL  4                     /* the parent's portal wall */
#define VISIT_LONGS 5

/* PLANE record (T -> P) */
#define PL_PB     0                     /* plane buffer | 0 (ceiling) or 2 (floor) | 1 if sloped */
#define PL_X12    1
#define PL_H      2                     /* height against the eye (xy units, signed); sloped: the
                                           plane's height straight under/over the camera */
#define PL_ADDR   3
#define PL_SIZE   4                     /* log2h << 16 | log2w << 8 | texel shift (4, or 3 if smooshed) */
#define PL_U0     5                     /* (cam - O).U as 16.16 texels, panning in */
#define PL_FU     6                     /* forward.U, Q14 */
#define PL_RU     7                     /* right.U, Q14 */
#define PL_V0     8
#define PL_FV     9
#define PL_RV     10
#define PL_SHADE  11                    /* vis << 16 | shade & 0xFFFF */
#define PL_NF     12                    /* sloped: the first wall's normal . forward, Q14 */
#define PL_NR     13                    /*   . right, Q14 */
#define PL_HEI    14                    /*   heinum (z rises heinum / 256 per unit along the normal) */
#define PLANE_LONGS 15
/* A sloped plane is drawn column by column (P's p_slope, ref.c slope_col):
 * at row y of column x (t = 2x + 1 - COLS) its depth is
 *   Z = |H| * FY * 16 / |(y - hor) * 16 - hz16|,
 *   hz16 = ((HEI * Kn) >> 14) * 5 >> 3 (x FY / 256),  Kn = NF + NR * t / 160
 * (1/Z is linear down a column); its texel u = U0 + (Z * Ku) >> (shift - 2),
 * Ku = FU + RU * t / 160 (v likewise). */

/* plane buffer: per column 2 longs: ctop, cbot, ftop, fbot (bytes; bottoms
 * exclusive; empty when top >= bottom), then for the sprites: the rows open
 * when the visit began (top, bottom bytes) and its wall's depth there
 * (Z >> 3, 16 bits; 0: none) */

/* sprite record (48 bytes, assets.py) */
#define SP_X      0
#define SP_Y      4
#define SP_ZTOP   8                     /* z units */
#define SP_ZBOT   12
#define SP_ADDR   16                    /* its picture: column by column, 8 shade copies, see-through 255 */
#define SP_LH     20                    /* log2 of its padded height */
#define SP_FLAGS  21                    /* 1 wall-aligned, 2 x-flipped, 4 one-sided, 8 y-flipped */
#define SP_SHADE  22
#define SP_VIS    23                    /* its sector's visibility factor */
#define SP_W      24
#define SP_H      26
#define SP_LEFT   28                    /* along its axis: where it starts (world units, signed) */
#define SP_WIDTH  30                    /* and how far it goes */
#define SP_SECT   32
#define SP_AXX    34                    /* a wall sprite's axis (Q14); a face sprite uses the camera's right */
#define SP_AXY    36
#define SP_YREP   38
#define SP_PIC    40                    /* the game's: its picture number, lotag, hitag */
#define SP_LOTAG  42
#define SP_HITAG  44
#define SP_XREP   46                    /* xrepeat (byte) */
#define SP_CST    47                    /* 1 bullets hit it, 2 centred, 4 hidden (logic only), 8 blocks Duke */
#define SPR_SIZE  48

#endif
