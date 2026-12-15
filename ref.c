/* ref.c - the host-side reference renderer (gcc, in WSL).
 *
 *   gcc -O2 -o ref ref.c && ./ref data.bin out.png [x y z ang hor]
 *
 * Emulates the Jaguar's address space in a byte array (big-endian), with
 * data.bin at DATA_BASE and the DRAM layout of engine.h, and runs the three
 * phases exactly as the GPU overlays do (gpu_t.s, gpu_w.s, gpu_p.s): the same
 * records, the same fixed-point maths, JRISC-style 16x16 multiplies and the
 * DIV unit's 16.16 mode. So its CMDS/PLANES can be compared with a dump from
 * jagemu, and its picture is the one the Jaguar should show.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "engine.h"

#include <setjmp.h>
static jmp_buf sweep_jmp;
static int sweeping;
static void fail(int line, const char *what)
{
    fprintf(stderr, "ref.c:%d: %s failed\n", line, what);
    if (sweeping) longjmp(sweep_jmp, 1);
    abort();
}
#define CHECK(c) do { if (!(c)) fail(__LINE__, #c); } while (0)

static uint8_t *mem;
static uint32_t rd32(uint32_t a) { return (uint32_t)mem[a] << 24 | mem[a + 1] << 16 | mem[a + 2] << 8 | mem[a + 3]; }
static int rd16s(uint32_t a) { return (int16_t)(mem[a] << 8 | mem[a + 1]); }
static int rd8s(uint32_t a) { return (int8_t)mem[a]; }
static int rd8(uint32_t a) { return mem[a]; }
static void wr32(uint32_t a, uint32_t v) { mem[a] = v >> 24; mem[a + 1] = v >> 16; mem[a + 2] = v >> 8; mem[a + 3] = v; }
static void wr16(uint32_t a, uint32_t v) { mem[a] = v >> 8; mem[a + 1] = v; }

/* ── the GPU's arithmetic ── */
static int32_t imult_(int32_t a, int32_t b, int line)
{
    if (!(a >= -32768 && a <= 32767 && b >= -32768 && b <= 32767)) {
        fprintf(stderr, "IMULT %d x %d: ", a, b);
        fail(line, "IMULT range");
    }
    return (int32_t)(int16_t)a * (int16_t)b;
}
#define IMULT(a, b) imult_((a), (b), __LINE__)
static uint32_t MULT(uint32_t a, uint32_t b) { return (a & 0xFFFF) * (b & 0xFFFF); }
static uint32_t DIV16(uint32_t n, uint32_t d)   /* G_DIVCTRL = 1: (n << 16) / d */
{
    uint64_t q;
    CHECK(d != 0);
    q = ((uint64_t)n << 16) / d;
    CHECK(q <= 0xFFFFFFFFu);
    return (uint32_t)q;
}
/* G_DIVCTRL = 0: unsigned 32-bit integers */
static uint32_t DIVI(uint32_t n, uint32_t d) { CHECK(d != 0); return n / d; }
/* (n << s) / d with d first brought under 16 bits (both halved together) */
static uint32_t FRAC(uint32_t n, uint32_t d, int s)
{
    while (d >= 65535) { n >>= 1; d >>= 1; }
    CHECK(((uint64_t)n << s) <= 0xFFFFFFFFu);
    return DIVI(n << s, d);
}
static int32_t SDIVI(int32_t n, int32_t d)     /* integer n / d, d > 0, by the 16.16 unit */
{
    uint32_t q;
    CHECK(d > 0 && d < 32768);
    q = DIVI((uint32_t)(n < 0 ? -n : n), (uint32_t)d);
    return n < 0 ? -(int32_t)q : (int32_t)q;
}
/* a * f / 32768 for 0 <= f <= 32767 (two multiplies on the GPU) */
static int32_t MULF(int32_t a, int32_t f)
{
    int32_t ah = a >> 16;
    uint32_t al = (uint32_t)a & 0xFFFF;
    return (IMULT(ah, f) << 1) + (int32_t)(MULT(al, f) >> 15);
}
/* exact a * b, |b| < 32768, the product fitting 32 bits */
static int32_t MULX(int32_t a, int32_t b)
{
    int64_t p = (int64_t)a * b;
    CHECK(b >= -32768 && b <= 32767);
    CHECK(p >= INT32_MIN && p <= INT32_MAX);
    return (int32_t)p;
}
static uint32_t MUL32(uint32_t a, uint32_t b) { return a * b; }   /* mod 2^32 */
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ── the camera ── */
static int cam_x, cam_y, cam_z, cs, sn, hor, frame, cam_ang, cam_sect;
static uint32_t fb, tiles, skyaddr;
/* (texcache) REFTEX: pixels drawn from each picture (by its address), summed over
 * every view (with REFSWEEP), printed at the end: what the texture cache keeps */
static int texstat, tex_n;
static uint32_t tex_a[4096];
static double tex_px[4096];
static void tex_hit(uint32_t a, int n)
{
    int k;
    if (!texstat || n <= 0) return;
    for (k = 0; k < tex_n; k++) if (tex_a[k] == a) { tex_px[k] += n; return; }
    if (tex_n < 4096) { tex_a[tex_n] = a; tex_px[tex_n++] = n; }
}
static void tex_print(void)
{
    int k;
    if (!texstat) return;
    for (k = 0; k < tex_n; k++) printf("tex %08X %.0f\n", tex_a[k], tex_px[k]);
}
static int sky_v0;

/* ════════════════════════════ T: traverse ════════════════════════════ */

static void vertex(int w, int *X, int *Z)
{
    uint32_t vc = VCACHE + (uint32_t)w * 12;
    uint32_t wa = WALL + (uint32_t)w * WALL_SIZE;
    int dx, dy;
    if ((int)rd32(vc + 8) == frame) {
        *X = (int)rd32(vc);
        *Z = (int)rd32(vc + 4);
        return;
    }
    dx = (int)rd32(wa + W_X) - cam_x;
    dy = (int)rd32(wa + W_Y) - cam_y;
    *X = ((IMULT(dy >> 2, cs) - IMULT(dx >> 2, sn)) >> 12) + ((IMULT(dy & 3, cs) - IMULT(dx & 3, sn)) >> 14);
    *Z = ((IMULT(dx >> 2, cs) + IMULT(dy >> 2, sn)) >> 12) + ((IMULT(dx & 3, cs) + IMULT(dy & 3, sn)) >> 14);
    wr32(vc, (uint32_t)*X);
    wr32(vc + 4, (uint32_t)*Z);
    wr32(vc + 8, (uint32_t)frame);
}

/* the camera's distance in front of a wall (its inside), world units */
static int wall_dist(int w)
{
    uint32_t wa = WALL + (uint32_t)w * WALL_SIZE;
    int dx = (int)rd32(wa + W_X) - cam_x, dy = (int)rd32(wa + W_Y) - cam_y;
    int nx = rd16s(wa + W_NX), ny = rd16s(wa + W_NY);
    if (getenv("REFDBG") && (dx > 131071 || dx < -131072 || dy > 131071 || dy < -131072))
        fprintf(stderr, "wall_dist: wall %d at %d,%d cam %d,%d\n", w, (int)rd32(wa), (int)rd32(wa + 4), cam_x, cam_y);
    return -(((IMULT(dx >> 2, nx) + IMULT(dy >> 2, ny)) >> 12) + ((IMULT(dx & 3, nx) + IMULT(dy & 3, ny)) >> 14));
}

/* which side of wall pw's line wall w's first point is on: > 0 the side its
 * normal faces (the camera's, for a portal it is seen through) */
static int point_side(int pw, int w)
{
    uint32_t pa = WALL + (uint32_t)pw * WALL_SIZE, wa = WALL + (uint32_t)w * WALL_SIZE;
    int dx = (int)rd32(wa + W_X) - (int)rd32(pa + W_X), dy = (int)rd32(wa + W_Y) - (int)rd32(pa + W_Y);
    int nx = rd16s(pa + W_NX), ny = rd16s(pa + W_NY);
    return ((IMULT(dx >> 2, nx) + IMULT(dy >> 2, ny)) >> 12) + ((IMULT(dx & 3, nx) + IMULT(dy & 3, ny)) >> 14);
}

/* screen x (1/256 columns) of a view point in front (Z >= NEARZ) */
static int project(int X, int Z)
{
    uint32_t q;
    int off;
    if (X >= Z) return COLS * 256;
    if (X <= -Z) return 0;
    q = FRAC((uint32_t)(X < 0 ? -X : X), (uint32_t)Z, 16);
    off = (int)((q * 80) >> 8);
    return X < 0 ? COLS * 128 - off : COLS * 128 + off;
}

static uint32_t cmd, plane;
static int nvisits;

/* the depth of a wall at the column where t = tn / td: W's own sums, so V
 * picks each column's nearest wall exactly as W will draw it */
static int seg_z(int tn, int td, int zas, int dz, int s)
{
    int t15, Z;
    uint32_t un, ud;
    if (tn < 0) tn = 0;
    if (tn > td) tn = td;
    un = (uint32_t)tn;
    ud = (uint32_t)td;
    if (td < 1) t15 = 32767;
    else if (ud < 0x10000) t15 = (int)DIVI(un << 15, ud);
    else if (ud < 0x100000) t15 = (int)DIVI(un << 11, ud >> 4);
    else t15 = (int)DIVI(un << 7, ud >> 8);
    if (t15 > 32767) t15 = 32767;
    Z = (zas + (IMULT(t15, dz) >> 15)) << s;
    return Z < 1 ? 1 : Z;
}

/* (cam - O).A for a texture axis A (Q14) and origin O: world units */
static int axis_dot(int ox, int oy, int ax, int ay)
{
    int dx = cam_x - ox, dy = cam_y - oy;
    return ((IMULT(dx >> 2, ax) + IMULT(dy >> 2, ay)) >> 12) + ((IMULT(dx & 3, ax) + IMULT(dy & 3, ay)) >> 14);
}

static void emit_plane(uint32_t sa, int floor, uint32_t pb, int x1, int x2, int dfirst)
{
    int z = (int)rd32(sa + (floor ? S_FLOORZ : S_CEILZ));
    int hei = rd16s(sa + (floor ? S_FHEI : S_CHEI));
    int pic = rd16s(sa + (floor ? S_FPIC : S_CPIC));
    uint32_t te = tiles + (uint32_t)pic * 8;
    int lw = rd8(te + 4), lh = rd8(te + 5);
    int stat = rd8(sa + (floor ? S_FSTAT : S_CSTAT));
    int tsh = (stat & 8) ? 3 : 4;
    uint32_t fr = sa + (floor ? S_FFRAME : S_CFRAME);
    int ux = rd16s(fr), uy = rd16s(fr + 2), vx = rd16s(fr + 4), vy = rd16s(fr + 6);
    int ox = (int)rd32(fr + 8), oy = (int)rd32(fr + 12);
    int xpan = rd8(sa + (floor ? S_FXPAN : S_CXPAN)), ypan = rd8(sa + (floor ? S_FYPAN : S_CYPAN));
    int vis = rd8(sa + S_VIS), shade = rd8s(sa + (floor ? S_FSHADE : S_CSHADE));
    uint32_t p = plane;
    if (hei) z += MULX(dfirst, hei) >> 8;
    CHECK(plane + PLANE_LONGS * 4 <= PLANES_END);
    wr32(p + PL_PB * 4, pb | (floor ? 2 : 0));
    wr32(p + PL_X12 * 4, (uint32_t)(x1 << 16 | x2));
    wr32(p + PL_H * 4, (uint32_t)((z - cam_z) >> 4));
    wr32(p + PL_ADDR * 4, rd32(te));
    wr32(p + PL_SIZE * 4, (uint32_t)(lh << 16 | lw << 8 | tsh));
    wr32(p + PL_U0 * 4, ((uint32_t)axis_dot(ox, oy, ux, uy) << (16 - tsh)) + ((uint32_t)xpan << (lw + 8)));
    wr32(p + PL_FU * 4, (uint32_t)((IMULT(cs, ux) + IMULT(sn, uy)) >> 14));
    wr32(p + PL_RU * 4, (uint32_t)((IMULT(cs, uy) - IMULT(sn, ux)) >> 14));
    wr32(p + PL_V0 * 4, ((uint32_t)axis_dot(ox, oy, vx, vy) << (16 - tsh)) + ((uint32_t)ypan << (lh + 8)));
    wr32(p + PL_FV * 4, (uint32_t)((IMULT(cs, vx) + IMULT(sn, vy)) >> 14));
    wr32(p + PL_RV * 4, (uint32_t)((IMULT(cs, vy) - IMULT(sn, vx)) >> 14));
    /* Build fades floors and ceilings at 4/5 of the walls' rate: a shade per 1280
     * units of depth (horizlookup2, globalcisibility), walls per 1024 (swall,
     * globalvisibility) at 320 x 200. The factor x 64 / 5: 4 more bits */
    wr32(p + PL_SHADE * 4, (uint32_t)(((((vis + 16) & 255) << 6) / 5) << 16 | (shade & 0xFFFF)));
    wr32(p + PL_HEI * 4, (uint32_t)hei);
    wr32(p + PL_NF * 4, 0);
    wr32(p + PL_NR * 4, 0);
    if (hei) {      /* a slope: P draws it pixel by pixel (gpu_t.s t_s1..t_s3) */
        uint32_t wa = WALL + (uint32_t)rd16s(sa + S_WALLPTR) * WALL_SIZE;
        int nx = rd16s(wa + W_NX), ny = rd16s(wa + W_NY);
        int d = axis_dot((int)rd32(wa + W_X), (int)rd32(wa + W_Y), nx, ny);
        int zc = (int)rd32(sa + (floor ? S_FLOORZ : S_CEILZ)) + IMULT(d >> 8, hei) + (IMULT(d & 255, hei) >> 8);
        wr32(p + PL_H * 4, (uint32_t)((zc - cam_z) >> 4));
        wr32(p + PL_PB * 4, pb | (floor ? 2 : 0) | 1);
        wr32(p + PL_NF * 4, (uint32_t)((IMULT(cs, nx) + IMULT(sn, ny)) >> 14));
        wr32(p + PL_NR * 4, (uint32_t)((IMULT(cs, ny) - IMULT(sn, nx)) >> 14));
    }
    plane += PLANE_LONGS * 4;
}

/* one wall part's picture and vertical texture mapping */
static void emit_part(uint32_t p, int pic, int xpan, int ypan, int shade, int yrep, int refz, int flipy)
{
    uint32_t te = tiles + (uint32_t)pic * 8;
    int lw = rd8(te + 4), lh = rd8(te + 5);
    uint32_t vref = MUL32((uint32_t)(cam_z - refz), (uint32_t)yrep * 32) + ((uint32_t)ypan << (lh + 8));
    if (flipy) {
        vref = 0u - vref;
        yrep = -yrep;
    }
    wr32(p + PT_ADDR * 4, rd32(te));
    wr32(p + PT_SIZE * 4, (uint32_t)(lh << 24 | xpan << 16 | ((1 << lw) - 1)));
    wr32(p + PT_VREF * 4, vref);
    wr32(p + PT_VSC * 4, (uint32_t)(yrep << 16) | (shade & 0xFFFF));
}

static int clamp16(int v) { return clampi(v, -32768, 32767); }

/* ════════════════ a wall in view: shared by V and T ════════════════ */

typedef struct {
    int Xa, Za, Xb, Zb, fa, fb;         /* its visible part's ends, as fractions of the wall (Q15) */
    int c1, c2;                         /* its columns, cut to the window */
    int s, xas, zas, dxs, dz;           /* scaled ends for t = tn / td */
} View;

/* tn and td at column x */
static int view_tn(const View *v, int x) { return IMULT(2 * x + 1 - COLS, v->zas) - IMULT(COLS, v->xas); }
static int view_td(const View *v, int x) { return IMULT(COLS, v->dxs) - IMULT(2 * x + 1 - COLS, v->dz); }

/* wall w of a sector seen in columns [vx1, vx2]: 0 if it faces away, lies
 * behind the camera or outside the columns */
static int wall_view(int w, int vx1, int vx2, View *v)
{
    uint32_t wa = WALL + (uint32_t)w * WALL_SIZE;
    int p2 = rd16s(wa + W_POINT2);
    int X1, Z1, X2, Z2, sxa, sxb, m, s;
    if (wall_dist(w) <= 0) return 0;
    vertex(w, &X1, &Z1);
    vertex(p2, &X2, &Z2);
    if (Z1 < NEARZ && Z2 < NEARZ) return 0;
    v->Xa = X1; v->Za = Z1; v->Xb = X2; v->Zb = Z2; v->fa = 0; v->fb = 32767;
    if (Z1 < NEARZ) {
        v->fa = (int)FRAC((uint32_t)(NEARZ - Z1), (uint32_t)(Z2 - Z1), 15);
        if (v->fa > 32767) v->fa = 32767;
        v->Xa = X1 + MULF(X2 - X1, v->fa);
        v->Za = NEARZ;
    } else if (Z2 < NEARZ) {
        int t = (int)FRAC((uint32_t)(NEARZ - Z2), (uint32_t)(Z1 - Z2), 15);
        if (t > 32767) t = 32767;
        v->Xb = X2 + MULF(X1 - X2, t);
        v->Zb = NEARZ;
        v->fb = 32767 - t;
    }
    if (v->Xa > v->Za && v->Xb > v->Zb) return 0;
    if (v->Xa < -v->Za && v->Xb < -v->Zb) return 0;
    sxa = project(v->Xa, v->Za);
    sxb = project(v->Xb, v->Zb);
    v->c1 = (sxa + 127) >> 8;
    v->c2 = ((sxb + 127) >> 8) - 1;
    if (v->c1 < vx1) v->c1 = vx1;
    if (v->c2 > vx2) v->c2 = vx2;
    if (v->c1 > v->c2) return 0;
    m = abs(v->Xa) | abs(v->Za) | abs(v->Xb) | abs(v->Zb);
    for (s = 0; (m >> s) >= 16384; s++) ;
    v->s = s;
    v->xas = v->Xa >> s;
    v->zas = v->Za >> s;
    v->dxs = (v->Xb >> s) - v->xas;
    v->dz = (v->Zb >> s) - v->zas;
    return 1;
}

/* can the far side of portal wall w be open? (a shut door is not; a
 * sky-to-sky opening is: Duke paints the sky band over far buildings with
 * sectors whose ceiling and floor meet) */
static int portal_open(int w)
{
    uint32_t wa = WALL + (uint32_t)w * WALL_SIZE;
    int nsect = rd16s(wa + W_NEXTSECT), sect = rd16s(wa + W_SECT);
    uint32_t sa, na;
    if (nsect < 0 || (rd16s(wa + W_CSTAT) & 32)) return 0;
    sa = SECT + (uint32_t)sect * SECT_SIZE;
    na = SECT + (uint32_t)nsect * SECT_SIZE;
    if ((int)rd32(na + S_CEILZ) < (int)rd32(na + S_FLOORZ)) return 1;
    return ((rd8(sa + S_CSTAT) & rd8(na + S_CSTAT)) | (rd8(sa + S_FSTAT) & rd8(na + S_FSTAT))) & 1;
}

/* ════════════ V: which wall each column sees, sector by sector ════════════
 *
 * Per column: vopen = the sector the column now looks into and the depth of
 * the portal it looks through ((Z << 12) | sector; 0xFFF: nothing, closed);
 * vbest = this visit's nearest wall there ((Z << 12) | wall). A visit of
 * sector S works on the columns open into S, past their portal: each one's
 * nearest wall owns it. Runs of columns owned by one wall go to RUNS for T;
 * a portal's run opens those columns into the next sector and queues a visit
 * for exactly them. So every column follows its own chain of sectors: no
 * visit twice through one place, no loops. */

static uint32_t vopen[COLS], vbest[COLS];
#define VQ_LONGS 2                      /* the visit queue: sector, x1 << 16 | x2 */
#define NOT_MINE 0xFFFFFFFFu
#define NO_WALL  0x7FFFFFFFu
#define CLOSED   (0x7FFFFu << 12 | 0xFFF)

static void visibility(void)
{
    uint32_t run = RUNS;
    int k, x;
    for (x = 0; x < COLS; x++) vopen[x] = (uint32_t)cam_sect;
    wr32(VQUEUE, (uint32_t)cam_sect);
    wr32(VQUEUE + 4, (uint32_t)(COLS - 1));
    nvisits = 1;
    for (k = 0; k < nvisits; k++) {
        uint32_t q = VQUEUE + (uint32_t)k * VQ_LONGS * 4;
        int sect = (int)rd32(q), x12 = (int)rd32(q + 4), x1 = x12 >> 16, x2 = x12 & 0xFFFF;
        uint32_t sa = SECT + (uint32_t)sect * SECT_SIZE;
        int w0 = rd16s(sa + S_WALLPTR), wn = rd16s(sa + S_WALLNUM), w;
        CHECK(run + 12 <= RUNS_END);
        wr32(run, 0x80000000u | (uint32_t)sect);    /* a visit: its sector, window, number */
        wr32(run + 4, (uint32_t)x12);
        wr32(run + 8, (uint32_t)k);
        run += 12;
        for (x = x1; x <= x2; x++) vbest[x] = (int)(vopen[x] & 0xFFF) == sect ? NO_WALL : NOT_MINE;
        for (w = w0; w < w0 + wn; w++) {
            View v;
            int tn, td;
            if (!wall_view(w, x1, x2, &v)) continue;
            tn = view_tn(&v, v.c1);
            td = view_td(&v, v.c1);
            for (x = v.c1; x <= v.c2; x++, tn += 2 * v.zas, td -= 2 * v.dz) {
                uint32_t key;
                int Z;
                if (vbest[x] == NOT_MINE) continue;
                Z = seg_z(tn, td, v.zas, v.dz, v.s);
                if (Z > 0x7FFFF) Z = 0x7FFFF;
                if ((uint32_t)Z < vopen[x] >> 12) continue;        /* in front of its portal ((sdoor) level with it counts) */
                key = (uint32_t)Z << 12 | (uint32_t)w;
                if (key < vbest[x]) vbest[x] = key;
            }
        }
        /* runs of columns one wall owns */
        for (x = x1; x <= x2;) {
            int owner, a = x, b, open, nsect, i;
            if (vbest[x] == NOT_MINE) { x++; continue; }
            if (vbest[x] == NO_WALL) { vopen[x] = CLOSED; x++; continue; }
            owner = (int)(vbest[x] & 0xFFF);
            while (x + 1 <= x2 && vbest[x + 1] != NOT_MINE && vbest[x + 1] != NO_WALL &&
                   (int)(vbest[x + 1] & 0xFFF) == owner) x++;
            b = x++;
            CHECK(run + 8 <= RUNS_END);
            wr32(run, (uint32_t)owner);
            wr32(run + 4, (uint32_t)(a << 16 | b));
            run += 8;
            open = portal_open(owner);
            nsect = rd16s(WALL + (uint32_t)owner * WALL_SIZE + W_NEXTSECT);
            for (i = a; i <= b; i++)
                vopen[i] = open ? (vbest[i] & 0xFFFFF000u) | (uint32_t)nsect : CLOSED;
            if (open && nvisits < MAXVISITS) {
                uint32_t e = VQUEUE + (uint32_t)nvisits * VQ_LONGS * 4;
                wr32(e, (uint32_t)nsect);
                wr32(e + 4, (uint32_t)(a << 16 | b));
                nvisits++;
            }
        }
    }
    wr32(run, 0xFFFFFFFFu);
}

/* ═══════════ T: the records for W and P, from V's runs ═══════════ */

static void emit_seg(int w, int c1, int c2, int sect)
{
    uint32_t wa = WALL + (uint32_t)w * WALL_SIZE, r = cmd;
    uint32_t sa = SECT + (uint32_t)sect * SECT_SIZE;
    int p2 = rd16s(wa + W_POINT2), nsect = rd16s(wa + W_NEXTSECT), wcstat = rd16s(wa + W_CSTAT);
    int cstat = rd8(sa + S_CSTAT), fstat = rd8(sa + S_FSTAT);
    int ceilz = (int)rd32(sa + S_CEILZ), floorz = (int)rd32(sa + S_FLOORZ);
    int vis = rd8(sa + S_VIS);
    int portal = nsect >= 0 && !(wcstat & 32);
    int flags = 0, xr8, ua4, ub4, ca, cb, fa_, fb_;
    View v;
    if (!wall_view(w, c1, c2, &v)) return;          /* (V saw it: cannot happen) */
    CHECK(cmd + SEG_LONGS * 4 <= CMDS_END);
    {
        int tn = view_tn(&v, v.c1), td = view_td(&v, v.c1);
        CHECK(td > 0);
        wr32(r + SG_TN * 4, (uint32_t)tn);
        wr32(r + SG_DTN * 4, (uint32_t)(2 * v.zas));
        wr32(r + SG_TD * 4, (uint32_t)td);
        wr32(r + SG_DTD * 4, (uint32_t)(-2 * v.dz));
        wr32(r + SG_ZA * 4, (uint32_t)v.zas);
        wr32(r + SG_DZ * 4, (uint32_t)v.dz);
        wr32(r + SG_SHIFT * 4, (uint32_t)v.s);
    }
    /* u along the wall: xrepeat * 8 texels across it */
    xr8 = rd8(wa + W_XREP) * 8;
    ua4 = (int)(MULT((uint32_t)v.fa, (uint32_t)xr8) >> 11);
    ub4 = (int)(MULT((uint32_t)v.fb, (uint32_t)xr8) >> 11);
    if (wcstat & 8) {
        ua4 = xr8 * 16 - 1 - ua4;
        ub4 = xr8 * 16 - 1 - ub4;
    }
    wr32(r + SG_UA * 4, (uint32_t)ua4);
    wr32(r + SG_DU * 4, (uint32_t)(ub4 - ua4));
    /* heights at Pa and Pb (slopes: the offsets at the wall's ends, blended) */
    {
        int s1c = (int)rd32(SLOPE + (uint32_t)w * 8), s1f = (int)rd32(SLOPE + (uint32_t)w * 8 + 4);
        int s2c = (int)rd32(SLOPE + (uint32_t)p2 * 8), s2f = (int)rd32(SLOPE + (uint32_t)p2 * 8 + 4);
        ca = ceilz + s1c + MULF(s2c - s1c, v.fa);
        cb = ceilz + s1c + MULF(s2c - s1c, v.fb);
        fa_ = floorz + s1f + MULF(s2f - s1f, v.fa);
        fb_ = floorz + s1f + MULF(s2f - s1f, v.fb);
        wr32(r + SG_HC * 4, (uint32_t)((ca - cam_z) >> 4));
        wr32(r + SG_DHC * 4, (uint32_t)clamp16(((cb - cam_z) >> 4) - ((ca - cam_z) >> 4)));
        wr32(r + SG_HF * 4, (uint32_t)((fa_ - cam_z) >> 4));
        wr32(r + SG_DHF * 4, (uint32_t)clamp16(((fb_ - cam_z) >> 4) - ((fa_ - cam_z) >> 4)));
    }
    wr32(r + SG_VIS * 4, (uint32_t)((vis + 16) & 255));        /* Build's wrap: 240 -> 0, no fog */
    if (cstat & 1) flags |= SF_CSKY;
    if (fstat & 1) flags |= SF_FSKY;
    if (portal) {
        uint32_t na = SECT + (uint32_t)nsect * SECT_SIZE;
        int nw = rd16s(wa + W_NEXTWALL);
        uint32_t nwa = WALL + (uint32_t)nw * WALL_SIZE;
        int nwp2 = rd16s(nwa + W_POINT2);
        int nceil = (int)rd32(na + S_CEILZ), nfloor = (int)rd32(na + S_FLOORZ);
        int ncstat = rd8(na + S_CSTAT), nfstat = rd8(na + S_FSTAT);
        /* the neighbour's slope offsets: at P1 its wall nw ends, at P2 it starts */
        int n1c = (int)rd32(SLOPE + (uint32_t)nwp2 * 8), n1f = (int)rd32(SLOPE + (uint32_t)nwp2 * 8 + 4);
        int n2c = (int)rd32(SLOPE + (uint32_t)nw * 8), n2f = (int)rd32(SLOPE + (uint32_t)nw * 8 + 4);
        int nca = nceil + n1c + MULF(n2c - n1c, v.fa), ncb = nceil + n1c + MULF(n2c - n1c, v.fb);
        int nfa = nfloor + n1f + MULF(n2f - n1f, v.fa), nfb = nfloor + n1f + MULF(n2f - n1f, v.fb);
        int yrep = rd8(wa + W_YREP);
        flags |= SF_PORTAL;
        if (!((cstat & 1) && (ncstat & 1))) flags |= SF_UPPER;
        if (!((fstat & 1) && (nfstat & 1))) flags |= SF_LOWER;
        wr32(r + SG_HNC * 4, (uint32_t)((nca - cam_z) >> 4));
        wr32(r + SG_DHNC * 4, (uint32_t)clamp16(((ncb - cam_z) >> 4) - ((nca - cam_z) >> 4)));
        wr32(r + SG_HNF * 4, (uint32_t)((nfa - cam_z) >> 4));
        wr32(r + SG_DHNF * 4, (uint32_t)clamp16(((nfb - cam_z) >> 4) - ((nfa - cam_z) >> 4)));
        emit_part(r + SG_PARTA * 4, rd16s(wa + W_PIC), rd8(wa + W_XPAN), rd8(wa + W_YPAN),
                  rd8s(wa + W_SHADE), yrep, (wcstat & 4) ? ceilz : nceil, wcstat & 256);
        {
            uint32_t lw = (wcstat & 2) ? nwa : wa;
            int lcstat = rd16s(lw + W_CSTAT);
            emit_part(r + SG_PARTB * 4, rd16s(lw + W_PIC), rd8(lw + W_XPAN), rd8(lw + W_YPAN),
                      rd8s(lw + W_SHADE), yrep, (lcstat & 4) ? ceilz : nfloor, lcstat & 256);
        }
    } else {
        int pic = nsect >= 0 ? rd16s(wa + W_OVERPIC) : rd16s(wa + W_PIC);
        emit_part(r + SG_PARTA * 4, pic, rd8(wa + W_XPAN), rd8(wa + W_YPAN),
                  rd8s(wa + W_SHADE), rd8(wa + W_YREP), (wcstat & 4) ? floorz : ceilz, wcstat & 256);
    }
    wr32(r + SG_TYPE * 4, (uint32_t)(R_SEG << 24 | flags));
    wr32(r + SG_X12 * 4, (uint32_t)(v.c1 << 16 | v.c2));
    wr32(r + SG_WALL * 4, (uint32_t)w);
    cmd += SEG_LONGS * 4;
}

static void emit(void)
{
    uint32_t run = RUNS;
    int sect = 0;
    cmd = CMDS;
    plane = PLANES;
    for (;;) {
        uint32_t a = rd32(run);
        if (a == 0xFFFFFFFFu) break;
        if (a & 0x80000000u) {                      /* a visit */
            int x12 = (int)rd32(run + 4), k = (int)rd32(run + 8);
            uint32_t sa, pb = PLANEBUF + (uint32_t)k * PB_SIZE;
            int dfirst;
            sect = (int)(a & 0xFFFF);
            sa = SECT + (uint32_t)sect * SECT_SIZE;
            dfirst = wall_dist(rd16s(sa + S_WALLPTR));
            /* a slope is sampled at the camera: kept inside the sector, or from
             * far away it can come out at eye level (a floor to the horizon) */
            if (dfirst < (int)rd32(sa + S_DMIN)) dfirst = (int)rd32(sa + S_DMIN);
            if (dfirst > (int)rd32(sa + S_DMAX)) dfirst = (int)rd32(sa + S_DMAX);
            CHECK(cmd + VISIT_LONGS * 4 <= CMDS_END);
            wr32(cmd, R_VISIT << 24);
            wr32(cmd + 4, (uint32_t)x12);
            wr32(cmd + 8, pb);
            wr32(cmd + 12, 0);
            wr32(cmd + 16, (uint32_t)sect);
            cmd += VISIT_LONGS * 4;
            if (!(rd8(sa + S_CSTAT) & 1)) emit_plane(sa, 0, pb, x12 >> 16, x12 & 0xFFFF, dfirst);
            if (!(rd8(sa + S_FSTAT) & 1)) emit_plane(sa, 1, pb, x12 >> 16, x12 & 0xFFFF, dfirst);
            run += 12;
        } else {                                    /* a run of one wall's columns */
            int x12 = (int)rd32(run + 4);
            emit_seg((int)a, x12 >> 16, x12 & 0xFFFF, sect);
            run += 8;
        }
    }
    wr32(cmd, R_END);
    wr32(plane, 0xFFFFFFFFu);
}

static void traverse(void)
{
    visibility();
    emit();
}

/* ═══════════════════════════ W: walls ═════════════════════════════ */

static uint32_t clip[COLS];             /* cur top << 24 | cur bottom << 16 | pending top << 8 | pending bottom */

static unsigned char covered[ROWS][COLS];
static void put2(int x, int y, int c)
{
    covered[y][x] = 1;
    mem[fb + (uint32_t)y * PITCH + (uint32_t)x] = (uint8_t)c;   /* 160 columns, one byte each (wide pixels) */
}

/* the row of a height H (against the eye) at depth Z: the first row whose
 * centre is at or below it */
static int row_of(int H, int Z)
{
    int n = IMULT(clamp16(H), FY);
    uint32_t a = (uint32_t)(n < 0 ? -n : n), q;
    if (a >= (uint32_t)Z << 9) return n < 0 ? -1000 : 1000;
    if (n < 0) return hor - (int)DIVI(a, (uint32_t)Z);
    q = DIVI(a + (uint32_t)Z - 1, (uint32_t)Z);
    return hor + (int)q;
}

static void draw_part(uint32_t p, int x, int r0, int r1, int u4, int Z, int vis)
{
    uint32_t addr = rd32(p + PT_ADDR * 4), size = rd32(p + PT_SIZE * 4);
    int lh = size >> 24, xpan = (size >> 16) & 255, wmask = size & 0xFFFF;
    uint32_t vref = rd32(p + PT_VREF * 4), vsc = rd32(p + PT_VSC * 4);
    int yrep = (int32_t)vsc >> 16, shade = (int16_t)(vsc & 0xFFFF);
    int u = ((u4 >> 4) + xpan) & wmask, L, hmask = (1 << lh) - 1;
    uint32_t col, vstep, v;
    int zz = Z > 65535 ? 65535 : Z;
    if (r0 >= r1) return;
    L = clampi(shade + (IMULT(zz >> 2, vis) >> 12), 0, 31) >> 3;   /* (lv4) walls: 4 shade copies */
    col = addr + ((uint32_t)(u << 2 | L) << lh);
    vstep = DIVI(MULT((uint32_t)zz, (uint32_t)(yrep < 0 ? -yrep : yrep)) << 4, 5);   /* 65536 / (FY * 128) */
    if (yrep < 0) vstep = 0u - vstep;
    v = vref + MUL32(vstep, (uint32_t)(r0 - hor));
    tex_hit(addr, r1 - r0);
    for (; r0 < r1; r0++) {
        put2(x, r0, mem[col + ((v >> 16) & hmask)]);
        v += vstep;
    }
}

static void draw_sky(int x, int r0, int r1)
{
    uint32_t a = (uint32_t)(cam_ang << 16) - 16672358u + (uint32_t)x * 209715u;
    uint32_t col = skyaddr + (((a >> 17) & 1023) << 8);   /* 256 rows a column (assets.py SKY_ROWS) */
    uint32_t v = (uint32_t)sky_v0 + (uint32_t)r0 * 65536u;
    tex_hit(skyaddr, r1 - r0);
    for (; r0 < r1; r0++) {
        put2(x, r0, mem[col + ((v >> 16) & 255)]);
        v += 65536u;
    }
}

static void commit(int x1, int x2)
{
    int x;
    for (x = x1; x <= x2; x++) {
        uint32_t c = clip[x] & 0xFFFF;
        clip[x] = c << 16 | c;
    }
}

static void walls(void)
{
    uint32_t c = CMDS, cur_pb = 0;
    int x, px1 = 0, px2 = -1;
    for (x = 0; x < COLS; x++) {
        clip[x] = (uint32_t)(0 << 24 | ROWS << 16 | 0 << 8 | ROWS);
        wr32(CHAIN + (uint32_t)x * CH_MAX * 4, 0);
    }
    for (;;) {
        uint32_t type = rd32(c) >> 24;
        if (type == R_VISIT) {
            int x12 = (int)rd32(c + 4), x1 = x12 >> 16, x2 = x12 & 0xFFFF;
            uint32_t pb = rd32(c + 8);
            commit(px1, px2);
            for (x = x1; x <= x2; x++) {
                uint32_t cur = clip[x] >> 16;
                wr32(pb + (uint32_t)x * 8, 0);
                wr32(pb + (uint32_t)x * 8 + 4, 0);
                clip[x] = cur << 16 | cur;
            }
            px1 = x1;
            px2 = x2;
            cur_pb = pb;
            c += VISIT_LONGS * 4;
            continue;
        }
        if (type != R_SEG) break;
        {
            int flags = rd32(c) & 255, x12 = (int)rd32(c + 4), x1 = x12 >> 16, x2 = x12 & 0xFFFF;
            int wall = (int)rd32(c + SG_WALL * 4);
            int tn = (int)rd32(c + SG_TN * 4), dtn = (int)rd32(c + SG_DTN * 4);
            int td = (int)rd32(c + SG_TD * 4), dtd = (int)rd32(c + SG_DTD * 4);
            int za = (int)rd32(c + SG_ZA * 4), dz = (int)rd32(c + SG_DZ * 4), sh = (int)rd32(c + SG_SHIFT * 4);
            int ua = (int)rd32(c + SG_UA * 4), du = (int)rd32(c + SG_DU * 4);
            int hc = (int)rd32(c + SG_HC * 4), dhc = (int)rd32(c + SG_DHC * 4);
            int hf = (int)rd32(c + SG_HF * 4), dhf = (int)rd32(c + SG_DHF * 4);
            int hnc = (int)rd32(c + SG_HNC * 4), dhnc = (int)rd32(c + SG_DHNC * 4);
            int hnf = (int)rd32(c + SG_HNF * 4), dhnf = (int)rd32(c + SG_DHNF * 4);
            int vis = (int)rd32(c + SG_VIS * 4);
            for (x = x1; x <= x2; x++, tn += dtn, td += dtd) {
                uint32_t cl = clip[x];
                int u0 = cl >> 24, d0 = (cl >> 16) & 255;
                int t15, Z, yc, yf, nu, nd, u4;
                uint32_t pbx;
                if (u0 >= d0) continue;
                {
                    int n = tn < 0 ? 0 : tn > td ? td : tn;
                    uint32_t un = (uint32_t)n, ud = (uint32_t)td;
                    if (td < 1) t15 = 32767;
                    else if (ud < 0x10000) t15 = (int)DIVI(un << 15, ud);
                    else if (ud < 0x100000) t15 = (int)DIVI(un << 11, ud >> 4);
                    else t15 = (int)DIVI(un << 7, ud >> 8);
                    if (t15 > 32767) t15 = 32767;
                }
                Z = (za + (IMULT(t15, dz) >> 15)) << sh;
                if (Z < 1) Z = 1;
                pbx = cur_pb + (uint32_t)x * 8;     /* (V gave each column to one wall) */
                /* for the sprites: the rows open when the visit began, its wall's depth */
                wr32(pbx + 4, (uint32_t)(u0 << 24 | d0 << 16) | (uint32_t)((Z >> 3) > 0xFFFF ? 0xFFFF : (Z >> 3)));
                {   /* and onto the column's chain, near to far (S clips sprites by it) */
                    uint32_t ch = CHAIN + (uint32_t)x * CH_MAX * 4, n = rd32(ch);
                    if (n < CH_MAX - 1) {
                        wr32(ch, n + 1);
                        wr32(ch + (n + 1) * 4, rd32(pbx + 4));
                    }
                }
                u4 = ua + (IMULT(t15, du) >> 15);
                yc = clampi(row_of(hc + (IMULT(t15, dhc) >> 15), Z), u0, d0);
                yf = clampi(row_of(hf + (IMULT(t15, dhf) >> 15), Z), u0, d0);
                if (yf < yc) yf = yc;
                if (getenv("REFCOL") && x == atoi(getenv("REFCOL")))
                    fprintf(stderr, "col %d: pb %x wall %d flags %x Z %d rows %d-%d yc %d yf %d\n",
                            x, cur_pb, wall, flags, Z, u0, d0, yc, yf);
                /* ceiling rows [u0, yc), floor rows [yf, d0) */
                if (flags & SF_CSKY) {
                    draw_sky(x, u0, yc);
                    mem[pbx] = 0; mem[pbx + 1] = 0;
                } else {
                    mem[pbx] = (uint8_t)u0; mem[pbx + 1] = (uint8_t)yc;
                }
                if (flags & SF_FSKY) {
                    draw_sky(x, yf, d0);
                    mem[pbx + 2] = 0; mem[pbx + 3] = 0;
                } else {
                    mem[pbx + 2] = (uint8_t)yf; mem[pbx + 3] = (uint8_t)d0;
                }
                if (!(flags & SF_PORTAL)) {
                    draw_part(c + SG_PARTA * 4, x, yc, yf, u4, Z, vis);
                    clip[x] = (cl & 0xFFFF0000u) | (uint32_t)ROWS << 8;   /* closed when committed */
                    continue;
                }
                nu = u0;
                nd = d0;
                if (flags & SF_UPPER) {
                    int ync = clampi(row_of(hnc + (IMULT(t15, dhnc) >> 15), Z), u0, d0);
                    if (ync > yc) draw_part(c + SG_PARTA * 4, x, yc, ync, u4, Z, vis);
                    nu = ync > yc ? ync : yc;
                }
                if (flags & SF_LOWER) {
                    int ynf = clampi(row_of(hnf + (IMULT(t15, dhnf) >> 15), Z), u0, d0);
                    if (ynf < yf) draw_part(c + SG_PARTB * 4, x, ynf, yf, u4, Z, vis);
                    nd = ynf < yf ? ynf : yf;
                }
                if (nd < nu) nd = nu;
                clip[x] = (cl & 0xFFFF0000u) | (uint32_t)nu << 8 | (uint32_t)nd;
            }
        }
        c += SEG_LONGS * 4;
    }
    commit(px1, px2);
    for (x = 0; x < COLS; x++) wr32(HOLES + (uint32_t)x * 4, clip[x]);   /* for S: rows nothing drew */
}

/* S's first job: each column's undrawn rows (HOLES) copied from the last
 * column to its left that had none (column 1 for the first ones) */
static void fill_holes(void)
{
    int x, last = 1, y;
    for (x = 0; x < COLS; x++) {
        uint32_t h = rd32(HOLES + (uint32_t)x * 4);
        int top = h >> 24, bot = (h >> 16) & 255;
        if (top >= bot) { last = x; continue; }
        for (y = top; y < bot; y++) {
            uint32_t d = fb + (uint32_t)y * PITCH + (uint32_t)x;
            covered[y][x] = 1;
            mem[d] = mem[fb + (uint32_t)y * PITCH + (uint32_t)last];
        }
    }
}

/* ═══════════════════════════ P: planes ════════════════════════════ */

static void span(uint32_t p, int y, int xl, int xr)
{
    int H = (int)rd32(p + PL_H * 4), dy = y - hor;
    uint32_t addr = rd32(p + PL_ADDR * 4), size = rd32(p + PL_SIZE * 4);
    int lh = size >> 16, lw = (size >> 8) & 255, tsh = size & 255;
    int wmask = (1 << lw) - 1, hmask = (1 << lh) - 1;
    uint32_t sv = rd32(p + PL_SHADE * 4);
    int vis = sv >> 16, shade = (int16_t)(sv & 0xFFFF);
    int dist, L, fu, ru, fv, rv;
    uint32_t u, v, du, dv, base;
    int x;
    if (dy == 0) dist = 32767;
    else {
        int n = IMULT(clamp16(H < 0 ? -H : H), FY);
        dist = (int)DIVI((uint32_t)n, (uint32_t)(dy < 0 ? -dy : dy));
        if (dist > 32767) dist = 32767;
    }
    L = clampi(shade + (IMULT(dist >> 2, vis) >> 16), 0, 31) >> 3;   /* (lv4) */
    fu = IMULT(dist, (int)rd32(p + PL_FU * 4));
    ru = IMULT(dist, (int)rd32(p + PL_RU * 4));
    fv = IMULT(dist, (int)rd32(p + PL_FV * 4));
    rv = IMULT(dist, (int)rd32(p + PL_RV * 4));
    du = (uint32_t)SDIVI(ru, 20 << tsh);
    dv = (uint32_t)SDIVI(rv, 20 << tsh);
    u = rd32(p + PL_U0 * 4) + (uint32_t)(fu >> (tsh - 2)) + MUL32(du, (uint32_t)(xl - 80)) + (uint32_t)((int)du >> 1);
    v = rd32(p + PL_V0 * 4) + (uint32_t)(fv >> (tsh - 2)) + MUL32(dv, (uint32_t)(xl - 80)) + (uint32_t)((int)dv >> 1);
    base = addr + ((uint32_t)L << lh);
    tex_hit(addr, xr - xl + 1);
    for (x = xl; x <= xr; x++) {
        int tu = (u >> 16) & wmask, tv = (v >> 16) & hmask;
        put2(x, y, mem[base + ((uint32_t)tu << (lh + 2)) + (uint32_t)tv]);
        u += du;
        v += dv;
    }
}

/* n / 160 rounded towards zero (the GPU: abs, DIV, sign back) */
static int tdiv160(int n) { return n < 0 ? -(int)DIVI((uint32_t)-n, 160) : (int)DIVI((uint32_t)n, 160); }

/* rows [top, bot) of column x of a sloped plane (gpu_p.s p_slope): 1/Z is
 * linear down the column, so each pixel's depth is one divide */
static void slope_col(uint32_t p, int x, int top, int bot)
{
    int H = (int)rd32(p + PL_H * 4), hei = (int)rd32(p + PL_HEI * 4);
    uint32_t addr = rd32(p + PL_ADDR * 4), size = rd32(p + PL_SIZE * 4);
    int lh = size >> 16, lw = (size >> 8) & 255, tsh = size & 255;
    int wmask = (1 << lw) - 1, hmask = (1 << lh) - 1;
    uint32_t sv = rd32(p + PL_SHADE * 4);
    int vis = sv >> 16, shade = (int16_t)(sv & 0xFFFF);
    int t = 2 * x + 1 - COLS;
    int kn = (int)rd32(p + PL_NF * 4) + tdiv160(IMULT((int)rd32(p + PL_NR * 4), t));
    int ku = (int)rd32(p + PL_FU * 4) + tdiv160(IMULT((int)rd32(p + PL_RU * 4), t));
    int kv = (int)rd32(p + PL_FV * 4) + tdiv160(IMULT((int)rd32(p + PL_RV * 4), t));
    int hz16 = ((IMULT(hei, kn) >> 14) * 5) >> 3;          /* the column's horizon, 1/16 rows (x FY / 256) */
    uint32_t a = (uint32_t)(H < 0 ? -H : H), num, u0 = rd32(p + PL_U0 * 4), v0 = rd32(p + PL_V0 * 4);
    int y;
    if (a > 699000) a = 699000;
    num = (a << 11) + (a << 9);                             /* |H| * FY * 16 */
    tex_hit(addr, bot - top);
    /* (slopepc2) as gpu_p.s: the rows whose Z isn't clamped are one run; while
     * more than 8 of it are left, 8-row pieces (Z at the first row and 8 on,
     * u and v stepped (u8 - u0) >> 3 a row, the level the first row's), the
     * rest a divide a row */
#define SLOPE_Z(yy, Zo) do { int d16_ = ((yy) - hor) * 16 - hz16; (Zo) = 32767; \
        if (H != 0 && d16_ != 0 && (d16_ < 0) == (H < 0)) { \
            uint32_t q_ = DIVI(num, (uint32_t)(d16_ < 0 ? -d16_ : d16_)); \
            if (q_ < 32767) (Zo) = (int)q_; } } while (0)
#define SLOPE_PIX(yy, Zv) do { int L_ = clampi(shade + (IMULT((Zv) >> 2, vis) >> 16), 0, 31) >> 3; \
        uint32_t u_ = u0 + (uint32_t)(IMULT((Zv), ku) >> (tsh - 2)), v_ = v0 + (uint32_t)(IMULT((Zv), kv) >> (tsh - 2)); \
        put2(x, (yy), mem[addr + ((uint32_t)L_ << lh) + ((uint32_t)((u_ >> 16) & wmask) << (lh + 2)) + ((v_ >> 16) & hmask)]); } while (0)
    y = top;
    while (y < bot) {
        int Z, m1, z2;
        SLOPE_Z(y, Z);
        if (Z == 32767) {               /* clamped: far */
            SLOPE_PIX(y, Z);
            y++;
            continue;
        }
        for (m1 = y + 1; m1 < bot; m1++) {
            SLOPE_Z(m1, z2);
            if (z2 == 32767) break;
        }
        while (m1 - y > 8) {
            int Z0, Z8, L, k;
            uint32_t pu, pv, du, dv, base;
            SLOPE_Z(y, Z0);
            SLOPE_Z(y + 8, Z8);
            L = clampi(shade + (IMULT(Z0 >> 2, vis) >> 16), 0, 31) >> 3;
            pu = u0 + (uint32_t)(IMULT(Z0, ku) >> (tsh - 2));
            pv = v0 + (uint32_t)(IMULT(Z0, kv) >> (tsh - 2));
            du = (uint32_t)((int32_t)(u0 + (uint32_t)(IMULT(Z8, ku) >> (tsh - 2)) - pu) >> 3);
            dv = (uint32_t)((int32_t)(v0 + (uint32_t)(IMULT(Z8, kv) >> (tsh - 2)) - pv) >> 3);
            base = addr + ((uint32_t)L << lh);
            for (k = 0; k < 8; k++) {
                put2(x, y + k, mem[base + ((uint32_t)((pu >> 16) & wmask) << (lh + 2)) + ((pv >> 16) & hmask)]);
                pu += du;
                pv += dv;
            }
            y += 8;
        }
        for (; y < m1; y++) {
            SLOPE_Z(y, Z);
            SLOPE_PIX(y, Z);
        }
    }
#undef SLOPE_Z
#undef SLOPE_PIX
}

static void planes(void)
{
    uint32_t p;
    for (p = PLANES; rd32(p) != 0xFFFFFFFFu; p += PLANE_LONGS * 4) {
        uint32_t pbw = rd32(p + PL_PB * 4), pb = pbw & ~3u;
        int sel = pbw & 2;
        int x12 = (int)rd32(p + PL_X12 * 4), x1 = x12 >> 16, x2 = x12 & 0xFFFF;
        int t1 = 0, b1 = 0, x, y;
        if (pbw & 1) {                          /* sloped: column by column */
            for (x = x1; x <= x2; x++) {
                int t = mem[pb + (uint32_t)x * 8 + sel], b = mem[pb + (uint32_t)x * 8 + sel + 1];
                if (t < b) slope_col(p, x, t, b);
            }
            continue;
        }
        for (x = x1; x <= x2 + 1; x++) {
            int t2 = 0, b2 = 0;
            if (x <= x2) {
                t2 = mem[pb + (uint32_t)x * 8 + sel];
                b2 = mem[pb + (uint32_t)x * 8 + sel + 1];
                if (t2 >= b2) t2 = b2 = 0;
            }
            /* rows that end here */
            for (y = t1; y < b1 && y < t2; y++) span(p, y, (int)rd32(SPANST + (uint32_t)y * 4), x - 1);
            for (y = b2 > t1 ? b2 : t1; y < b1; y++) span(p, y, (int)rd32(SPANST + (uint32_t)y * 4), x - 1);
            /* rows that start here */
            for (y = t2; y < b2 && y < t1; y++) wr32(SPANST + (uint32_t)y * 4, (uint32_t)x);
            for (y = b1 > t2 ? b1 : t2; y < b2; y++) wr32(SPANST + (uint32_t)y * 4, (uint32_t)x);
            t1 = t2;
            b1 = b2;
        }
    }
}

/* ═══════════════════════════ S: sprites ═══════════════════════════
 *
 * Every sprite is a flat strip: a face sprite across the camera's right
 * vector, a wall sprite along its own axis. Each is made a wall-like segment
 * (the same view maths as V's walls), sorted far to near and drawn column by
 * column with its see-through colour skipped. A column draws only in a visit
 * of the sprite's sector that covers it, between the rows that visit had
 * open, and only if the sector's own wall there is further away. */

static uint32_t spr_list;
static int nspr;

/* a world point into view space (as vertex() does for a wall's point) */
static void view_point(int x, int y, int *X, int *Z)
{
    int dx = x - cam_x, dy = y - cam_y;
    *X = ((IMULT(dy >> 2, cs) - IMULT(dx >> 2, sn)) >> 12) + ((IMULT(dy & 3, cs) - IMULT(dx & 3, sn)) >> 14);
    *Z = ((IMULT(dx >> 2, cs) + IMULT(dy >> 2, sn)) >> 12) + ((IMULT(dx & 3, cs) + IMULT(dy & 3, sn)) >> 14);
}

typedef struct {
    View v;
    int flip;                           /* texture u runs backwards */
} SprView;

/* sprite s as a segment in view: 0 if it is not on the screen */
static int sprite_view(uint32_t s, SprView *sv)
{
    int x = (int)rd32(s + SP_X), y = (int)rd32(s + SP_Y);
    int flags = rd8(s + SP_FLAGS), left = rd16s(s + SP_LEFT), width = rd16s(s + SP_WIDTH);
    int ax, ay, x1, y1, x2, y2, X1, Z1, X2, Z2, sxa, sxb, m, sh;
    View *v = &sv->v;
    if (flags & 1) {
        ax = rd16s(s + SP_AXX);
        ay = rd16s(s + SP_AXY);
    } else {                            /* across the view: the camera's right */
        ax = -sn;
        ay = cs;
    }
    x1 = x + (IMULT(clamp16(left), ax) >> 14);
    y1 = y + (IMULT(clamp16(left), ay) >> 14);
    x2 = x1 + (IMULT(clamp16(width), ax) >> 14);
    y2 = y1 + (IMULT(clamp16(width), ay) >> 14);
    view_point(x1, y1, &X1, &Z1);
    view_point(x2, y2, &X2, &Z2);
    sv->flip = (flags & 2) != 0;
    /* facing away (X1 Z2 - X2 Z1 >= 0): one-sided ones vanish, the rest turn round */
    if (IMULT(X1 >> 4, Z2 >> 4) - IMULT(X2 >> 4, Z1 >> 4) >= 0 && (flags & 1)) {
        int t;
        if (flags & 4) return 0;
        t = X1; X1 = X2; X2 = t;
        t = Z1; Z1 = Z2; Z2 = t;
        sv->flip = !sv->flip;
    }
    if (Z1 < NEARZ && Z2 < NEARZ) return 0;
    v->Xa = X1; v->Za = Z1; v->Xb = X2; v->Zb = Z2;
    if (Z1 < NEARZ) {
        int t = (int)FRAC((uint32_t)(NEARZ - Z1), (uint32_t)(Z2 - Z1), 15);
        if (t > 32767) t = 32767;
        v->Xa = X1 + MULF(X2 - X1, t);
        v->Za = NEARZ;
    } else if (Z2 < NEARZ) {
        int t = (int)FRAC((uint32_t)(NEARZ - Z2), (uint32_t)(Z1 - Z2), 15);
        if (t > 32767) t = 32767;
        v->Xb = X2 + MULF(X1 - X2, t);
        v->Zb = NEARZ;
    }
    if (v->Xa > v->Za && v->Xb > v->Zb) return 0;
    if (v->Xa < -v->Za && v->Xb < -v->Zb) return 0;
    sxa = project(v->Xa, v->Za);
    sxb = project(v->Xb, v->Zb);
    v->c1 = (sxa + 127) >> 8;
    v->c2 = ((sxb + 127) >> 8) - 1;
    if (v->c1 < 0) v->c1 = 0;
    if (v->c2 > COLS - 1) v->c2 = COLS - 1;
    if (v->c1 > v->c2) return 0;
    /* t along the segment counts from the unclipped first end, for u */
    m = abs(X1) | abs(Z1) | abs(X2) | abs(Z2);
    for (sh = 0; (m >> sh) >= 16384; sh++) ;
    v->s = sh;
    v->xas = X1 >> sh;
    v->zas = Z1 >> sh;
    v->dxs = (X2 >> sh) - v->xas;
    v->dz = (Z2 >> sh) - v->zas;
    return 1;
}

static void draw_sprite(uint32_t s, const SprView *sv)
{
    const View *v = &sv->v;
    uint32_t addr = rd32(s + SP_ADDR);
    int lh = rd8(s + SP_LH), w = rd16s(s + SP_W), h = rd16s(s + SP_H), yrep = rd16s(s + SP_YREP);
    int shade = rd8s(s + SP_SHADE), vis = rd8(s + SP_VIS), flags = rd8(s + SP_FLAGS);
    int htop = ((int)rd32(s + SP_ZTOP) - cam_z) >> 4, hbot = ((int)rd32(s + SP_ZBOT) - cam_z) >> 4;
    int x = v->c1, tn = view_tn(v, x), td = view_td(v, x);
    for (; x <= v->c2; x++, tn += 2 * v->zas, td -= 2 * v->dz) {
        int t15, Z, zz, u, i, u0 = 0, d0 = 0, ytop, ybot, r0, r1, L;
        uint32_t col, vstep, vv;
        Z = seg_z(tn, td, v->zas, v->dz, v->s);
        {   /* t again (seg_z keeps it to itself): u across the picture */
            int n = tn < 0 ? 0 : tn > td ? td : tn;
            uint32_t un = (uint32_t)n, ud = (uint32_t)td;
            if (td < 1) t15 = 32767;
            else if (ud < 0x10000) t15 = (int)DIVI(un << 15, ud);
            else if (ud < 0x100000) t15 = (int)DIVI(un << 11, ud >> 4);
            else t15 = (int)DIVI(un << 7, ud >> 8);
            if (t15 > 32767) t15 = 32767;
        }
        u = (int)(MULT((uint32_t)t15, (uint32_t)w) >> 15);
        if (u > w - 1) u = w - 1;
        if (sv->flip) u = w - 1 - u;
        /* the first visit through this column (near to far) whose wall lies
         * behind it: its open rows clip it (any sector, as Build) */
        {
            uint32_t ch = CHAIN + (uint32_t)x * CH_MAX * 4;
            int n = (int)rd32(ch);
            for (i = 1; i <= n; i++) {
                uint32_t e = rd32(ch + (uint32_t)i * 4);
                u0 = (int)(e >> 24);
                d0 = (int)((e >> 16) & 255);
                if (u0 < d0 && (int)((e & 0xFFFF) << 3) + 8 > Z) break;   /* (spclip) the rounded depth's upper bound */
            }
            if (i > n) continue;
        }
        ytop = row_of(htop, Z);
        ybot = row_of(hbot, Z);
        r0 = clampi(ytop, u0, d0);
        r1 = clampi(ybot, u0, d0);
        if (r0 >= r1) continue;
        zz = Z > 65535 ? 65535 : Z;
        L = clampi(shade + (IMULT(zz >> 2, vis) >> 12), 0, 31) >> 3;   /* (spr4) sprites: 4 shade copies */
        col = addr + ((uint32_t)(u << 2 | L) >> lh) * (uint32_t)h;   /* (pack) columns at their real height */
        vstep = DIVI(MULT((uint32_t)zz, 1638), (uint32_t)yrep);   /* texels a row: Z 4 / (yrepeat FY) */
        vv = MUL32(vstep, (uint32_t)(r0 - ytop));
        for (; r0 < r1; r0++, vv += vstep) {
            int tv = (int)(vv >> 16), c;
            if (tv > h - 1) tv = h - 1;
            if (flags & 8) tv = h - 1 - tv;
            c = mem[col + (uint32_t)tv];
            if (c != 255) put2(x, r0, c);
        }
    }
}

static void sprites(void)
{
    int order[MAXSPR], depth[MAXSPR], n = 0, i, j;
    SprView sv;
    for (i = 0; i < nspr && n < MAXSPR; i++) {      /* the ones in view, far to near */
        uint32_t s = spr_list + (uint32_t)i * SPR_SIZE;
        int d;
        if (!sprite_view(s, &sv)) continue;     /* (any sector: the chains clip it) */
        d = (sv.v.Za + sv.v.Zb) >> 1;
        for (j = n; j > 0 && depth[j - 1] < d; j--) {
            depth[j] = depth[j - 1];
            order[j] = order[j - 1];
        }
        depth[j] = d;
        order[j] = i;
        n++;
    }
    for (j = 0; j < n; j++) {
        uint32_t s = spr_list + (uint32_t)order[j] * SPR_SIZE;
        if (sprite_view(s, &sv)) draw_sprite(s, &sv);
    }
}

/* ═══════════════════════════ the host side ═════════════════════════ */

static uint32_t crc_tab[256];
static uint32_t crc(uint32_t c, const uint8_t *p, size_t n)
{
    size_t i;
    if (!crc_tab[1]) {
        uint32_t k, j, v;
        for (k = 0; k < 256; k++) {
            v = k;
            for (j = 0; j < 8; j++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            crc_tab[k] = v;
        }
    }
    c = ~c;
    for (i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 255] ^ (c >> 8);
    return ~c;
}
static void chunk(FILE *f, const char *type, const uint8_t *d, size_t n)
{
    uint8_t h[8];
    uint32_t c;
    h[0] = n >> 24; h[1] = n >> 16; h[2] = n >> 8; h[3] = n;
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    fwrite(d, 1, n, f);
    c = crc(crc(0, (const uint8_t *)type, 4), d, n);
    h[0] = c >> 24; h[1] = c >> 16; h[2] = c >> 8; h[3] = c;
    fwrite(h, 1, 4, f);
}
static void write_png(const char *path, const uint8_t *rgb, int w, int h)
{
    size_t raw = (size_t)h * (w * 3 + 1), blocks = (raw + 65534) / 65535, n = 2 + raw + blocks * 5 + 4, i, o = 0;
    uint8_t *z = malloc(n), *r = malloc(raw), hdr[13];
    uint32_t a = 1, b = 0;
    FILE *f = fopen(path, "wb");
    int y;
    for (y = 0; y < h; y++) {
        r[(size_t)y * (w * 3 + 1)] = 0;
        memcpy(r + (size_t)y * (w * 3 + 1) + 1, rgb + (size_t)y * w * 3, (size_t)w * 3);
    }
    z[o++] = 0x78; z[o++] = 1;
    for (i = 0; i < raw; i += 65535) {
        size_t len = raw - i < 65535 ? raw - i : 65535;
        z[o++] = i + len >= raw;
        z[o++] = len; z[o++] = len >> 8; z[o++] = ~len; z[o++] = (~len) >> 8;
        memcpy(z + o, r + i, len);
        o += len;
    }
    for (i = 0; i < raw; i++) { a = (a + r[i]) % 65521; b = (b + a) % 65521; }
    z[o++] = b >> 8; z[o++] = b; z[o++] = a >> 8; z[o++] = a;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    hdr[0] = 0; hdr[1] = 0; hdr[2] = w >> 8; hdr[3] = w; hdr[4] = 0; hdr[5] = 0; hdr[6] = h >> 8; hdr[7] = h;
    hdr[8] = 8; hdr[9] = 2; hdr[10] = 0; hdr[11] = 0; hdr[12] = 0;
    chunk(f, "IHDR", hdr, 13);
    chunk(f, "IDAT", z, o);
    chunk(f, "IEND", z, 0);
    fclose(f);
}

static uint32_t item(int n) { return DATA_BASE + rd32(DATA_BASE + (uint32_t)n * 8); }
static uint32_t item_len(int n) { return rd32(DATA_BASE + (uint32_t)n * 8 + 4); }

/* (skill) duke.c things_setup: an enemy above the skill (REFSKILL, the test
 * builds' 2) is left out; its lowest skill is in its lotag's bits 12-14 */
static int ref_skill_out(uint32_t r)
{
    int pic = rd16s(r + SP_PIC), sk = getenv("REFSKILL") ? atoi(getenv("REFSKILL")) : 2;
    if (pic != 1680 && pic != 1682 && pic != 1744 && pic != 2000 && pic != 2001 && pic != 1725) return 0;
    return ((rd16s(r + SP_LOTAG) & 0xFFFF) >> 12) > sk;
}

int main(int argc, char **argv)
{
    FILE *f;
    long n;
    uint8_t *rgb;
    int i, nsect, sect;
    uint32_t head;
    if (argc < 3) { fprintf(stderr, "ref data.bin out.png [x y z ang hor sect]\n"); return 1; }
    mem = calloc(1, 16 << 20);
    f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    CHECK(fread(mem + DATA_BASE, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    memcpy(mem + SECT, mem + item(2), item_len(2));
    memcpy(mem + WALL, mem + item(3), item_len(3));
    memcpy(mem + SLOPE, mem + item(4), item_len(4));
    {   /* the sprites the GPU is given (as duke.c does): not the hidden ones */
        uint32_t src = item(10) + 4, k, n = rd32(item(10));
        nspr = 0;
        for (k = 0; k < n && nspr < MAXSPR; k++)
            if (!(rd8(src + k * SPR_SIZE + SP_CST) & 4) && !ref_skill_out(src + k * SPR_SIZE))
                memcpy(mem + SPRITES + (uint32_t)nspr++ * SPR_SIZE, mem + src + k * SPR_SIZE, SPR_SIZE);
    }
    spr_list = SPRITES;
    {   /* the explosive sectors (SE 13) shut at the start, as duke.c does */
        uint32_t e = item(13), k;
        for (k = 0; k < rd32(e); k++) {
            uint32_t r = e + 4 + k * 20, s = SECT + (uint32_t)rd16s(r) * SECT_SIZE;
            if (rd16s(r + 6) == 512) wr32(s + (rd16s(r + 4) ? S_CEILZ : S_FLOORZ), rd32(r + 8));
            else { wr32(s + S_CEILZ, rd32(r + 8)); wr32(s + S_FLOORZ, rd32(r + 8)); }
        }
    }
    for (i = 0; i < 2048 * 12; i++) mem[VCACHE + i] = 0xFF;
    head = item(1);
    cam_x = (int)rd32(head);
    cam_y = (int)rd32(head + 4);
    cam_ang = rd16s(head + 12);
    sect = rd16s(head + 14);
    nsect = rd16s(head + 16);
    cam_z = (int)rd32(SECT + (uint32_t)sect * SECT_SIZE + S_FLOORZ) - (38 << 8);
    hor = VIEW_MID;
    if (argc >= 9) {
        cam_x = atoi(argv[3]); cam_y = atoi(argv[4]); cam_z = atoi(argv[5]);
        cam_ang = atoi(argv[6]); hor = atoi(argv[7]); sect = atoi(argv[8]);
    }
    (void)nsect;
    cam_sect = sect;
    cs = rd16s(item(7) + (uint32_t)((cam_ang + 512) & 2047) * 2);
    sn = rd16s(item(7) + (uint32_t)(cam_ang & 2047) * 2);
    tiles = item(5);
    skyaddr = rd32(item(6));
    {   /* the sky's horizon moves a quarter as much (Duke's parallaxyscale for LA) */
        int skyhor = VIEW_MID + (((hor - VIEW_MID) * 17408) >> 16);
        sky_v0 = 150 * 65536 - skyhor * 65536;
    }
    texstat = getenv("REFTEX") != 0;
    if (getenv("REFSWEEP")) {           /* many views: overflows, faults, undrawn pixels */
        int ox, oy, a, h, s, w, worst = 0, runs = 0, fails = 0, maxv = 0;
        uint32_t maxc = 0;
        int bx = cam_x, by = cam_y;
        sweeping = 1;
        for (ox = -6000; ox <= 6000; ox += 400)
            for (oy = -6000; oy <= 6000; oy += 400) {
                int x = bx + ox, y = by + oy, found = -1, s0;
                /* every sector holding (x, y): rooms stack over rooms in E1L1 */
                for (s0 = 0; s0 < nsect; s0++) {
                found = -1;
                for (s = s0; s < nsect && found < 0; s++) {      /* which sector? */
                    uint32_t sa = SECT + (uint32_t)s * SECT_SIZE;
                    int w0 = rd16s(sa + S_WALLPTR), wn = rd16s(sa + S_WALLNUM), cnt = 0;
                    for (w = w0; w < w0 + wn; w++) {
                        uint32_t wa = WALL + (uint32_t)w * WALL_SIZE, wb = WALL + (uint32_t)rd16s(wa + W_POINT2) * WALL_SIZE;
                        int64_t x1 = (int)rd32(wa) - x, y1 = (int)rd32(wa + 4) - y, x2 = (int)rd32(wb) - x, y2 = (int)rd32(wb + 4) - y;
                        if ((y1 < 0) != (y2 < 0)) {
                            int64_t c = x1 * y2 - x2 * y1;
                            if ((c > 0) == (y2 > 0)) cnt ^= 1;
                        }
                    }
                    if (cnt) found = s;
                }
                if (found < 0) break;
                s0 = found;
                for (a = 0; a < 2048; a += 128)
                    for (h = 40; h <= 160; h += 60) {
                        int miss = 0, r, c;
                        cam_x = x; cam_y = y; cam_ang = a; hor = h; cam_sect = found;
                        cam_z = (int)rd32(SECT + (uint32_t)found * SECT_SIZE + S_FLOORZ) - (38 << 8);
                        cs = rd16s(item(7) + (uint32_t)((a + 512) & 2047) * 2);
                        sn = rd16s(item(7) + (uint32_t)(a & 2047) * 2);
                        sky_v0 = 150 * 65536 - (VIEW_MID + (((h - VIEW_MID) * 17408) >> 16)) * 65536;
                        frame++;
                        fb = FB0;
                        memset(covered, 0, sizeof covered);
                        runs++;
                        if (setjmp(sweep_jmp)) {
                            fails++;
                            fprintf(stderr, "  at x %d y %d sect %d ang %d hor %d\n", x, y, found, a, h);
                            continue;
                        }
                        traverse();
                        if (nvisits > maxv) maxv = nvisits;
                        if (cmd - CMDS > maxc) maxc = cmd - CMDS;
                        walls();
                        planes();
                        fill_holes();
                        for (r = 0; r < ROWS; r++)
                            for (c = 0; c < COLS; c++) miss += !covered[r][c];
                        if (getenv("REFMISS") && miss > 0)
                            fprintf(stderr, "miss %d sect %d x %d y %d ang %d hor %d\n", miss, found, x, y, a, h);
                        if (nvisits >= MAXVISITS && getenv("REFCAP"))
                            fprintf(stderr, "cap: undrawn %d px at x %d y %d sect %d ang %d hor %d\n", miss, x, y, found, a, h);
                        if (miss > worst) {
                            worst = miss;
                            fprintf(stderr, "undrawn %d px at x %d y %d sect %d ang %d hor %d (%d visits)\n",
                                    miss, x, y, found, a, h, nvisits);
                        }
                    }
                }
            }
        fprintf(stderr, "sweep: %d views, %d failed, most visits %d, most cmd bytes %u, worst undrawn %d\n",
                runs, fails, maxv, maxc, worst);
        tex_print();
        return 0;
    }
    frame = 1;
    fb = FB0;
    memset(mem + FB0, 0, 64000);
    traverse();
    fprintf(stderr, "T: %d visits, %u cmd bytes, %u plane bytes\n", nvisits, cmd - CMDS, plane - PLANES);
    if (getenv("REFVIS")) {             /* the visit queue: k:sector[x1-x2]parent */
        int k;
        for (k = 0; k < nvisits; k++) {
            uint32_t q = VQUEUE + (uint32_t)k * 16;
            fprintf(stderr, "%d:%d[%d-%d]p%dz%dw%d ", k, (int)rd32(q), (int)rd32(q + 4) >> 16,
                    (int)rd32(q + 4) & 0xFFFF, (int)rd32(q + 8), (int)(rd32(q + 12) >> 12), (int)(rd32(q + 12) & 0xFFF));
        }
        fprintf(stderr, "\n");
    }
    walls();
    planes();
    fill_holes();
    sprites();
    rgb = malloc(PITCH * ROWS * 3);
    {
        uint32_t pal = item(0);
        for (i = 0; i < PITCH * ROWS; i++) {
            int c = mem[FB0 + i], w = rd16s(pal + (uint32_t)c * 2) & 0xFFFF;
            rgb[i * 3] = (uint8_t)((w >> 11) << 3);
            rgb[i * 3 + 1] = (uint8_t)((w & 63) << 2);
            rgb[i * 3 + 2] = (uint8_t)(((w >> 6) & 31) << 3);
            if (getenv("REFHOLE") && !covered[i / PITCH][i % PITCH]) {
                rgb[i * 3] = 255; rgb[i * 3 + 1] = 0; rgb[i * 3 + 2] = 255;   /* never drawn */
            }
        }
    }
    write_png(argv[2], rgb, PITCH, ROWS);
    if (getenv("REFCMDS")) {            /* T's records, to compare with a jagemu dump */
        FILE *r = fopen(getenv("REFCMDS"), "wb");
        fwrite(mem + CMDS, 1, CMDS_END - CMDS, r);
        fwrite(mem + PLANES, 1, PLANES_END - PLANES, r);
        fclose(r);
    }
    if (getenv("REFPB")) {              /* W's plane buffers (P's input): rows past the view in a
                                           GPU buffer once ran P's span table over its record */
        FILE *r = fopen(getenv("REFPB"), "wb");
        fwrite(mem + PLANEBUF, 1, (size_t)nvisits * PB_SIZE, r);
        fclose(r);
    }
    if (getenv("REFRAW")) {             /* the raw screen, to compare with a jagemu dump */
        FILE *r = fopen(getenv("REFRAW"), "wb");
        fwrite(mem + FB0, 1, PITCH * ROWS, r);
        fclose(r);
    }
    tex_print();                        /* (slopepc2) REFTEX on one view too */
    return 0;
}
