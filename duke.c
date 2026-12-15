/* duke.c - Duke Nukem 3D, E1L1 (Hollywood Holocaust), on the Atari Jaguar.
 *
 * A playable walk-through of the first map: it boots straight onto the
 * rooftop where Duke starts. No sound, menus, network, demos or monsters yet.
 * Built with Cobweb (see build.sh); the map and pictures are in the
 * cartridge at $820000 (assets.py; (cart) it was $900000).
 *
 * Who does what:
 *   68000  joypad, movement (walls, steps, gravity, jumping), doors, and the
 *          camera block for the GPU.
 *   GPU    the whole 3D view (gpu_core.s + overlays gpu_t.s, gpu_w.s,
 *          gpu_p.s; engine.h describes the frame).
 *   DSP    (dsp.s) keeps the screen: object list and CLUT at the top of
 *          every field (the 68000's video interrupt never fires on the
 *          user's console).
 *
 * Controls: D-pad up/down walk, left/right turn; A fire, B jump, C open
 * (doors); keypad 4/6 strafe, 2/8 look down/up, 5 look ahead.
 */

#include "engine.h"

#define REG16(a) (*(volatile unsigned short *)(a))
#define REG32(a) (*(volatile unsigned       *)(a))

#define VC     REG16(0xF00006)
#define OLP    REG32(0xF00020)
#define OBF    REG16(0xF00026)
#define VMODE  REG16(0xF00028)
#define BORD1  REG16(0xF0002A)
#define BORD2  REG16(0xF0002C)
#define CONFIG REG16(0xF14002)  /* JOYBUTS: bit 4 set = NTSC (was 0xF00036 = HVS, a write-only video register) */
#define HDB1   REG16(0xF00038)
#define HDB2   REG16(0xF0003A)
#define HDE    REG16(0xF0003C)
#define VDB    REG16(0xF00046)
#define VDE    REG16(0xF00048)
#define VI     REG16(0xF0004E)
#define BG     REG16(0xF00058)
#define INT1   REG16(0xF000E0)
#define CLUT   ((volatile unsigned short *)0xF00400)
#define JOYSTICK REG16(0xF14000)
#define JOYREAD  REG32(0xF14000)
#define G_FLAGS REG32(0xF02100)
#define G_PC    REG32(0xF02110)
#define G_CTRL  REG32(0xF02114)
#define D_FLAGS REG32(0xF1A100)
#define D_PC    REG32(0xF1A110)
#define D_CTRL  REG32(0xF1A114)

#define W 160                           /* wide pixels (VMODE PWIDTH 8): 160 fill the line, as Jaguar Doom */
#define H 200                           /* the screen's rows: the 3D view (ROWS) and the status bar */
#define SBAR_H (H - ROWS)
#define SBAR_RAM 0x1A8000u              /* the status bar's picture (the frame counter is drawn in it) */
#define SBAR_GAP 2                      /* black lines between the view and the bar: the DSP switches
                                           VMODE from PWIDTH 8 (the view) to PWIDTH 4 (the bar, 320
                                           wide) in them (dsp.s SPLIT_HL), so a line early or late
                                           shows nothing */
#define SBAR_W 320
#define BASE_X 8                        /* in wide pixels (16 of the bar's narrow ones) */
#define BASE_Y 40
#define PWIDTH (W / 8)

/* the DSP keeper's mailboxes (dsp.s) */
#define K_LISTREQ  (*(volatile unsigned *)0x17F000)
#define K_FIELDS   (*(volatile unsigned *)0x17F004)
#define K_CLUT_REQ (*(volatile unsigned *)0x17F008)
#define op_live       ((volatile unsigned *)0x17F100)
#define op_dsp_shadow ((volatile unsigned *)0x17F180)
#define op_stage      ((volatile unsigned *)0x17F200)
#define clut_shadow   ((volatile unsigned short *)0x17F300)
/* the GPU's (gpu_core.s) */
#define G_GO   (*(volatile unsigned *)0x17F010)
#define G_DONE (*(volatile unsigned *)0x17F028)
/* the GPU core's CORE_VARS ($F030F0): the frame it is drawing, and its phase
 * (1 V, 2 T, 3 W, 4 P, 5 S or done) */
#define GPU_FRAME (*(volatile unsigned *)0xF030F0)
#define GPU_PHASE (*(volatile unsigned *)0xF030F4)
#define SPRITES2 0x1B1000u              /* the second sprite list (JagRacer's two lists) */
static int spr_k;                       /* which list the next frame's goes in */
#define OVTAB  ((volatile unsigned *)0x17F030)
#define CAMB   ((volatile int *)CAM)
#define OVL_RAM 0x0C0000u               /* the overlays, copied here long-aligned */
#define GUN_RAM 0x1A0000u               /* (card3) the access card's three frames (to $1A7FFF, 32 KB: SBAR_RAM follows) */
#define KN_RAM 0x1B2000u                /* (knuckle) the knuckle-cracking frames 34-36 ((skycache) was $1C0000: to $1BB240, below JV_CAM) */
#define KN_RAM2 0x09B000u               /* (skycache) frame 37 and the fist (to $09F310) */
#define GUN_RAM2 0x130000u              /* (weap) the weapons' pictures, to $15FFFF (192 KB; assets.py checks) */
static void quiet(void);

/* the cartridge data (assets.py ITEMS) */
#define DATA ((const unsigned char *)DATA_BASE)
#define D_PAL   0
#define D_HEAD  1
#define D_SECT  2
#define D_WALL  3
#define D_SLOPE 4
#define D_TILES 5
#define D_SKY   6
#define D_SIN   7
#define D_STORE 8
#define D_GUN   9
#define D_SPRITES 10

static const unsigned char *item(int n)
{
    return DATA + ((const unsigned *)DATA)[n * 2];
}

static unsigned item_len(int n)
{
    return ((const unsigned *)DATA)[n * 2 + 1];
}

#ifdef GCC68K                            /* (gcc) blobs.S: the GPU and DSP programs */
extern const unsigned char gpu_blob[], gpu_blob_end[];
extern const unsigned char ovl_v[], ovl_v_end[], ovl_t[], ovl_t_end[], ovl_w[], ovl_w_end[];
extern const unsigned char ovl_p[], ovl_p_end[], ovl_s[], ovl_s_end[];
extern const unsigned char ovl_nv[], ovl_nv_end[];   /* (jsplit) */
#define JSPLIT 1                        /* (jsplit) Jerry does overlay V a frame ahead (GCC build only) */
#endif
/* a tight move.l loop */
unsigned cp_dst, cp_src, cp_n;
#ifdef GCC68K
static void copy_longs(unsigned dst, const unsigned char *src, unsigned bytes)
{
    volatile unsigned *d = (volatile unsigned *)dst;
    const unsigned *s = (const unsigned *)src;
    unsigned n = (bytes + 3) >> 2;
    while (n--) *d++ = *s++;
}
#else
static void copy_longs(unsigned dst, const unsigned char *src, unsigned bytes)
{
    cp_dst = dst;
    cp_src = (unsigned)src;
    cp_n = (bytes + 3) >> 2;
    if (!cp_n) return;
    asm("	movea.l	cp_src,a0\n"
        "	movea.l	cp_dst,a1\n"
        "	move.l	cp_n,d0\n"
        "	subq.l	#1,d0\n"
        "	move.l	d0,d1\n"
        "	swap	d1\n"
        "1:\n"
        "	move.l	(a0)+,(a1)+\n"
        "	dbra	d0,1b\n"
        "	dbra	d1,1b\n");
}
#endif

static void fill_longs(unsigned dst, unsigned value, unsigned bytes)
{
    volatile unsigned *p = (volatile unsigned *)dst;
    unsigned n = bytes >> 2;
    while (n--) *p++ = value;
}

/* ── display ──────────────────────────────────────────────────────────── */

/* One 8-bit bitmap object (4 longs at o); trans = colour 0 shows through */
static void bitmap_object(volatile unsigned *o, unsigned data, unsigned next, unsigned rows,
                          unsigned y, unsigned x, unsigned phrases, unsigned trans)
{
    unsigned link = next >> 3;
    o[0] = (data << 8) | (link >> 8);
    o[1] = (link << 24) | (rows << 14) | ((BASE_Y + y) << 4);
    o[2] = (phrases >> 4) | (trans ? 1u << 15 : 0);
    o[3] = (phrases << 28) | (phrases << 18) | (1u << 15) | (3u << 12) | (BASE_X + x);
}

/* the pistol's pictures (assets.py D_GUN) */
#define NGUN 39                         /* (weap) assets.py GUN_FRAMES: the weapons in Duke's hands */
#define GF_RELOAD 25                    /* (reload) 25-29 the pistol's reload */
#define GF_CARD 31                      /* (card) 31 the hand with the access card */
#define GF_KNUCK 34                     /* (knuckle) 34-37 CRACKKNUCKLES, at KN_RAM */
#define GF_FIST 38                      /* (nuke) FIST, after the knuckles at KN_RAM */
#define GF_CROSS 30                     /* (aim) the crosshair, at the view's centre (where bullets go) */
#define GF_RPG 3                        /* 0-2 the pistol (kb 0, 1, 2), 3-4 the RPG, 5-6 the kick, */
#define GF_KNEE 5                       /* 7-14 the shotgun, 15-17 the chaingun, 18-20 a pipe bomb */
#define GF_SHOT 7                       /* thrown, 21-23 the detonator, 24 nothing */
#define GF_CHAIN 15
#define GF_THROW 18
#define GF_REMOTE 21
#define GF_NONE 24
static int gun_w[NGUN], gun_h[NGUN], gun_ox[NGUN], gun_oy[NGUN];
static unsigned gun_data[NGUN];
static int gun_frame, gun_time;         /* the frame shown */
static int fist_t, no_cross;            /* (nuke) player.c fist_incs; the bonus screen hides the crosshair */
static int sin_(int a);
static int weapon, have_rpg, rpg_ammo;  /* weapon: 1 while the RPG is the one held (the tests read it) */
/* (weap) Duke's weapons: Budfolk's keypad 1-6 (Duke's own order) */
#define W_KNEE 0
#define W_PISTOL 1
#define W_SHOTGUN 2
#define W_CHAIN 3
#define W_RPG 4
#define W_BOMB 5
static int cur_w, have_w, wkb, w_remote, qkick, muzzle, k4t, k6t;
static int pistol_clip;                 /* (reload) shots since the last reload: 12 a clip */
static int knuck_t, crack_time = 777, knuck_clock;   /* (knuckle) player.c knuckle_incs, crack_time; tics played */
static int card_t, card_sw = -1;        /* (card) player.c access_incs (1-20), the access switch */
static const short card_y[21] = { 0, -8, -16, -32, -64, -84, -108, -108, -108, -108, -108, -108, -108, -108,
                                  -108, -108, -96, -72, -64, -32, -16 };   /* access_y */
static int chain_shell;                 /* (shells) chaingun shots: a casing every 3rd */
static int shot_ammo, chain_ammo, bomb_ammo;
static int p_health, p_armor, pistol_ammo;   /* (hud) shown on the status bar */
static int hud_shown[3];                /* what the bar shows now (-1: redraw) */
static int pickup_flash;                /* fields of the pickup's yellow flash */
static int bob_x, bob_y;                /* the walking sway: Duke pixels, x right, y down from rest */
static int w_sway, bob_cnt, bob_px, bob_py;   /* (sway) player.c weapon_sway, bobcounter, bobposx/y */

/* The object list: the 3D view, the pistol, STOP. The DSP takes it from
 * STAGE at the top of a field. */
static void show(unsigned fb)
{
    volatile unsigned *s = op_stage;
    unsigned live = (unsigned)op_live;
    int f = gun_frame, gx, gy, rows;
    unsigned data;
    while (K_LISTREQ) quiet();
    bitmap_object(s, fb, live + 16, ROWS, 0, 0, PWIDTH, 0);
    /* the status bar: 320 narrow pixels, XPOS in them (BASE_X wide = 2 x BASE_X narrow) */
    bitmap_object(s + 4, SBAR_RAM, live + 32, SBAR_H, ROWS + SBAR_GAP, BASE_X, SBAR_W / 8, 0);
    gx = gun_ox[f] + bob_x / 2;         /* (weap) where Duke draws it (assets.py) */
    gy = gun_oy[f] + bob_y;
    if (f >= GF_CARD && f < GF_KNUCK) { /* (card) the hand rises and falls (Duke's x + access_y / 4) */
        gx += card_y[card_t] / 8;
        gy += card_y[card_t];
    }
    if (f == GF_FIST) {                 /* (nuke) animatefist: x 222 - fisti, y 194 + sin((6 + fisti) << 7) >> 9 */
        int fi = fist_t > 32 ? 32 : fist_t;
        gx = gun_ox[f] - fi / 2;
        gy = gun_oy[f] + (sin_((6 + fi) << 7) >> 9);   /* (fist) Duke's 194 + ..., not 194 at fisti 0 (22 too high) */
    }
    rows = gun_h[f];
    data = gun_data[f];
    if (gy + gun_h[f] < ROWS && f != GF_KNEE && f != GF_KNEE + 1 && f != GF_NONE && (f < GF_CARD || f == GF_FIST))
        gy = ROWS - gun_h[f];           /* (hand) its bottom never above the status bar ((fist) the fist's too) */
    if (gy < 0) {                       /* (a shotgun pump reaches the top) */
        data += (unsigned)(-gy * gun_w[f]);
        rows += gy;
        gy = 0;
    }
    if (gy + rows > ROWS) rows = ROWS - gy;   /* (not over the status bar) */
    if (rows < 1) rows = 1;
    if (gx < 0) gx = 0;
    if (gx + gun_w[f] > W + 40) gx = W + 40 - gun_w[f];   /* (look) past the edge: the OP clips */
    bitmap_object(s + 8, data, live + 48, (unsigned)rows, (unsigned)gy, (unsigned)gx,
                  (unsigned)gun_w[f] / 8, 1);
    /* (aim) the crosshair over it, then STOP */
    f = no_cross ? GF_NONE : GF_CROSS;   /* (nuke) */
    bitmap_object(s + 12, gun_data[f], live + 64, (unsigned)gun_h[f], (unsigned)gun_oy[f],
                  (unsigned)gun_ox[f], (unsigned)gun_w[f] / 8, 1);
    s[16] = 0;                          /* STOP */
    s[17] = 4;
    s[18] = 0;
    s[19] = 0;
    K_LISTREQ = 1;
}

/* Wait off the bus: the 68000 fetches every instruction from DRAM, so a
 * tight poll loop is a DRAM access every few cycles, closing the GPU's
 * DRAM page. A DIVU runs ~80 cycles on one 4-byte fetch; eight of them
 * between polls keep the 68000 off the bus ~85% of the time. (STOP would
 * be better but needs a 68000 interrupt, which this console never takes.) */
static void quiet(void)
{
    asm("	move.l	d0,-(sp)\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	moveq	#127,d0\n	divu	#3,d0\n"
        "	move.l	(sp)+,d0\n");
}

/* ── the status bar and its frame counter (in KEYS' place) ── */
#define D_SBAR 15
static const unsigned char *sbar_glyphs;
static int sbar_w;

static void sbar_setup(void)
{
    const unsigned char *b = item(D_SBAR);
    int w = *(const short *)b, h = *(const short *)(b + 2);
    sbar_w = w;
    copy_longs(SBAR_RAM, b + 4, (unsigned)(w * h));
    sbar_glyphs = b + 4 + w * h;
}

/* the frame rate, fps10 = frames a second x 10, as "NN.N" over the word KEYS */
static void sbar_fps(int fps10)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    int x, y, k, g[4], gw[4], n = 0;
    if (fps10 > 999) fps10 = 999;
    if (fps10 >= 100) { g[n] = fps10 / 100; gw[n++] = 8; }
    g[n] = (fps10 / 10) % 10; gw[n++] = 8;
    g[n] = 10; gw[n++] = 5;
    g[n] = fps10 % 10; gw[n++] = 8;
    for (y = 1; y < 12; y++)                /* KEYS' plate, black (full-width columns) */
        for (x = 270; x < 302; x++) bar[y * sbar_w + x] = 0;
    x = 301 - (n == 4 ? 29 : 21);
    for (k = 0; k < n; k++) {
        const unsigned char *gl = sbar_glyphs + g[k] * 80;
        int r, c;
        for (r = 0; r < 10; r++)
            for (c = 0; c < gw[k]; c++)
                bar[(2 + r) * sbar_w + x + c] = gl[r * 8 + c];
        x += gw[k];
    }
}

/* (hud) a number on the status bar as Duke draws it (game.c digitalnumber:
 * DIGITALNUM, centred on x, its top at row 17 of the bar: health x 32,
 * armor 62, ammo 208), the plate under it put back first */
static void sbar_num(int xc, int v)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    const unsigned char *pic = item(D_SBAR) + 4;
    int g[3], n = 0, x, y, k, r, c;
    if (v < 0) v = 0;
    if (v > 999) v = 999;
    if (v >= 100) g[n++] = v / 100;
    if (v >= 10) g[n++] = (v / 10) % 10;
    g[n++] = v % 10;
    for (y = 16; y < 28; y++)
        for (x = xc - 14; x < xc + 14; x++) bar[y * sbar_w + x] = pic[y * sbar_w + x];
    x = xc - n * 4;
    for (k = 0; k < n; k++) {
        const unsigned char *gl = sbar_glyphs + g[k] * 80;
        for (r = 0; r < 10; r++)
            for (c = 0; c < 8; c++)
                if (gl[r * 8 + c]) bar[(17 + r) * sbar_w + x + c] = gl[r * 8 + c];
        x += 8;
    }
}

/* (wlist) Duke's weapon list (game.c weapon_amounts at 96, 182 in his 320 x 200:
 * "2:48/200" rows, the one held now bright, ones not held dark), redrawn
 * when a weapon or an ammo count changes */
static int wl_shown[8];

static void wl_glyph(int x, int y, int set, int g)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    const unsigned char *t = sbar_glyphs + 11 * 80;
    const unsigned char *gl = t + 24 + (set * 12 + g) * 20;
    int r, c;
    x += (signed char)t[g * 2];
    y += (signed char)t[g * 2 + 1] - (200 - SBAR_H);
    for (r = 0; r < 5; r++)
        for (c = 0; c < 4; c++)
            if (gl[r * 4 + c]) bar[(y + r) * sbar_w + x + c] = gl[r * 4 + c];
}

/* v's digits, its last at x (4 columns a digit) */
static void wl_right(int x, int y, int st, int v)
{
    do { wl_glyph(x, y, st, v % 10); x -= 4; v /= 10; } while (v);
}

/* weaponnum999 (three-digit counts) and weaponnum (two) */
static void wl_row(int ind, int x, int y, int n1, int n2, int st, int big)
{
    wl_glyph(x - 7, y, 3 + st, ind);
    if (big) {
        wl_glyph(x - 4, y, st, 10);
        wl_glyph(x + 13, y, st, 11);
        wl_right(x + 8, y, st, n1);
        wl_right(n2 > 9 && n2 < 100 ? x + 21 : x + 25, y, st, n2);   /* (as Duke: 2 digits at 17, 21) */
    } else {
        if (n1 > 99) n1 = 99;
        if (n2 > 99) n2 = 99;
        wl_glyph(x - 3, y, st, 10);
        wl_glyph(x + 9, y, st, 11);
        wl_right(x + 4, y, st, n1);
        wl_right(n2 > 9 ? x + 17 : x + 13, y, st, n2);
    }
}

#define WL_ST(w) (cur_w == (w) ? 0 : ((have_w >> (w)) & 1) ? 1 : 2)

static void wl_update(void)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    const unsigned char *pic = item(D_SBAR) + 4;
    int v[8], k, x, y, ch = 0, rpg;
    rpg = cur_w == W_RPG ? 0 : (have_rpg || ((have_w >> W_RPG) & 1)) ? 1 : 2;
    v[0] = cur_w;
    v[1] = have_w + (have_rpg << 8);
    v[2] = pistol_ammo;
    v[3] = shot_ammo;
    v[4] = chain_ammo;
    v[5] = rpg_ammo;
    v[6] = bomb_ammo;
    v[7] = 0;
    for (k = 0; k < 8; k++)
        if (v[k] != wl_shown[k]) { wl_shown[k] = v[k]; ch = 1; }
    if (!ch) return;
    for (y = 178 - (200 - SBAR_H); y < 196 - (200 - SBAR_H); y++)   /* the plate, as the picture has it */
        for (x = 85; x < 190; x++) bar[y * sbar_w + x] = pic[y * sbar_w + x];
    wl_row(2, 96, 182, pistol_ammo, 200, cur_w == W_PISTOL ? 0 : 1, 1);
    wl_row(3, 96, 188, shot_ammo, 50, WL_ST(W_SHOTGUN), 1);
    wl_row(4, 96, 194, chain_ammo, 200, WL_ST(W_CHAIN), 1);
    wl_row(5, 135, 182, rpg_ammo, 50, rpg, 0);
    wl_row(6, 135, 188, bomb_ammo, 50, cur_w == W_BOMB ? 0 : (bomb_ammo && ((have_w >> W_BOMB) & 1)) ? 1 : 2, 0);
    wl_row(7, 135, 194, 0, 50, 2, 0);   /* shrinker, devastator, tripbomb, freezer: not in E1L1 */
    wl_row(8, 166, 182, 0, 99, 2, 0);
    wl_row(9, 166, 188, 0, 10, 2, 0);
    wl_row(0, 166, 194, 0, 99, 2, 0);
}

/* (inv) Duke's inventory (player.c, game.c coolgaugetext): 1 first aid,
 * 2 steroids, 3 holoduke, 4 jetpack, 5 night vision, 6 scuba, 7 boots.
 * Picking one up fills it (USER.CON amounts) and makes it the one shown;
 * keypad 8 uses it, 9 shows the next. Amounts drain a tic while on. */
#define INV_N 8
static int inv[INV_N], inv_icon, holo_on, jet_on, heat_on, inv_shown[3];
static const int inv_full[INV_N] = { 0, 100, 400, 2400, 1600, 1200, 6400, 200 };
static const unsigned char inv_patch_of[INV_N] = { 0, 0, 1, 2, 4, 6, 8, 9 };

static void inv_hud(void)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    const unsigned char *pic = item(D_SBAR) + 4;
    const unsigned char *pt;
    int k = inv_icon, st, pc, x, y;
    st = k == 3 ? holo_on : k == 4 ? jet_on != 0 : k == 5 ? heat_on : 0;
    pc = k == 1 ? inv[1] : k == 2 ? (inv[2] + 3) >> 2 : k == 3 ? (inv[3] + 15) / 24 : k == 4 ? (inv[4] + 15) >> 4
       : k == 5 ? inv[5] / 12 : k == 6 ? (inv[6] + 63) >> 6 : k == 7 ? inv[7] >> 1 : 0;
    if (k == inv_shown[0] && st == inv_shown[1] && pc == inv_shown[2]) return;
    inv_shown[0] = k;
    inv_shown[1] = st;
    inv_shown[2] = pc;
    pt = sbar_glyphs + 11 * 80 + 24 + 6 * 12 * 20 + (inv_patch_of[k] + (k >= 3 && k <= 5 ? st : 0)) * (36 * 19);
    for (y = 0; y < 19; y++)
        for (x = 0; x < 36; x++)
            bar[(179 - (200 - SBAR_H) + y) * sbar_w + 231 + x] = k ? pt[y * 36 + x] : pic[(179 - (200 - SBAR_H) + y) * sbar_w + 231 + x];
    if (k) wl_right(258, 194, 0, pc);   /* invennum(254, 194) */
}

/* the bar's numbers, redrawn when they change */
static void hud_update(void)
{
    int v[3], k;
    wl_update();                        /* (wlist) */
    inv_hud();                          /* (inv) */
    v[0] = p_health;
    v[1] = p_armor;
    v[2] = cur_w == W_PISTOL ? pistol_ammo : cur_w == W_SHOTGUN ? shot_ammo : cur_w == W_CHAIN ? chain_ammo
         : cur_w == W_RPG ? rpg_ammo : cur_w == W_BOMB ? bomb_ammo : 0;
    for (k = 0; k < 3; k++)
        if (v[k] != hud_shown[k]) {
            sbar_num(k == 0 ? 32 : k == 1 ? 62 : 208, v[k]);
            hud_shown[k] = v[k];
        }
}

/* (ctrl) the frame counter off: KEYS' plate as the picture has it */
static void sbar_fps_off(void)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    const unsigned char *pic = item(D_SBAR) + 4;
    int x, y;
    for (y = 1; y < 12; y++)
        for (x = 270; x < 302; x++) bar[y * sbar_w + x] = pic[y * sbar_w + x];
}

/* ── the stage timer (keypad 1): how long the GPU spent in each overlay ──
 * Six numbers in fields (1/60 s), averaged over half a second, left to right
 * V (visibility), T (wall/plane records), W (walls + sky), P (floors and
 * ceilings), S (sprites), and the GPU's idle gap between frames (waiting for
 * the 68000). From PTIME2 ($18BF00: each phase's start and the end, FIELDS
 * << 16 | VC, written by gpu_core.s). VC's wrap is measured, not assumed. */
#define TM_X0 104                       /* the strip it covers: x TM_X0 .. 267, rows 0 .. 13 */
#define TM_X1 268
#define TM_SLOT 27                      /* each number's room: 21 pixels + a 6-pixel gap */
static int timer_on, timer_dirty;
static int vc_max;                      /* the highest VC seen: the field is vc_max + 1 half-lines */
static int tm_sum[6], tm_n, tm_prev_end, tm_prev_ok;
#define VC_TRACK() do { int v_ = (int)(VC & 0x7FF); if (v_ > vc_max) vc_max = v_; } while (0)

/* one value, v10 = tenths of a field (0 .. 99), as "N.N" at x */
static void sbar_tenths(int x, int v10)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    int g[3], gw[3], k, r, c;
    if (v10 < 0) v10 = 0;
    if (v10 > 99) v10 = 99;
    g[0] = v10 / 10; gw[0] = 8;
    g[1] = 10; gw[1] = 5;
    g[2] = v10 % 10; gw[2] = 8;
    for (k = 0; k < 3; k++) {
        const unsigned char *gl = sbar_glyphs + g[k] * 80;
        for (r = 0; r < 10; r++)
            for (c = 0; c < gw[k]; c++)
                bar[(2 + r) * sbar_w + x + c] = gl[r * 8 + c];
        x += gw[k];
    }
}

/* the strip back as the status bar picture has it (timer off) */
static void sbar_restore_strip(void)
{
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    const unsigned char *pic = item(D_SBAR) + 4;
    int x, y;
    for (y = 0; y < 14; y++)
        for (x = TM_X0; x < TM_X1; x++) bar[y * sbar_w + x] = pic[y * sbar_w + x];
}

/* a PTIME stamp in half-lines (m: half-lines a field) */
static int tm_hl(unsigned s, int m)
{
    return (int)(s >> 16) * m + (int)(s & 0x7FF);
}

/* after G_GO: add the frame the GPU just finished (PTIME2 holds it until it
 * finishes the next one) */
static void timer_frame(void)
{
    volatile unsigned *pt = (volatile unsigned *)0x18BF00;
    int m = vc_max >= 400 ? vc_max + 1 : 525;
    int t[6], d[6], j, ok = 1;
    for (j = 0; j < 6; j++) t[j] = tm_hl(pt[j], m);
    for (j = 0; j < 5; j++) {
        d[j] = t[j + 1] - t[j];
        if (d[j] < 0 || d[j] > 60 * m) ok = 0;
    }
    d[5] = tm_prev_ok ? t[0] - tm_prev_end : 0;
    if (d[5] < 0 || d[5] > 60 * m) d[5] = 0;
    tm_prev_end = t[5];
    tm_prev_ok = ok;
    if (!ok) return;
    for (j = 0; j < 6; j++) tm_sum[j] += d[j];
    tm_n++;
}

/* every half second (with the fps): draw the averages, or put the bar back */
static void timer_show(void)
{
    int m = vc_max >= 400 ? vc_max + 1 : 525, j, x;
    unsigned char *bar = (unsigned char *)SBAR_RAM;
    if (timer_dirty && !timer_on) sbar_restore_strip();
    if (timer_on && tm_n) {
        if (timer_dirty) {              /* black under the numbers, once (each digit then
                                           paints its own cell: no blink between updates) */
            for (j = 0; j < 14; j++)
                for (x = TM_X0; x < TM_X1; x++) bar[j * sbar_w + x] = 0;
        }
        x = TM_X0 + 2;
        for (j = 0; j < 6; j++) {
            sbar_tenths(x, (tm_sum[j] * 10 + (tm_n * m >> 1)) / (tm_n * m));
            x += TM_SLOT;
        }
        timer_dirty = 0;
    } else if (!timer_on)
        timer_dirty = 0;
    for (j = 0; j < 6; j++) tm_sum[j] = 0;
    tm_n = 0;
}

static void wait_field(void)
{
    unsigned seen = K_FIELDS;
    while (K_FIELDS == seen) quiet();
}

/* the palette, brightened by flash/16 (the muzzle flash), at the next field */
/* (bright) Duke's brightness: the palette through Build's britable curve
 * (D_BRIGHT: 8 levels of 64 entries), level 0 = the palette as it is */
#define D_BRIGHT 20
static int bright_lv;
static void set_palette(int flash)
{
    const unsigned short *p = (const unsigned short *)item(D_PAL);
    const unsigned char *bt = item(D_BRIGHT) + bright_lv * 64;
    int i;
    while (K_CLUT_REQ) quiet();
    for (i = 0; i < 256; i++) {
        unsigned c = p[i];
        {
            int r = (int)(c >> 11), b = (int)((c >> 6) & 31), g = (int)(c & 63);
            r = bt[(r << 1) | (r >> 4)] >> 1;
            b = bt[(b << 1) | (b >> 4)] >> 1;
            g = bt[g];
            c = (unsigned)(r << 11 | b << 6 | g);
        }
        if (flash == 64) {              /* (nuke) the blast: most of the way to white */
            int r = (int)(c >> 11), b = (int)((c >> 6) & 31), g = (int)(c & 63);
            r += ((31 - r) * 3) >> 2;
            b += ((31 - b) * 3) >> 2;
            g += ((63 - g) * 3) >> 2;
            c = (unsigned)(r << 11 | b << 6 | g);
        } else if (flash >= 16) {       /* (ai) 16 + l: hurt, red; 32: night vision, green */
            int r = (int)(c >> 11), b = (int)((c >> 6) & 31), g = (int)(c & 63), l = flash - 16;
            if (flash >= 32) {
                r >>= 2;
                b >>= 2;
                g += (63 - g) >> 1;
            } else {
                r += ((31 - r) * l) >> 4;
                g -= (g * l) >> 4;
                b -= (b * l) >> 4;
            }
            c = (unsigned)(r << 11 | b << 6 | g);
        } else if (flash) {
            int r = (int)(c >> 11), b = (int)((c >> 6) & 31), g = (int)(c & 63);
            r += ((31 - r) * flash) >> 4;
            b += ((31 - b) * flash) >> 5;
            g += ((63 - g) * flash) >> 4;
            c = (unsigned)(r << 11 | b << 6 | g);
        }
        clut_shadow[i] = (unsigned short)c;
    }
    K_CLUT_REQ = 1;
}

static void gpu_boot(void)
{
    G_CTRL = 0;
    G_FLAGS = 0;
#ifdef GCC68K
    copy_longs(0xF03000u, gpu_blob, (unsigned)(gpu_blob_end - gpu_blob));
#else
    asm("	lea	gpu_blob,a0\n"
        "	lea	$F03000,a1\n"
        "	move.w	#((gpu_blob_end-gpu_blob+3)/4)-1,d0\n"
        "gpu_copy:\n"
        "	move.l	(a0)+,(a1)+\n"
        "	dbra	d0,gpu_copy\n"
        "	bra	gpu_loaded\n"
        "	.long\n"
        "gpu_blob:\n"
        "	.incbin	\"gpu_core.bin\"\n"
        "gpu_blob_end:\n"
        "	.even\n"
        "gpu_loaded:\n");
#endif
    G_PC = 0xF03000u;
    G_CTRL = 1;
}

/* the overlays into DRAM, long-aligned, and their table for the core */
unsigned ov_v, ov_v_end, ov_t, ov_t_end, ov_w, ov_w_end, ov_p, ov_p_end, ov_s, ov_s_end;
static unsigned js_ov[4];               /* (jsplit) overlay V's (DRAM address, longs), its stand-in's */
static void overlays(void)
{
    unsigned dst = OVL_RAM;
#ifdef GCC68K
    ov_v = (unsigned)ovl_v; ov_v_end = (unsigned)ovl_v_end;
    ov_t = (unsigned)ovl_t; ov_t_end = (unsigned)ovl_t_end;
    ov_w = (unsigned)ovl_w; ov_w_end = (unsigned)ovl_w_end;
    ov_p = (unsigned)ovl_p; ov_p_end = (unsigned)ovl_p_end;
    ov_s = (unsigned)ovl_s; ov_s_end = (unsigned)ovl_s_end;
#else
    asm("	move.l	#ovl_v,ov_v\n"
        "	move.l	#ovl_v_end,ov_v_end\n"
        "	move.l	#ovl_t,ov_t\n"
        "	move.l	#ovl_t_end,ov_t_end\n"
        "	move.l	#ovl_w,ov_w\n"
        "	move.l	#ovl_w_end,ov_w_end\n"
        "	move.l	#ovl_p,ov_p\n"
        "	move.l	#ovl_p_end,ov_p_end\n"
        "	move.l	#ovl_s,ov_s\n"
        "	move.l	#ovl_s_end,ov_s_end\n"
        "	bra	ovl_loaded\n"
        "	.long\n"
        "ovl_v:\n"
        "	.incbin	\"gpu_v.bin\"\n"
        "ovl_v_end:\n"
        "	.even\n"
        "ovl_t:\n"
        "	.incbin	\"gpu_t.bin\"\n"
        "ovl_t_end:\n"
        "	.even\n"
        "ovl_w:\n"
        "	.incbin	\"gpu_w.bin\"\n"
        "ovl_w_end:\n"
        "	.even\n"
        "ovl_p:\n"
        "	.incbin	\"gpu_p.bin\"\n"
        "ovl_p_end:\n"
        "	.even\n"
        "ovl_s:\n"
        "	.incbin	\"gpu_s.bin\"\n"
        "ovl_s_end:\n"
        "	.even\n"
        "ovl_loaded:\n");
#endif
    copy_longs(dst, (const unsigned char *)ov_v, ov_v_end - ov_v);
    OVTAB[0] = dst;
    OVTAB[1] = (ov_v_end - ov_v + 3) >> 2;
    dst += 0x1000;
    copy_longs(dst, (const unsigned char *)ov_t, ov_t_end - ov_t);
    OVTAB[2] = dst;
    OVTAB[3] = (ov_t_end - ov_t + 3) >> 2;
    dst += 0x1000;
    copy_longs(dst, (const unsigned char *)ov_w, ov_w_end - ov_w);
    OVTAB[4] = dst;
    OVTAB[5] = (ov_w_end - ov_w + 3) >> 2;
    dst += 0x1000;
    copy_longs(dst, (const unsigned char *)ov_p, ov_p_end - ov_p);
    OVTAB[6] = dst;
    OVTAB[7] = (ov_p_end - ov_p + 3) >> 2;
    dst += 0x1000;
    copy_longs(dst, (const unsigned char *)ov_s, ov_s_end - ov_s);
    OVTAB[8] = dst;
    OVTAB[9] = (ov_s_end - ov_s + 3) >> 2;
#ifdef JSPLIT
    dst += 0x1000;                      /* (jsplit) V's stand-in (gpu_nv.s), $0C5000 */
    copy_longs(dst, ovl_nv, (unsigned)(ovl_nv_end - ovl_nv));
    js_ov[0] = OVTAB[0];
    js_ov[1] = OVTAB[1];
    js_ov[2] = dst;
    js_ov[3] = (unsigned)(ovl_nv_end - ovl_nv + 3) >> 2;
#endif
}

/* (audio) sound effects: requests to the DSP's mixer (dsp.s). SNDQ in DRAM:
 * [0] requests made, [1] the D_SOUND item, [4 + (n & 15)] request n: sound |
 * volume (0-256) << 16. The order is assets.py SOUNDS. */
#define D_SOUND 21
#define SNDQ ((volatile unsigned *)0x17F500)
#define SND_PISTOL 0
#define SND_SHOTGUN 1
#define SND_CHAINGUN 2
#define SND_RPG 3
#define SND_EXPLODE 4
#define SND_KICK 5
#define SND_CLIPOUT 6
#define SND_CLIPIN 7
#define SND_COCK 8
#define SND_SELECT 9
#define SND_RICOCHET 10
#define SND_GETWEAPON 11                /* 11-14: Duke's four lines */
#define SND_GETITEM 15
#define SND_SWITCH 16
#define SND_SLIDEDOOR 17
#define SND_OPENDOOR 18
#define SND_EDOOR 19
#define SND_ELEV_ON 20
#define SND_ELEV_OFF 21
#define SND_VENT 22
#define SND_LAND 23
#define SND_GRUNT 24
#define SND_BOUNCE 25
#define SND_PAY 26
#define SND_LASER 29                    /* (sfx) PRED_ATTACK */
#define SND_RECOG 30                    /* (sfx) 30-32 the trooper's sight, pain, death; 33-35 the pig cop's */
#define SND_PAIN 36                     /* (sfx) Duke hurt: 36-39 */
#define SND_DEAD 40
#define SND_JETON 41
#define SND_JETOFF 42
#define SND_DRINK 43                    /* (drink) DUKE_DRINKING */
#define SND_GURGLE 44                   /* (drink) WATER_GURGLE, 3 s (78 tics) */
#define SND_WIND 45                     /* (amb) 45-48: WIND_AMBIENCE, FIRE_CRACKLE, GENERIC_AMBIENCE11 (the projector), WAR_AMBIENCE1 */
#define snd_amb(id, vol) snd((int)((unsigned)(id) | 0x40000000u), (vol))   /* (amb) the mixer's ambience voice (4) */
#define SND_FLUSH 28                    /* (toilet) */
#define SND_GLASS 27                    /* (break) */
#define SND_SHIP 52                     /* (shipsnd) WAR_AMBIENCE2: the ship flying off in flames */
#define SND_BEG 53                      /* (suffer) LIZARD_BEG */
#define SND_LANDHURT 54                 /* (fall) DUKE_LAND_HURT */
#define SND_SCREAM 55                   /* (fall) DUKE_SCREAM */
#define SND_SEARCH 56                   /* (snd) DUKE_SEARCH (pain87), DUKE_SEARCH2 57 ("what's this?", whrsit05) */
#define SND_KNUCKLE 49                  /* (knuckle) DUKE_CRACK_FIRST; 50, 51 DUKE_CRACK, DUKE_CRACK2 (his lines) */
static unsigned snd_n;
/* (mix) Duke's own voice (hurt, killed, a jump's grunt, his lines) plays
 * in the mixer's voice 0, which nothing else takes (dsp.s: bit 31) */
#define SND_OWN 0x20000000              /* (snd) dsp.s: not quieted under Duke's voice */
static void snd(int id, int vol)
{
    if ((unsigned)id <= SND_SELECT && id != SND_EXPLODE)
        id |= SND_OWN;                  /* (snd) his weapons (fire, kick, clip out / in, cock, select): the
                                         * opening reload was a quarter loud under his start line */
    SNDQ[4 + (snd_n & 15)] = (unsigned)id | (unsigned)vol << 16;   /* (mix) id may carry bit 31 */
    snd_n++;
    SNDQ[0] = snd_n;
}

/* (dvoice) Duke's voice (the mixer's voice 0) has one sound at a time: a new
 * one replaces the one playing. Ranks: 3 dying, the fall scream; 2 his lines
 * ("Those alien bastards", the pickup lines, the knuckle lines); 1 grunts,
 * pain, drinking. A lower rank waits out (is dropped while) a higher one
 * still playing, so a jump or a hit no longer cuts his line short */
static unsigned dv_end;
static int dv_rank;
static void snd_duke(int id, int vol)
{
    int r = (id == SND_DEAD || id == SND_SCREAM) ? 3
          : (id == SND_PAY || (id >= SND_GETWEAPON && id <= SND_GETWEAPON + 3) || id == SND_KNUCKLE + 1 || id == SND_KNUCKLE + 2) ? 2 : 1;
    const unsigned *t = (const unsigned *)item(D_SOUND);
    unsigned now = K_FIELDS, len;
    if (r < dv_rank && (int)(dv_end - now) > 0) return;
    len = (unsigned)id < t[0] ? t[2 + 2 * id] * 60u / 10934u + 2u : 0u;   /* its length in fields (60 a second: long enough at 50 too) */
    dv_rank = r;
    dv_end = now + len;
    snd((int)((unsigned)id | 0x80000000u), vol);
}

/* (jsplit) Jerry works out the next frame's visits (overlay V: dsp_v.s, made
 * from gpu_v.s) while the GPU draws this one. The 68000 starts it once the
 * GPU is past T (RUNS, WCACHE free) and things_to_gpu has read VQUEUE: the
 * next camera into JV_CAM, a new stamp into the DSP's VREQ. Before G_GO it
 * waits for the stamp in JS_DONE; if the camera is still the one sent, the
 * GPU runs a stand-in for V (gpu_nv.s) and VNV gets Jerry's count, else the
 * GPU does V itself. A Jerry that doesn't answer in 8 fields is restarted. */
#define JS_VREQ  (*(volatile unsigned *)0xF1CF10)
#define JS_VLAST (*(volatile unsigned *)0xF1CF14)
#define JV_CAM   ((volatile int *)0x1BC900)
#define JS_DONE  (*(volatile unsigned *)0x1BCA08)
#define JS_VNV   (*(volatile int *)0x1BCA0C)
#define JS_STATS ((volatile unsigned *)0x17F0C0)   /* for tests: frames Jerry did, camera changed, timeouts */
static unsigned js_n, js_pending, js_off;   /* (jswitch) js_off: # + 0 turned the split off (the GPU does V) */
#define CART_DSP  0xDF0000u              /* (jsplit) dsp.bin and dsp_v.bin: the 68000 program has no room (build.sh) */
#define CART_DSPV 0xDF1000u
static int js_px, js_py, js_ang, js_sect;
static void dsp_boot(void)
{
    snd_n = 0;                          /* (audio) the queue, before the mixer starts */
    SNDQ[0] = 0;
    SNDQ[1] = (unsigned)item(D_SOUND);
    D_CTRL = 0;
    D_FLAGS = 0;
#ifdef GCC68K
    copy_longs(0xF1B000u, (const unsigned char *)CART_DSP, 1792);    /* (jsplit) from the cartridge's tail (build.sh) */
#ifdef JSPLIT
    copy_longs(0xF1B700u, (const unsigned char *)CART_DSPV, 2304);  /* (jsplit) overlay V */
    JS_VREQ = 0;
    JS_VLAST = 0;
    JS_DONE = 0;
    js_n = 0;
    js_pending = 0;
#endif
#else
    asm("	lea	dsp_blob,a0\n"
        "	lea	$F1B000,a1\n"
        "	move.w	#((dsp_blob_end-dsp_blob+3)/4)-1,d0\n"
        "dsp_copy:\n"
        "	move.l	(a0)+,(a1)+\n"
        "	dbra	d0,dsp_copy\n"
        "	bra	dsp_loaded\n"
        "	.long\n"
        "dsp_blob:\n"
        "	.incbin	\"dsp.bin\"\n"
        "dsp_blob_end:\n"
        "	.even\n"
        "dsp_loaded:\n");
#endif
    D_PC = 0xF1B000u;
    D_CTRL = 1;
}

/* ── joypad ──────────────────────────────────────────────────────────── */

#define PAD_UP 1
#define PAD_DOWN 2
#define PAD_LEFT 4
#define PAD_RIGHT 8
#define PAD_A 16
#define PAD_B 32
#define PAD_C 64
#define PAD_PAUSE 128
#define PAD_OPTION 256
#define PAD_K4 512
#define PAD_K6 1024
#define PAD_K2 2048
#define PAD_K8 4096
#define PAD_K5 8192
#define PAD_K1 16384
#define PAD_K3 32768                    /* (ctrl) Budfolk's layout: keypad 1-6 weapons, 7 kick, */
#define PAD_K7 65536                    /* 8 use, 9 next item, 0 the frame counter, * crouch, */
#define PAD_K9 131072                   /* # the stage timer */
#define PAD_K0 262144
#define PAD_STAR 524288
#define PAD_HASH 1048576

/* The four columns: 0 = directions, Pause, A; 1 = B and keypad * 7 4 1;
 * 2 = C and 0 8 5 2; 3 = Option and # 9 6 3 (bits 24-27 in that order). */
static unsigned read_pad(void)
{
    unsigned v, r = 0;
    JOYSTICK = 0x81FE;
    v = JOYREAD;
    if (!(v & (1u << 24))) r |= PAD_UP;
    if (!(v & (1u << 25))) r |= PAD_DOWN;
    if (!(v & (1u << 26))) r |= PAD_LEFT;
    if (!(v & (1u << 27))) r |= PAD_RIGHT;
    if (!(v & 1u)) r |= PAD_PAUSE;
    if (!(v & 2u)) r |= PAD_A;
    JOYSTICK = 0x81FD;                  /* (ctrl) the whole keypad, by Atari's JAGUAR.INC */
    v = JOYREAD;
    if (!(v & 2u)) r |= PAD_B;
    if (!(v & (1u << 24))) r |= PAD_STAR;
    if (!(v & (1u << 25))) r |= PAD_K7;
    if (!(v & (1u << 26))) r |= PAD_K4;
    if (!(v & (1u << 27))) r |= PAD_K1;
    JOYSTICK = 0x81FB;
    v = JOYREAD;
    if (!(v & 2u)) r |= PAD_C;
    if (!(v & (1u << 24))) r |= PAD_K0;
    if (!(v & (1u << 25))) r |= PAD_K8;
    if (!(v & (1u << 26))) r |= PAD_K5;
    if (!(v & (1u << 27))) r |= PAD_K2;
    JOYSTICK = 0x81F7;
    v = JOYREAD;
    if (!(v & 2u)) r |= PAD_OPTION;
    if (!(v & (1u << 24))) r |= PAD_HASH;
    if (!(v & (1u << 25))) r |= PAD_K9;
    if (!(v & (1u << 26))) r |= PAD_K6;
    if (!(v & (1u << 27))) r |= PAD_K3;
    return r;
}

/* ── the map in DRAM ─────────────────────────────────────────────────── */

#define SEC(s)  ((unsigned char *)(SECT + (unsigned)(s) * SECT_SIZE))
#define WAL(w)  ((unsigned char *)(WALL + (unsigned)(w) * WALL_SIZE))
/* (macros: jcc68k calls every function, and these run thousands of times a frame) */
#define rd32(p) (*(const int *)(p))
#define rd16(p) ((int)*(const short *)(p))
#define rd8s(p) ((int)*(const signed char *)(p))

/* the door state lives in the sector record's spare bytes */
#define S_DSTATE  68                    /* byte: 0 idle, 1 moving */
#define S_DGOAL   72                    /* long: the z it moves to */
#define S_DOPEN   76                    /* long: its open z */
#define S_DSHUT   80                    /* long: its shut z */
#define S_DCZ     84                    /* long: its ceiling as the game moves it; the
                                         * GPU's S_CEILZ follows only between frames */

static const short *sintab;
static int sin_(int a) { return sintab[a & 2047]; }
static int cos_(int a) { return sintab[(a + 512) & 2047]; }

/* the camera's (or any point's) distance in front of a wall, world units */
static int wall_dist(int w, int x, int y)
{
    const unsigned char *wa = WAL(w);
    int dx = x - rd32(wa + W_X), dy = y - rd32(wa + W_Y);
    short nx = (short)rd16(wa + W_NX), ny = (short)rd16(wa + W_NY);
    return (((short)(dx >> 2) * nx + (short)(dy >> 2) * ny) >> 12)
         + (((short)(dx & 3) * nx + (short)(dy & 3) * ny) >> 14);
}

/* a point's place along a wall (0 at its start), world units */
static int wall_along(int w, int x, int y)
{
    const unsigned char *wa = WAL(w);
    int dx = x - rd32(wa + W_X), dy = y - rd32(wa + W_Y);
    short nx = (short)rd16(wa + W_NX), ny = (short)rd16(wa + W_NY);
    /* the wall's direction is (ny, -nx) */
    return (((short)(dx >> 2) * ny - (short)(dy >> 2) * nx) >> 12);
}

static int wall_len(int w)
{
    const unsigned char *wa = WAL(w);
    int p2 = rd16(wa + W_POINT2);
    return wall_along(w, rd32(WAL(p2) + W_X), rd32(WAL(p2) + W_Y));
}

/* a sector's ceiling or floor height at (x, y), slopes included */
static int plane_z(int s, int floor, int x, int y)
{
    const unsigned char *sa = SEC(s);
    int z = rd32(sa + (floor ? S_FLOORZ : S_CEILZ));
    int hei = rd16(sa + (floor ? S_FHEI : S_CHEI));
    if (hei) {
        int d = wall_dist(rd16(sa + S_WALLPTR), x, y);
        z += (short)(d >> 8) * (short)hei + (((short)(d & 255) * (short)hei) >> 8);
    }
    return z;
}

/* (bridge) the blocking floor sprites (assets.py D_FSPR): in Duke's sector,
 * with him inside one's rectangle (+ his 164), it is his floor if it is below
 * his eye, his ceiling if above (one-sided: only from its face) -- Build's
 * getzrange. The bridge to the exit is four of them over the street. */
#define D_FSPR 28
static void fspr_z(int sect, int x, int y, int z, int *fz, int *cz)
{
    const unsigned char *b = item(D_FSPR);
    int n = rd32(b), k;
    for (k = 0, b += 4; k < n; k++, b += 32) {
        int sz, dx, dy, du, dv, c, sn, fl;
        if (rd16(b) != sect) continue;
        sz = rd32(b + 4);
        fl = rd16(b + 2);
        if ((fl & 1) && ((z > sz) == !(fl & 2))) continue;   /* one-sided: seen from its back */
        dx = x - rd32(b + 8);
        dy = y - rd32(b + 12);
        c = rd16(b + 16);
        sn = rd16(b + 18);
        du = (-dx * sn + dy * c) >> 14;
        dv = (-dx * c - dy * sn) >> 14;
        if (du < 0) du = -du;
        if (dv < 0) dv = -dv;
        if (du > rd32(b + 20) || dv > rd32(b + 24)) continue;
        if (z > sz) {
            if (sz > *cz) *cz = sz;
        } else if (sz < *fz) *fz = sz;
    }
}

/* ── the player ──────────────────────────────────────────────────────── */

#define PHEIGHT   (38 << 8)             /* the eye above the feet (z units) */
#define RADIUS    164                   /* Duke's clipping distance */
#define STEP      (16 << 8)             /* the highest step up */
#define HEADROOM  (4 << 8)
#define GRAVITY   62                    /* z units per field per field: with JUMP_V, Duke's jump (player.c:
                                         * 16328 z, 64 units, in 20 tics of 26 a second) */
#define FALL_MAX  2662                  /* z units per field: Duke's 6144 a tic */
#define JUMP_V    1420
#define WALK      44                    /* units per field: Duke's sprint (always on for now) */
#define STRAFE    32
#define TURN      14                    /* angle units per field */
#define CROUCH_H  (22 << 8)             /* (ctrl) the eye crouching (Budfolk's *) */
static int run_on, crouch, fps_on, paused;   /* (ctrl) Option, *, 0, Pause */
/* (fall) player.c: while Duke falls faster than 2400 a tic his falling_counter
 * counts tics; at 38 he screams; landing (not in water, lotag 1) with it
 * over 62 kills him, over 9 costs counter - (0..3) health (DUKE_LAND_HURT
 * and the red flash). 2400 a tic is 1040 a field here (FALL_MAX: 6144 /
 * 2662); fall_f counts fields, fall_f * 26 / fall_hz the tics */
#define FALL_FAST 1040
static int fall_f, fall_scream, fall_hz = 60;   /* fall_hz: main's field_hz */
static int hash_was, hash_used;          /* (bright) # held; used for brightness while held */
static int flashing;                     /* the palette shown (-1: build it again) */

static int px, py, pz, pang, psect, phor = VIEW_MID;
static int nspr;                        /* sprites in SPRITES */
static int pvz, on_ground;

/* can the player stand in sector s at this height? (a step up, room for the
 * head) */
static int passable(int s, int x, int y)
{
    int fz = plane_z(s, 1, x, y), cz = plane_z(s, 0, x, y);
    int feet = pz + PHEIGHT;
    (void)feet;
    if (fz - pz < 40) return 0;         /* Duke's rule (clipmove's flordist): a floor
                                         * at or above his eye stops him; any lower
                                         * he steps or climbs onto */
    if (fz - cz < (crouch ? (28 << 8) : PHEIGHT)) return 0;   /* too low to fit ((crawl) crouching: CROUCH_H 22 + 6; a vent is 32) */
    if (cz > pz - HEADROOM && on_ground) return 0;
    return 1;
}

/* (sdclip) a sliding door's sector (lotag 25): its door faces are one-sided
 * walls lying on its own doorways (portals), so crossing the doorway alone
 * would walk Duke through the shut door. Is there one of ns's one-sided
 * walls within RADIUS of (x, y), along its length? */
static int door_face_near(int ns, int x, int y)
{
    const unsigned char *sa = SEC(ns);
    int w0, wn, w, d, t;
    if (rd16(sa + S_LOTAG) != 25) return 0;
    w0 = rd16(sa + S_WALLPTR);
    wn = rd16(sa + S_WALLNUM);
    for (w = w0; w < w0 + wn; w++) {
        if ((short)rd16(WAL(w) + W_NEXTSECT) >= 0) continue;
        d = wall_dist(w, x, y);
        if (d >= RADIUS || d <= -RADIUS) continue;
        t = wall_along(w, x, y);
        if (t < 0 || t > wall_len(w)) continue;
        return 1;
    }
    return 0;
}

/* Keep (x, y) RADIUS away from the sector's walls that stop the player;
 * then through any portal it crossed from (ox, oy) into the next sector. */
static void clip_move(int ox, int oy, int *xp, int *yp)
{
    int iter, x = *xp, y = *yp;
    for (iter = 0; iter < 3; iter++) {
        const unsigned char *sa = SEC(psect);
        int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM), w, moved = 0;
        for (w = w0; w < w0 + wn; w++) {
            const unsigned char *wa = WAL(w);
            int ns = rd16(wa + W_NEXTSECT), d, t, len;
            int dx = x - rd32(wa + W_X), dy = y - rd32(wa + W_Y);
            if (dx > 8192 || dx < -8192 || dy > 8192 || dy < -8192) {
                /* far from its start: is it a long wall? */
                len = wall_len(w);
                if (len < 4096) continue;
            }
            d = wall_dist(w, x, y);
            if (d >= RADIUS || d < -RADIUS) continue;
            t = wall_along(w, x, y);
            len = wall_len(w);
            if (t < 0 || t > len) continue;
            if (ns >= 0 && !(rd16(wa + W_CSTAT) & 1) && passable(ns, x, y) && !door_face_near(ns, x, y)) {
                /* open: walk through it when the centre crosses it */
                if (d <= 0 && wall_dist(w, ox, oy) > 0) {
                    psect = ns;
                    moved = 1;
                    break;
                }
                continue;
            }
            /* (sdclip) a wall stops Duke only from its front: he was on its inside
             * before the move (a door slab notched into a room puts the slab's far
             * edge in the room's own loop, facing away: pushing "out" along it
             * took him through the shut door) */
            if (wall_dist(w, ox, oy) < 0) continue;
            /* stopped: push out along its normal */
            {
                short nx = (short)rd16(wa + W_NX), ny = (short)rd16(wa + W_NY);
                int push = RADIUS - d;
                x += ((short)push * nx) >> 14;
                y += ((short)push * ny) >> 14;
            }
        }
        if (!moved) break;
        ox = x;
        oy = y;
    }
    *xp = x;
    *yp = y;
}

/* each sector's bounding box (inside_setup), for a quick no: a point left,
 * right, above or below every wall can't be inside (the crossing test below
 * then flips cnt's sign an even number of times or never). Sectors whose
 * walls a swinging door moves get an unbounded box. */
#define SB_MAX 512                      /* (E1L1 has fewer; the arrays live in the program image) */
static int sb_n;                        /* boxes made (0 until inside_setup) */
static int sb_x0[SB_MAX], sb_x1[SB_MAX], sb_y0[SB_MAX];
#define sb_y1 ((int *)0x08E800)          /* (romspeed) SB_MAX ints in DRAM after spr_done ((skycache) $08E800-$08EFFF): the program image was full */

/* which sector holds (x, y)? the player's, else a neighbour's, else -1 */
static int inside(int s, int x, int y)
{
    const unsigned char *sa;
    int w0, wn, w, cnt = 0;
    if ((unsigned)s < (unsigned)sb_n &&
        (x < sb_x0[s] || x > sb_x1[s] || y < sb_y0[s] || y > sb_y1[s]))
        return 0;
    sa = SEC(s);
    w0 = rd16(sa + S_WALLPTR);
    wn = rd16(sa + S_WALLNUM);
    for (w = w0; w < w0 + wn; w++) {
        const unsigned char *wa = WAL(w);
        const unsigned char *wb = WAL(rd16(wa + W_POINT2));
        int x1 = rd32(wa + W_X) - x, y1 = rd32(wa + W_Y) - y;
        int x2 = rd32(wb + W_X) - x, y2 = rd32(wb + W_Y) - y;
        if ((y1 ^ y2) < 0) {
            while (x1 > 16383 || x1 < -16383 || y1 > 16383 || y1 < -16383 ||
                   x2 > 16383 || x2 < -16383 || y2 > 16383 || y2 < -16383) {
                x1 >>= 1; y1 >>= 1; x2 >>= 1; y2 >>= 1;
            }
            if ((x1 ^ x2) >= 0) cnt ^= x1;
            else cnt ^= ((short)x1 * (short)y2 - (short)x2 * (short)y1) ^ y2;
        }
    }
    return cnt < 0;
}

static void update_sector(void)
{
    const unsigned char *sa;
    int w0, wn, w;
    if (inside(psect, px, py)) return;
    sa = SEC(psect);
    w0 = rd16(sa + S_WALLPTR);
    wn = rd16(sa + S_WALLNUM);
    for (w = w0; w < w0 + wn; w++) {
        int ns = rd16(WAL(w) + W_NEXTSECT);
        if (ns >= 0 && inside(ns, px, py)) {
            psect = ns;
            return;
        }
    }
}

/* ── doors ───────────────────────────────────────────────────────────── */

#define MAXDOORS 16
static int doors[MAXDOORS], ndoors;
#define DOOR_SPEED 768                  /* z units per field */

/* the next ceiling up among a sector's neighbours */
static int next_ceiling_up(int s)
{
    const unsigned char *sa = SEC(s);
    int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM), w;
    int cz = rd32(sa + S_CEILZ), best = -0x7FFFFFFF, found = 0;
    for (w = w0; w < w0 + wn; w++) {
        int ns = rd16(WAL(w) + W_NEXTSECT);
        if (ns >= 0) {
            int z = rd32(SEC(ns) + S_CEILZ);
            if (z < cz && z > best) {
                best = z;
                found = 1;
            }
        }
    }
    return found ? best : cz - (64 << 8);
}

static void door_setup(void)
{
    int s, nsect = rd16(item(D_HEAD) + 16);
    ndoors = 0;
    for (s = 0; s < nsect && ndoors < MAXDOORS; s++) {
        unsigned char *sa = SEC(s);
        if (rd16(sa + S_LOTAG) == 20) {         /* a ceiling door */
            *(int *)(sa + S_DOPEN) = next_ceiling_up(s);
            *(int *)(sa + S_DSHUT) = rd32(sa + S_FLOORZ);
            sa[S_DSTATE] = 0;
            *(int *)(sa + S_DCZ) = rd32(sa + S_CEILZ);
            doors[ndoors++] = s;
        }
    }
}

/* door_ahead's search: the walls of sector s that open onto a door sector
 * of this lotag, within reach in front of the player (globals: no pointer
 * arguments for jcc68k) */
static int da_best, da_bestd;
static void door_scan(int s, int lotag)
{
    const unsigned char *sa = SEC(s);
    int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM), w;
    int fx = cos_(pang), fy = sin_(pang);
    for (w = w0; w < w0 + wn; w++) {
        const unsigned char *wa = WAL(w);
        int ns = rd16(wa + W_NEXTSECT), d, ahead;
        int mx, my;
        if (ns < 0 || rd16(SEC(ns) + S_LOTAG) != lotag) continue;
        d = wall_dist(w, px, py);
        if (d < 0) continue;
        {   /* (sdclip) the distance to the wall itself, not its line: off its ends
             * counts (the two stall doors share a line; the far one won) */
            int t = wall_along(w, px, py), l = wall_len(w);
            if (t < 0) d -= t;
            else if (t > l) d += t - l;
        }
        if (d >= da_bestd) continue;
        {
            const unsigned char *wb = WAL(rd16(wa + W_POINT2));
            mx = ((rd32(wa + W_X) + rd32(wb + W_X)) >> 1) - px;
            my = ((rd32(wa + W_Y) + rd32(wb + W_Y)) >> 1) - py;
        }
        while (mx > 16383 || mx < -16383 || my > 16383 || my < -16383) { mx >>= 1; my >>= 1; }
        ahead = (short)mx * (short)(fx >> 2) + (short)my * (short)(fy >> 2);
        if (ahead <= 0) continue;
        da_best = ns;
        da_bestd = d;
    }
}

/* the door sector of this lotag the player faces (behind a wall of their
 * sector or of a neighbouring one, within reach -- Duke's neartag looks
 * across sectors), the one they stand in, or -1 */
static int door_ahead(int lotag)
{
    const unsigned char *sa = SEC(psect);
    int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM), w;
    if (rd16(sa + S_LOTAG) == lotag) return psect;
    da_best = -1;
    da_bestd = 1400;
    door_scan(psect, lotag);
    for (w = w0; w < w0 + wn; w++) {
        int ns = rd16(WAL(w) + W_NEXTSECT);
        if (ns >= 0 && rd16(SEC(ns) + S_LOTAG) != lotag) door_scan(ns, lotag);
    }
    return da_best;
}

/* a ceiling door opens or shuts */
static void ceiling_door(int best)
{
    if (best >= 0) {
        unsigned char *da = SEC(best);
        snd(SND_EDOOR, 180);            /* (audio) */
        int cz = rd32(da + S_DCZ), open = rd32(da + S_DOPEN), shut = rd32(da + S_DSHUT);
        /* nearer shut than open: open it, else shut it */
        *(int *)(da + S_DGOAL) = (cz - open > shut - cz) ? open : shut;
        da[S_DSTATE] = 1;
    }
}

/* C: the ceiling door the player faces opens or shuts */
static int use_door(void)
{
    int d = door_ahead(20);
    ceiling_door(d);
    return d >= 0;                      /* (snd) */
}

static void move_doors(int dt)
{
    int k;
    for (k = 0; k < ndoors; k++) {
        unsigned char *sa = SEC(doors[k]);
        int cz, goal;
        if (!sa[S_DSTATE]) continue;
        cz = rd32(sa + S_DCZ);
        goal = rd32(sa + S_DGOAL);
        if (cz > goal) {
            cz -= DOOR_SPEED * dt;
            if (cz <= goal) { cz = goal; sa[S_DSTATE] = 0; }
        } else {
            cz += DOOR_SPEED * dt;
            if (cz >= goal) { cz = goal; sa[S_DSTATE] = 0; }
            /* don't shut on the player */
            if (doors[k] == psect && cz > pz - HEADROOM) {
                cz = pz - HEADROOM;
                *(int *)(sa + S_DGOAL) = rd32(sa + S_DOPEN);
            }
        }
        *(int *)(sa + S_DCZ) = cz;
    }
}

/* ── one frame of play ───────────────────────────────────────────────── */

/* ── things: the sprites the game moves ──────────────────────────────────
 * Every sprite's record (engine.h SP_*) lives here in the 68000's RAM; the
 * GPU gets the ones on show copied into SPRITES just before each frame (it
 * is idle then), so the game can change them while it draws. The game runs
 * in Duke's tics, 26 a second (game_tic), as the original does:
 *   the car-ship (DUKECAR) flies off as at the start of E1L1, a puff of
 *     EXPLOSION2 every 4 tics behind it, and blows up after 208 tics;
 *   the gas canisters (SEENINE): a bullet arms every one with its hitag,
 *     each counts its lotag down by 3 a tic, flickers through SEENINEDEAD
 *     and explodes, opening the explosive sectors (SE 13) of that hitag;
 *     the hidden ones (xrepeat <= 8) are only timers and blast points;
 *   the vent fan (FANSPRITE) blocks Duke until a bullet or a blast breaks it;
 *   the transporter (SE 7) halfway down the vent shaft moves Duke into the
 *     building below, still falling.  (actors.c / sector.c / game.c) */

#define D_PICS 11
#define D_TELE 12
#define D_SE13 13
#define MAXTH   512                     /* things: the map's sprites (deco: ~360) + explosions, rockets */
#define TH_LONGS (SPR_SIZE / 4)
#define PIC_BOOM   0                    /* D_PICS: 10 EXPLOSION2 frames (every other) */
#define PIC_FANBROKE 10
#define PIC_DEAD   11                   /* SEENINEDEAD, SEENINEDEAD + 1 */
#define K_NONE 0
#define K_STATIC 1
#define K_CAR 2
#define K_BOOM 3
#define K_SEENINE 4
#define K_FAN 5
#define K_PICKUP 6                      /* an item Duke picks up */
#define K_CRACK 7                       /* a cracked wall: an explosion opens its SE 13 */
#define K_ROCKET 8                      /* an RPG rocket in flight */
#define K_DOOR 9                        /* (bdoor) a swinging door's panel (lotag DOOR_PANEL, hitag its door) */
#define K_ENEMY 11                      /* (enemy) a trooper or pig cop, standing: th_st its first view (D_PICS),
                                         * th_t its angle, th_z its z, th_shot the view shown (-1: none yet) */
#define PIC_ENEMY 18                    /* D_PICS: LIZTROOP, LIZTROOPDUCKING, PIGCOP, 5 views each */
#define PIC_SHELL 33                    /* (shells) D_PICS: SHELL, SHELL + 1, SHOTGUNSHELL */
#define K_SHELL 12                      /* (shells) a spent casing: th_t its tics, th_z its z, th_vz its zvel,
                                         * th_vx / th_vy its step a tic, th_st its picture */
#define DOOR_PANEL 0x7FFE
#define PIC_ROCKET 13                   /* D_PICS: RPG (the rocket's front view) */
#define PIC_FAN 14                      /* (fan) D_PICS: FANSPRITE + 1 .. + 3 (its picture 0 is the sprite's own) */
#define RPGSPRITE_PIC 23
#define RPGAMMO_PIC 44
#define RPG_SPEED 644                   /* Duke's rocket: xvel 644 a tic */
#define RPG_BLAST 1780                  /* RPGBLASTRADIUS */
#define DUKECAR_PIC 2491
#define SEENINE_PIC 1247
#define FAN_PIC 407
#define BOOM_REP 48
#define BLAST 2048                      /* SEENINEBLASTRADIUS */

#define TH_RAM 0x090000u                /* (deco) the things' records in DRAM, MAXTH x 48 (to $096000): */
#define th_rec ((unsigned *)TH_RAM)     /* the program image can't hold them ($020000 limit) */
static int th_kind[MAXTH], th_st[MAXTH], th_t[MAXTH], th_z[MAXTH];
#define th_lot ((int *)0x097800)        /* (nuke) MAXTH ints each in DRAM after sec_seen (to $098800), */
#define th_shot ((int *)0x098000)       /* cleared by things_setup: the program image was full */
static int th_vx[MAXTH], th_vy[MAXTH], th_vz[MAXTH];   /* a rocket's velocity a tic */
/* (ai) the enemies (GAME.CON's trooper and pig cop, standing their ground for
 * now): asleep until Duke's view reaches them, then they face him, shoot
 * when they see him, take his bullets and blasts, and die */
#define K_BREAK 14                      /* (break) a urinal (STALL), toilet or fire hydrant: a shot breaks it */
#define K_EDIE 13                       /* an enemy dying: th_st its frame, the last one dead (K_STATIC) */
#define GL_N 3                          /* (glass) D_PICS: GLASSPIECES' 3 (then (suffer)'s) */
#define SF_N 3                          /* (suffer) D_PICS: the trooper's frames 58, 59, 60, the very last */
static int sf_pics;
#ifndef SUF_ODDS
#define SUF_ODDS 32                     /* (suffer) in 256 (a test build: -DSUF_ODDS=256, always) */
#endif
#define K_EDEAD 17                      /* (skill) DAMN I'M GOOD: an enemy dead, getting up after RESPAWNACTORTIME (en_cnt) */
extern int skill;                       /* (skill) 1-4, the menu's */
#define K_ESUF 16                       /* (suffer) a trooper down and writhing (ATROOPSUFFERING): th_st its frame */
static int gl_pics;
#define SPR_N 4                         /* (spray) D_PICS: TOILETWATER's frames, the very last */
static int sp_pics;
#define K_SPRAY 15                      /* (spray) water spraying from a broken toilet, urinal, hydrant: th_st its frame */
#define JT_N 5                          /* (fly) D_PICS: the jetpack trooper (one view), the very last */
static int jt_pics;
#define EN_STAND(t) ((t) == 3 ? jt_pics : PIC_ENEMY + (t) * 5)   /* (fly) type 3: a jetpack trooper */
#define BR_N 4                          /* (break) D_PICS: the broken urinal, toilet, hydrant, the very last */
static int br_pics;
#define EN_N 56                         /* D_PICS: the AI's pictures, last ((walk) + 30 walking frames) */
static short en_hp[MAXTH], en_cnt[MAXTH];
static unsigned char en_st[MAXTH], en_type[MAXTH];   /* type 0 trooper, 1 crouching, 2 pig cop */
static unsigned char en_turn[MAXTH], en_anim[MAXTH], en_frame[MAXTH];   /* (walk) detour tics, frame timer, walk frame */
static short en_dir[MAXTH];             /* (walk) the detour's direction */
static int en_pics, shot_dmg;
static int hurt_flash, p_dead, dead_t, st_px, st_py, st_pang, st_psect;
static void en_hurt(int i, int dmg);
static void en_suf_end(int i);         /* (suffer) */
static void en_say(int i, int k);       /* (sfx) */
static int ang8(int dx, int dy);
#define sec_seen ((volatile unsigned *)0x097000)   /* (nuke) 512 longs in DRAM after TH_NEXT (to $097800): the program image was full */
static unsigned seen_frame;
static int nth;
static int n_map;                       /* (sect) the map's things: spawned ones come after */
static int quake;                       /* earthquake tics left */
static unsigned rnd_seed = 12345;

#define TR(i) ((unsigned char *)&th_rec[(i) * TH_LONGS])
#define w32(p, o, v) (*(int *)((p) + (o)) = (v))
#define w16(p, o, v) (*(short *)((p) + (o)) = (short)(v))
static int rnd(void) { rnd_seed = rnd_seed * 1103515245u + 12345u; return (int)(rnd_seed >> 16) & 0x7FFF; }

static const unsigned char *pic_entry(int k) { return item(D_PICS) + 4 + k * 12; }

/* (x, y) in sector s, a neighbour, or a neighbour's neighbour; else s */
static int find_sector(int s, int x, int y)
{
    const unsigned char *sa;
    int w0, wn, w;
    if (s < 0) return s;
    if (inside(s, x, y)) return s;
    sa = SEC(s);
    w0 = rd16(sa + S_WALLPTR);
    wn = rd16(sa + S_WALLNUM);
    for (w = w0; w < w0 + wn; w++) {
        int ns = rd16(WAL(w) + W_NEXTSECT);
        if (ns >= 0 && inside(ns, x, y)) return ns;
    }
    for (w = w0; w < w0 + wn; w++) {
        int ns = rd16(WAL(w) + W_NEXTSECT), w2, n0, nn;
        if (ns < 0) continue;
        n0 = rd16(SEC(ns) + S_WALLPTR);
        nn = rd16(SEC(ns) + S_WALLNUM);
        for (w2 = n0; w2 < n0 + nn; w2++) {
            int n2 = rd16(WAL(w2) + W_NEXTSECT);
            if (n2 >= 0 && n2 != s && inside(n2, x, y)) return n2;
        }
    }
    return -1;
}

/* a face sprite's size and place from picture k of D_PICS: full-bright
 * pictures (one shade copy) are drawn at level 0 with log2h - 3, so the
 * GPU's (u << 3 | 0) << lh lands on u << log2h */
static void set_pic(int i, int k, int zbot)
{
    unsigned char *p = TR(i);
    const unsigned char *e = pic_entry(k);
    int lh = e[4], lv = e[5] & 0x7F, w = rd16(e + 6), h = rd16(e + 8), xoff = rd8s(e + 10), yoff = rd8s(e + 11);
    int xrep = p[SP_XREP], yrep = rd16(p + SP_YREP);
    w32(p, SP_ADDR, rd32(e));
    p[SP_LH] = (unsigned char)lh;       /* (pack) 0, or 2 for a full-bright picture: ((u << 2 | 0) >> 2) * h */
    if (lv == 1) {
        p[SP_SHADE] = 0;
        p[SP_VIS] = 0;
    }
    w16(p, SP_W, (e[5] & 0x80) ? (w + 1) >> 1 : w);   /* (walk) bit 7: a half-width picture (the enemies') */
    w16(p, SP_H, h);
    if (!(p[SP_FLAGS] & 1)) {           /* a face sprite: Build's w * xrepeat / 5 */
        w16(p, SP_WIDTH, w * xrep / 5);
        w16(p, SP_LEFT, -((w / 2 + xoff) * xrep) / 5);
    }
    if (p[SP_CST] & 2)                  /* centred on z */
        zbot += h * yrep * 2;
    zbot -= yoff * yrep * 4;
    w32(p, SP_ZBOT, zbot);
    w32(p, SP_ZTOP, zbot - h * yrep * 4);
}

/* an explosion (EXPLOSION2, centred) at (x, y, z) */
static int boom_snd;                    /* (audio) the tic the last explosion sounded: one a tic */
static void spawn_boom(int x, int y, int z, int sect)
{
    int i;
    unsigned char *p;
    for (i = n_map; i < nth; i++)        /* (sect) spawned things after the map's */
        if (th_kind[i] == K_NONE) break;
    if (i == nth) {
        if (nth == MAXTH) return;
        nth++;
    }
    p = TR(i);
    w32(p, SP_X, x);
    w32(p, SP_Y, y);
    p[SP_FLAGS] = 0;
    p[SP_XREP] = BOOM_REP;
    w16(p, SP_YREP, BOOM_REP);
    p[SP_CST] = 2;
    w16(p, SP_SECT, sect);
    w16(p, SP_AXX, 0);
    w16(p, SP_AXY, 0);
    w16(p, SP_PIC, 1890);
    th_kind[i] = K_BOOM;
    th_t[i] = 0;
    th_z[i] = z;
    set_pic(i, PIC_BOOM, z);
}

/* (fan) the vent fan spins: FANSPRITE's 4 frames forward, one a tic (Build:
 * picanm speed 2, totalclock >> 2 = 30 a second; Duke's tics are 26).
 * th_z keeps its own picture's address (frame 0) */
static int fan_frame;
static void duke_hurt(int dmg);         /* (anim) */
/* (anim) the map's fires (FIRE 2271, FIRE2 2311: GAME.CON FIRE_FRAMES, 14
 * frames, one every 2 tics; map-placed fires burn for good) and ATOMICHEALTH
 * (picanm: 16 frames, every 2 tics), drawn full-bright. A fire hurts Duke a
 * little near it (firestate: within 844 and in sight -- its sector on view
 * last frame --, 32 in 256 a tic, -1) */
#define AN_N 30                         /* D_PICS: 14 fire frames, then 16 atomic health, the very last */
#define MAXAN 12
static int an_pics, nan, an_th[MAXAN], an_z[MAXAN], an_fire[MAXAN], an_t;
/* (nuke) the nuke button ends the level (sector.c NUKEBUTTON, actors.c, player.c
 * fist_incs): C on it -> lit at 8 tics (+1), at 16 (+2) and Duke's fist
 * starts; at fist 26 it's pushed in (+3), at 28 PIPEBOMB_EXPLODE and a white
 * flash, past 42 the level ends: BONUSSCREEN until a button, then the game
 * starts again (no E1L2 here) */
#define NB_N 3                          /* D_PICS: NUKEBUTTON + 1 .. + 3, the very last */
#define D_BONUS 22
static int nb_pics, nuke_th = -1, nuke_t, nuke_flash, eol, nb_z;   /* (nbsize) nb_z: its bottom as placed (NUKEBUTTON: no offsets) */
/* (nuke) for the bonus screen: enemies (as placed for this skill), the ones
 * killed, secret places (sectors lotag 32767: entering one counts it and
 * clears the lotag, as player.c) and the level's start time */
#define D_FONT 23
static int en_total, en_killed, sec_total, sec_found;
static unsigned lvl_t0;
static void anim_add(int i, int fire)
{
    unsigned char *p = TR(i);
    const unsigned char *e = pic_entry(an_pics + (fire ? 1 : 14));   /* the picture the record was made from: 2271 or 100 */
    int yrep = rd16(p + SP_YREP), h = rd16(e + 8), yoff = rd8s(e + 11), z = rd32(p + SP_ZBOT) + yoff * yrep * 4;
    if (nan >= MAXAN) return;
    if (p[SP_CST] & 2) z -= h * yrep * 2;   /* centred: set_pic adds it back */
    an_th[nan] = i;
    an_z[nan] = z;
    an_fire[nan] = fire;
    nan++;
}

static int use_nuke(void)
{
    unsigned char *p;
    int dx, dy, d2, proj;
    if (nuke_th < 0 || nuke_t || p_dead) return nuke_t != 0;
    p = TR(nuke_th);
    dx = rd32(p + SP_X) - px;
    dy = rd32(p + SP_Y) - py;
    if (dx > 1280 || dx < -1280 || dy > 1280 || dy < -1280) return 0;
    d2 = dx * dx + dy * dy;
    proj = (dx * (cos_(pang) >> 2) + dy * (sin_(pang) >> 2)) >> 12;   /* along the view (as use_switch_) */
    if (proj <= 0 || proj * proj * 2 < d2) return 0;
    nuke_t = 1;
    snd(SND_SWITCH, 220);
    return 1;
}

/* (nbsize) the button's pictures differ in size (NUKEBUTTON 113 x 93, + 1 119 x 97,
 * + 2 and + 3 142 x 110): Build sizes a wall sprite by its picture, so its
 * size, width, left end and top go with it (the old size read the new picture
 * a row length wrong: vertical-line garbage on the console and in jagemu) */
static void nuke_pic(int k)
{
    unsigned char *p = TR(nuke_th);
    const unsigned char *e = pic_entry(nb_pics + k);
    int w = rd16(e + 6), h = rd16(e + 8), xoff = rd8s(e + 10), yoff = rd8s(e + 11);
    int xrep = p[SP_XREP], yrep = rd16(p + SP_YREP), zb = nb_z - yoff * yrep * 4;
    w32(p, SP_ADDR, rd32(e));
    p[SP_LH] = e[4];                    /* full-bright: (pack) 2 */
    p[SP_SHADE] = 0;
    p[SP_VIS] = 0;
    w16(p, SP_W, w);
    w16(p, SP_H, h);
    w16(p, SP_WIDTH, w * xrep / 4);     /* a wall sprite: Build's tilesizx * xrepeat / 4 (113 x 16 / 4 = the map's 452) */
    w16(p, SP_LEFT, -((w / 2 + xoff) * xrep) / 4);
    w32(p, SP_ZBOT, zb);
    w32(p, SP_ZTOP, zb - h * yrep * 4);
}

static void nuke_tic(void)
{
    if (nuke_flash) nuke_flash--;
    if (rd16(SEC(psect) + S_LOTAG) == 32767) {   /* a secret place */
        w16(SEC(psect), S_LOTAG, 0);
        sec_found++;
        pickup_flash = 8;
    }
    if (!nuke_t || eol) return;
    nuke_t++;
    if (nuke_t == 8) nuke_pic(0);
    else if (nuke_t == 16) {
        nuke_pic(1);
        fist_t = 1;
    }
    if (!fist_t) return;
    fist_t++;
    if (fist_t == 26) nuke_pic(2);
    if (fist_t == 28) {
        snd(SND_EXPLODE, 256);          /* PIPEBOMB_EXPLODE */
        nuke_flash = 24;                /* tics: pals_time 48 at 2 a tic */
    }
    if (fist_t > 42) eol = 1;
}

static void anim_tic(void)
{
    int k, f;
    an_t++;
    for (k = 0; k < nan; k++) {
        int i = an_th[k];
        if (an_fire[k]) {
            unsigned char *p = TR(i);
            int dx = px - rd32(p + SP_X), dy = py - rd32(p + SP_Y);
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx < 844 && dy < 844 && dx + dy < 1194 && !p_dead && (rnd() & 255) < 32
                && sec_seen[rd16(p + SP_SECT) & 511] == seen_frame) duke_hurt(1);   /* ifcansee: its sector on view */
            if (an_t & 1) continue;
            f = ((an_t >> 1) + k * 5) % 14;   /* each fire its own phase */
            set_pic(i, an_pics + f, an_z[k]);
        } else {
            if (th_kind[i] != K_PICKUP || (an_t & 1)) continue;   /* (taken: gone) */
            f = (an_t >> 1) & 15;
            set_pic(i, an_pics + 14 + f, an_z[k]);
        }
    }
}
/* (fix68) the things that can block Duke (wall sprites with SP_CST 8: the fan,
 * the door panels) and the fans, listed once at things_setup: with every
 * decoration in (deco, ~360 things) the per-step scan of all of them was 36%
 * of the 68000 walking, and the fan's 10% -- the GPU waited (under 3 fps) */
#define MAXBLK 24
static int nblk, blk[MAXBLK], nfan, fans[4];
/* (sect) the map's things by sector (they never change sector; the car and
 * the door panels do: movers), the map things that may tick, and n_map: the
 * spawned ones (explosions, rockets, bombs, casings) come after. Per frame the
 * sprite list walks only the sectors V visited (the 32X port's way) instead
 * of every thing; per tic the tickers only (with every decoration in, both
 * scanned ~360 things: 31% and 15% of the 68000 turning) */
#define SEC_FIRST ((int *)0x096000)      /* MAXSECT ints (DRAM; after th_rec) */
#define TH_NEXT ((int *)0x096800)        /* MAXTH ints */
#define MAXMOV 24
#define MAXTK 224                       /* (ai) the enemies tick too */
static int nmov, mov[MAXMOV], ntk, tk[MAXTK];
static void fan_tic(void)
{
    int k;
    fan_frame = (fan_frame + 1) & 3;
    for (k = 0; k < nfan; k++) {
        int i = fans[k];
        unsigned char *p;
        if (th_kind[i] != K_FAN) continue;
        p = TR(i);
        if (fan_frame == 0) w32(p, SP_ADDR, th_z[i]);
        else w32(p, SP_ADDR, rd32(pic_entry(PIC_FAN + fan_frame - 1)));
    }
}

/* the vent fan breaks: FANSPRITEBROKE, no longer in the way */
static void break_fan(int i)
{
    snd(SND_VENT, 220);                 /* (audio) */
    unsigned char *p = TR(i);
    const unsigned char *e = pic_entry(PIC_FANBROKE);
    w32(p, SP_ADDR, rd32(e));
    p[SP_LH] = e[4];
    p[SP_CST] &= ~(1 | 8);
    th_kind[i] = K_STATIC;
}

/* the explosive sectors of this hitag start opening */
#define MAXSE13 40                      /* E1L1 has 26 */
static int se13_n, se13_sect[MAXSE13], se13_goal[MAXSE13], se13_ceil[MAXSE13], se13_go[MAXSE13], se13_hit[MAXSE13], se13_z[MAXSE13], se13_both[MAXSE13], se13_cz[MAXSE13], se13_corig[MAXSE13];
static void se13_setup(void)
{
    const unsigned char *e = item(D_SE13);
    int k;
    se13_n = rd32(e);
    if (se13_n > MAXSE13) se13_n = MAXSE13;
    for (k = 0; k < se13_n; k++) {
        const unsigned char *r = e + 4 + k * 20;
        unsigned char *sa;
        se13_sect[k] = rd16(r);
        se13_hit[k] = rd16(r + 2);
        se13_ceil[k] = rd16(r + 4);
        se13_goal[k] = rd32(r + 12);
        se13_go[k] = 0;
        sa = SEC(se13_sect[k]);
        se13_z[k] = rd32(r + 8);
        se13_both[k] = rd16(r + 6) != 512;
        se13_cz[k] = rd32(r + 8);       /* (both: the ceiling, until the blast) */
        se13_corig[k] = rd32(r + 16);
        if (!se13_both[k])
            w32(sa, se13_ceil[k] ? S_CEILZ : S_FLOORZ, rd32(r + 8));
        else {
            w32(sa, S_CEILZ, rd32(r + 8));
            w32(sa, S_FLOORZ, rd32(r + 8));
        }
    }
}

static void se13_fire(int hitag)
{
    int k;
    for (k = 0; k < se13_n; k++)
        if (se13_hit[k] == hitag) {
            se13_go[k] = 1;
            se13_cz[k] = se13_corig[k];     /* both shut: the ceiling goes straight back */
        }
}

#define SE13_SPEED 512                  /* z units a tic */
static void se13_tic(void)
{
    int k;
    for (k = 0; k < se13_n; k++) {
        int z;
        if (!se13_go[k]) continue;
        z = se13_z[k];
        if (z < se13_goal[k] - SE13_SPEED) z += SE13_SPEED;
        else if (z > se13_goal[k] + SE13_SPEED) z -= SE13_SPEED;
        else {
            z = se13_goal[k];
            se13_go[k] = 0;
        }
        se13_z[k] = z;
    }
}

/* Between frames (the GPU idle): the heights the game moved (doors, SE 13)
 * into the sector records the GPU reads. A frame must see one map: a
 * ceiling changing between V and W makes them disagree about a column. */
/* (elev) the elevator platforms (sector lotag 16 / 17; sector.c case 16 / 17):
 * C on one moves its floor to the next neighbouring floor below, else above,
 * at the sector's extra x 4 a tic (setanimation / doanimations). Its floor is
 * the game's here and written for the GPU between frames (commit_sectors) */
#define D_PLAT 19
#define MAXPLAT 8
static int nplat, plat_sect[MAXPLAT], plat_speed[MAXPLAT], plat_z[MAXPLAT], plat_goal[MAXPLAT], plat_go[MAXPLAT];

static void plat_setup(void)
{
    const int *d = (const int *)item(D_PLAT);
    int k;
    nplat = d[0] > MAXPLAT ? MAXPLAT : d[0];
    for (k = 0; k < nplat; k++) {
        plat_sect[k] = d[1 + 2 * k];
        plat_speed[k] = d[2 + 2 * k];
        plat_z[k] = rd32(SEC(plat_sect[k]) + S_FLOORZ);
        plat_goal[k] = plat_z[k];
        plat_go[k] = 0;
    }
}

/* nextsectorneighborz: the nearest neighbouring floor below z, else above */
static int plat_next(int s, int z)
{
    const unsigned char *sa = SEC(s);
    int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM), w, found = 0, bz = z;
    for (w = w0; w < w0 + wn; w++) {
        int ns = (short)rd16(WAL(w) + W_NEXTSECT), fz;
        if (ns < 0) continue;
        fz = rd32(SEC(ns) + S_FLOORZ);
        if (fz > z && (!found || fz < bz)) {
            bz = fz;
            found = 1;
        }
    }
    if (found) return bz;
    for (w = w0; w < w0 + wn; w++) {
        int ns = (short)rd16(WAL(w) + W_NEXTSECT), fz;
        if (ns < 0) continue;
        fz = rd32(SEC(ns) + S_FLOORZ);
        if (fz < z && (!found || fz > bz)) {
            bz = fz;
            found = 1;
        }
    }
    return bz;
}

/* C standing on a platform (an "under operator"): it moves */
static int use_plat(void)
{
    /* (elev2) the lift Duke stands on, or the one he faces (Duke's neartag,
     * as the doors: door_ahead) -- from outside it is called to him */
    int k, s = door_ahead(17);
    if (s < 0) s = door_ahead(16);
    if (s < 0) return 0;
    for (k = 0; k < nplat; k++) {
        if (plat_sect[k] != s) continue;
        if (plat_go[k]) return 1;
        plat_goal[k] = plat_next(s, plat_z[k]);
        if (plat_goal[k] != plat_z[k]) { plat_go[k] = 1; snd(SND_ELEV_ON, 200); }   /* (audio) */
        return 1;
    }
    return 0;
}

/* (lift) what stands on a moving floor goes with it: the sprite's z, and an
 * enemy's own floor z (th_z, set_pic's source: it would put it back) */
static void ride(int sect, int d)
{
    int i;
    for (i = 0; i < nth; i++) {
        unsigned char *p = TR(i);
        int k = th_kind[i];
        if (k == K_NONE || k == K_ROCKET || k == K_BOOM || rd16(p + SP_SECT) != sect) continue;
        w32(p, SP_ZTOP, rd32(p + SP_ZTOP) + d);
        w32(p, SP_ZBOT, rd32(p + SP_ZBOT) + d);
        if (k == K_ENEMY || k == K_EDIE || k == K_SPRAY || k == K_ESUF) {   /* (suffer) */
            th_z[i] += d;
            th_shot[i] = -1;
        }
    }
}

static void plat_tic(void)
{
    int k;
    for (k = 0; k < nplat; k++) {
        int z;
        if (!plat_go[k]) continue;
        z = plat_z[k];
        if (z < plat_goal[k] - plat_speed[k]) z += plat_speed[k];
        else if (z > plat_goal[k] + plat_speed[k]) z -= plat_speed[k];
        else {
            z = plat_goal[k];
            plat_go[k] = 0;
            snd(SND_ELEV_OFF, 200);     /* (audio) */
        }
        if (z != plat_z[k]) ride(plat_sect[k], z - plat_z[k]);   /* (lift) */
        plat_z[k] = z;
    }
}

static void commit_sectors(void)
{
    int k;
    for (k = 0; k < nplat; k++)         /* (elev) */
        *(int *)(SEC(plat_sect[k]) + S_FLOORZ) = plat_z[k];
    for (k = 0; k < ndoors; k++) {
        unsigned char *sa = SEC(doors[k]);
        *(int *)(sa + S_CEILZ) = rd32(sa + S_DCZ);
    }
    for (k = 0; k < se13_n; k++)        /* (ang != 512: both shut; only the one it opens moves) */
    {
        *(int *)(SEC(se13_sect[k]) + (se13_ceil[k] ? S_CEILZ : S_FLOORZ)) = se13_z[k];
        if (se13_both[k]) *(int *)(SEC(se13_sect[k]) + S_CEILZ) = se13_cz[k];
    }
}

/* every canister of this hitag counts down to its explosion */
static void arm(int hitag)
{
    int i;
    for (i = 0; i < nth; i++)
        if (th_kind[i] == K_SEENINE && th_st[i] == 0 && rd16(TR(i) + SP_HITAG) == hitag)
            th_st[i] = 1;
}

static void detonate(int i);

/* a bullet (or a blast) reaches thing i */
/* (break) checkhitsprite: STALL -> STALLBROKE, TOILET -> TOILETBROKE (Duke
 * walks over them then), HYDRENT -> BROKEFIREHYDRENT; its bottom stays put */
/* (spray) GAME.CON TOILETWATER: its 4 frames over and over, at (x, y) on z,
 * 34 x 34 from a toilet, else 24 x 32; the broken thing's light */
static void spawn_spray(int from, int x, int y, int z, int sect, int xr, int yr)
{
    int i;
    unsigned char *p;
    for (i = n_map; i < nth; i++)
        if (th_kind[i] == K_NONE) break;
    if (i == nth) {
        if (nth == MAXTH) return;
        nth++;
    }
    p = TR(i);
    w32(p, SP_X, x);
    w32(p, SP_Y, y);
    p[SP_FLAGS] = 0;
    p[SP_XREP] = (unsigned char)xr;
    w16(p, SP_YREP, yr);
    p[SP_CST] = 0;
    p[SP_SHADE] = TR(from)[SP_SHADE];
    p[SP_VIS] = TR(from)[SP_VIS];
    w16(p, SP_SECT, sect);
    w16(p, SP_AXX, 0);
    w16(p, SP_AXY, 0);
    w16(p, SP_PIC, 921);
    th_kind[i] = K_SPRAY;
    th_st[i] = 0;
    th_z[i] = z;
    set_pic(i, sp_pics, z);
}

/* th_st: the frame (bits 0-1), tics since Duke last drank here (2-7, up to
 * 63), WATER_GURGLE's tics left (8-15) */
/* (amb) E1L1's MUSICANDSFX sprites (picnum 5) that Duke's actors.c plays as
 * ambience: a looping sound (soundm & 2) while the player is within hitag of
 * it (sector lotag < 9), and WAR_AMBIENCE1 (soundm & 16) now and then while he
 * is in its sector. One at a time here: the nearest (for its range) in the
 * mixer's ambience voice, again when it ends. x, y, range, sound. */
static const int amb_tab[][4] = {
    { 8192, 55296, 8000, SND_WIND },    /* sprite 19 */
    { -29118, 9907, 10000, SND_WIND },  /* 35: the roof */
    { 17280, 60928, 4096, SND_WIND },   /* 440 */
    { 8960, 57472, 6000, SND_WIND + 1 },   /* 69: fire */
    { 19328, 54912, 500, SND_WIND + 1 },   /* 608 */
    { 23040, 47104, 500, SND_WIND + 1 },   /* 609 */
    { 29664, 46848, 500, SND_WIND + 1 },   /* 610 */
    { 22016, 49152, 2000, SND_WIND + 2 },  /* 441: the projector booth */
};
#define N_AMB 8
static int amb_t, war_t = 26 * 20;

static int snd_tics(int id)             /* a sound's length in tics */
{
    const unsigned *d = (const unsigned *)item(D_SOUND);
    return (int)(d[2 + 2 * id] / 420u) + 1;   /* 10935 Hz / 26 */
}

static void amb_tic(void)
{
    int k, best = -1, bv = 0;
    if (war_t) war_t--;
    else if (psect == 258) {            /* sprite 626: WAR_AMBIENCE1, every 40-80 s in sector 258 */
        snd_amb(SND_WIND + 3, 200);
        war_t = 26 * 40 + rnd() % (26 * 40);
        amb_t = snd_tics(SND_WIND + 3);
        return;
    }
    if (amb_t) { amb_t--; return; }
    for (k = 0; k < N_AMB; k++) {
        int dx = px - amb_tab[k][0], dy = py - amb_tab[k][1], d, r = amb_tab[k][2], v;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx >= r || dy >= r) continue;
        d = dx > dy ? dx + (dy >> 1) : dy + (dx >> 1);
        if (d >= r) continue;
        v = 64 + (int)((unsigned)(r - d) * 160u / (unsigned)r);   /* 64 at the edge, 224 on it */
        if (v > bv) { bv = v; best = k; }
    }
    if (best < 0) return;
    snd_amb(amb_tab[best][3], bv);
    amb_t = snd_tics(amb_tab[best][3]);
}

static void spray_tic(int i)
{
    int s = th_st[i], c = (s >> 2) & 63, g = s >> 8;
    unsigned char *p = TR(i);
    if (c < 63) c++;
    if (g) g--;
    else {                              /* (drink) GAME.CON: "ifpdistl 8192 soundonce WATER_GURGLE" */
        int dx = px - rd32(p + SP_X), dy = py - rd32(p + SP_Y), d, v;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        d = dx > dy ? dx + (dy >> 1) : dy + (dx >> 1);
        if (d < 8192) {
            v = 200 - (d >> 5);
            snd_amb(SND_GURGLE, v < 40 ? 40 : v);   /* (amb) the ambience voice */
            g = 78;
        }
    }
    th_st[i] = g << 8 | c << 2 | ((s + 1) & 3);
    set_pic(i, sp_pics + (th_st[i] & 3), th_z[i]);
}

/* (drink) GAME.CON TOILETWATER: Duke alive, within RETRIEVEDISTANCE (844),
 * facing it, use held, under 100 health, 32 tics since the last sip: one
 * health and DUKE_DRINKING */
/* (snd) sector.c checksectors: use with nothing to use, a wall within 512
 * ahead (hits()): DUKE_SEARCH, 1 in 16 DUKE_SEARCH2 */
static int rnd(void);
static int find_sector(int s, int x, int y);
static void use_search(void)
{
    int c = cos_(pang), s = sin_(pang), sect = psect, d, i;
    for (i = n_map; i < nth; i++) {     /* a fountain in front: his drink, not a grunt */
        unsigned char *p = TR(i);
        int dx, dy;
        if (th_kind[i] != K_SPRAY) continue;
        dx = rd32(p + SP_X) - px;
        dy = rd32(p + SP_Y) - py;
        if (dx < 844 && dx > -844 && dy < 844 && dy > -844 && (dx * (c >> 2) + dy * (s >> 2)) > 0) return;
    }
    for (d = 32; d <= 512; d += 32) {
        int x = px + ((d * c) >> 14), y = py + ((d * s) >> 14);
        sect = find_sector(sect, x, y);
        if (sect < 0 || pz < plane_z(sect, 0, x, y) || pz > plane_z(sect, 1, x, y)) {
            snd_duke((rnd() & 255) < 16 ? SND_SEARCH + 1 : SND_SEARCH, 256);
            return;
        }
    }
}

static void use_drink(void)
{
    int i, fx = cos_(pang), fy = sin_(pang);
    if (p_dead || p_health >= 100) return;
    for (i = n_map; i < nth; i++) {
        unsigned char *p = TR(i);
        int dx, dy, d2, proj;
        if (th_kind[i] != K_SPRAY || ((th_st[i] >> 2) & 63) < 32) continue;
        dx = rd32(p + SP_X) - px;
        dy = rd32(p + SP_Y) - py;
        if (dx > 844 || dx < -844 || dy > 844 || dy < -844) continue;
        d2 = dx * dx + dy * dy;
        if (d2 >= 844 * 844) continue;
        proj = (dx * (fx >> 2) + dy * (fy >> 2)) >> 12;
        if (proj <= 0 || proj * proj * 2 < d2) continue;
        p_health++;
        snd_duke(SND_DRINK, 256);
        th_st[i] &= ~(63 << 2);
        return;
    }
}

static void break_thing(int i)
{
    unsigned char *p = TR(i);
    int pic = rd16(p + SP_PIC), k = pic == 571 ? 0 : pic == 569 ? 1 : pic == 981 ? 2 : 3;   /* (grate) 3: GRATE1 -> BGRATE1 */
    const unsigned char *e = pic_entry(br_pics + k);
    th_kind[i] = K_STATIC;
    if (k < 3)                          /* (spray) water from it */
        spawn_spray(i, rd32(p + SP_X), rd32(p + SP_Y), rd32(p + SP_ZBOT), rd16(p + SP_SECT), k == 1 ? 34 : 24, k == 1 ? 34 : 32);
    if (k < 2) {
        p[SP_CST] &= ~(1 | 8);
        p[SP_FLAGS] &= ~2;
    }
    set_pic(i, br_pics + k, rd32(p + SP_ZBOT) + rd8s(e + 11) * rd16(p + SP_YREP) * 4);
    snd(k == 3 ? SND_VENT : SND_GLASS, 220);   /* (grate) VENT_BUST */
}

static void hit_thing(int i)
{
    if (th_kind[i] == K_CRACK) {        /* only blasts reach these (blast()) */
        arm(rd16(TR(i) + SP_HITAG));
        detonate(i);
    } else if (th_kind[i] == K_SEENINE) {
        /* (chain) actors.c: only a canister not yet armed (shade not -32)
         * looks for hits -- the one hit goes at once (lotag 0); its group
         * (hitag) is armed, each with its own lotag fuse, and later blasts no
         * longer cut those short: they go off one after another */
        if (th_st[i] != 0) return;
        th_shot[i] = 1;
        th_lot[i] = 0;
        th_st[i] = 1;
        arm(rd16(TR(i) + SP_HITAG));
    } else if (th_kind[i] == K_FAN)
        break_fan(i);
    else if (th_kind[i] == K_ENEMY)     /* (ai) */
        en_hurt(i, shot_dmg);
    else if (th_kind[i] == K_ESUF) {    /* (suffer) shot again: PRED_DYING, down for good */
        en_say(i, 2);
        en_suf_end(i);
    }
    else if (th_kind[i] == K_BREAK)     /* (break) */
        break_thing(i);
}

/* a blast at (x, y): canisters, the fan and cracked walls within r */
static void blast(int x, int y, int r)
{
    int j;
    for (j = 0; j < nth; j++) {
        int dx, dy;
        if (th_kind[j] != K_SEENINE && th_kind[j] != K_FAN && th_kind[j] != K_CRACK && th_kind[j] != K_ENEMY
            && th_kind[j] != K_BREAK) continue;
        dx = rd32(TR(j) + SP_X) - x;
        dy = rd32(TR(j) + SP_Y) - y;
        if (dx > -r && dx < r && dy > -r && dy < r) {
            if (th_kind[j] == K_ENEMY) en_hurt(j, 140);   /* (ai) RPG_WEAPON_STRENGTH */
            else hit_thing(j);
        }
    }
}

static void detonate(int i)
{
    snd(SND_EXPLODE, 256);              /* (audio) */
    unsigned char *p = TR(i);
    int x = rd32(p + SP_X), y = rd32(p + SP_Y), z = rd32(p + SP_ZBOT) - (32 << 8), j;
    quake = 16;
    se13_fire(rd16(p + SP_HITAG));
    spawn_boom(x, y, z, rd16(p + SP_SECT));
    th_kind[i] = K_NONE;
    (void)j;
    blast(x, y, BLAST);
}

static void seenine_tic(int i)
{
    unsigned char *p = TR(i);
    if (th_st[i] == 1) {                /* armed: the fuse */
        if (th_lot[i] > 0) {
            th_lot[i] -= 3;
            if (th_lot[i] <= 0) th_lot[i] = -99;
        } else {
            th_st[i] = 2;
            th_t[i] = 0;
        }
    } else if (th_st[i] == 2) {         /* SEENINE, SEENINEDEAD, + 1, then the bang */
        if (p[SP_CST] & 4) {
            detonate(i);
            return;
        }
        if (++th_t[i] == 3) {
            int pic = rd16(p + SP_PIC);
            th_t[i] = 0;
            if (pic == SEENINE_PIC) {
                w16(p, SP_PIC, SEENINE_PIC + 1);
                set_pic(i, PIC_DEAD, rd32(p + SP_ZBOT));
            } else if (pic == SEENINE_PIC + 1) {
                w16(p, SP_PIC, SEENINE_PIC + 2);
                set_pic(i, PIC_DEAD + 1, rd32(p + SP_ZBOT));
            } else
                detonate(i);
        }
    }
}

static void car_tic(int i)
{
    unsigned char *p = TR(i);
    int x = rd32(p + SP_X), y = rd32(p + SP_Y), s;
    th_t[i]++;
    if (th_t[i] == 4) {                 /* (shipsnd) actors.c: spritesound(WAR_AMBIENCE2) at t[0] 4; */
        snd_amb(SND_SHIP, 240);         /* USER.CON flags 16: heard anywhere. The ambience voice: */
        amb_t = snd_tics(SND_SHIP);     /* the roof's wind waits until it ends */
    }
    x += (292 * (short)rd16(p + SP_AXX)) >> 14;     /* xvel 292 along its heading */
    y += (292 * (short)rd16(p + SP_AXY)) >> 14;
    w32(p, SP_X, x);
    w32(p, SP_Y, y);
    w32(p, SP_ZTOP, rd32(p + SP_ZTOP) + 720);        /* zvel 360, applied twice */
    w32(p, SP_ZBOT, rd32(p + SP_ZBOT) + 720);
    s = find_sector(rd16(p + SP_SECT), x, y);
    if (s >= 0) w16(p, SP_SECT, s);
    if (th_t[i] > 26 * 8) {             /* it blows up */
        int k;
        quake = 16;
        snd(SND_EXPLODE, 256);          /* (shipsnd) actors.c: sound(RPG_EXPLODE): the crash, full volume */
        for (k = 0; k < 3; k++)
            spawn_boom(x + (rnd() & 1023) - 512, y + (rnd() & 1023) - 512, rd32(p + SP_ZBOT), rd16(p + SP_SECT));
        th_kind[i] = K_NONE;
    } else if ((th_t[i] & 3) == 0)
        spawn_boom(x, y, rd32(p + SP_ZBOT), rd16(p + SP_SECT));
}

static void boom_tic(int i)
{
    if (++th_t[i] >= 8 * 10) {          /* 10 frames, 8 tics each */
        th_kind[i] = K_NONE;
        return;
    }
    if ((th_t[i] & 7) == 0)
        set_pic(i, PIC_BOOM + (th_t[i] >> 3), th_z[i]);
}

/* a free thing (a spent one, or a new one at the end); -1: none */
static int new_thing(void)
{
    int i;
    for (i = n_map; i < nth; i++)       /* (sect) spawned things after the map's */
        if (th_kind[i] == K_NONE) return i;
    if (nth == MAXTH) return -1;
    return nth++;
}

/* the RPG: a rocket from the eye along the crosshair (RPG, xvel 644) */
static void fire_rpg(void)
{
    int i = new_thing(), c = cos_(pang), s = sin_(pang);
    unsigned char *p;
    if (i < 0) return;
    p = TR(i);
    w32(p, SP_X, px + ((c * 64) >> 14));
    w32(p, SP_Y, py + ((s * 64) >> 14));
    p[SP_FLAGS] = 0;
    p[SP_XREP] = 32;
    w16(p, SP_YREP, 32);
    p[SP_CST] = 2;
    w16(p, SP_SECT, psect);
    w16(p, SP_AXX, 0);
    w16(p, SP_AXY, 0);
    w16(p, SP_PIC, 2605);
    th_kind[i] = K_ROCKET;
    th_t[i] = 0;
    th_z[i] = pz + (4 << 8);
    th_vx[i] = (RPG_SPEED * c) >> 14;
    th_vy[i] = (RPG_SPEED * s) >> 14;
    th_vz[i] = ((VIEW_MID - phor) * 16 * RPG_SPEED) / FY;
    set_pic(i, PIC_ROCKET, th_z[i]);
}

static void rocket_boom(int i, int x, int y, int z, int sect)
{
    snd(SND_EXPLODE, 256);              /* (audio) */
    th_kind[i] = K_NONE;
    quake = 8;
    spawn_boom(x, y, z, sect);
    blast(x, y, RPG_BLAST);
}

/* a rocket's tic, in 4 steps: a wall, floor, ceiling or a thing it can
 * blow up stops it */
static void rocket_tic(int i)
{
    unsigned char *p = TR(i);
    int x = rd32(p + SP_X), y = rd32(p + SP_Y), z = th_z[i], sect = rd16(p + SP_SECT), k, j;
    if (++th_t[i] > 26 * 4) {           /* out of sight: gone */
        th_kind[i] = K_NONE;
        return;
    }
    for (k = 0; k < 4; k++) {
        int ns;
        x += th_vx[i] >> 2;
        y += th_vy[i] >> 2;
        z += th_vz[i] >> 2;
        ns = find_sector(sect, x, y);
        if (ns < 0 || z < plane_z(ns, 0, x, y) || z > plane_z(ns, 1, x, y)) {
            rocket_boom(i, x - (th_vx[i] >> 3), y - (th_vy[i] >> 3), z, sect);
            return;
        }
        sect = ns;
        for (j = 0; j < nth; j++) {
            unsigned char *q;
            int dx, dy;
            if (th_kind[j] != K_CRACK && th_kind[j] != K_SEENINE && th_kind[j] != K_FAN) continue;
            q = TR(j);
            if (q[SP_CST] & 4) continue;
            dx = rd32(q + SP_X) - x;
            dy = rd32(q + SP_Y) - y;
            if (dx > 256 || dx < -256 || dy > 256 || dy < -256) continue;
            if (z < rd32(q + SP_ZTOP) || z > rd32(q + SP_ZBOT)) continue;
            rocket_boom(i, x, y, z, sect);
            return;
        }
    }
    w32(p, SP_X, x);
    w32(p, SP_Y, y);
    w16(p, SP_SECT, sect);
    th_z[i] = z;
    set_pic(i, PIC_ROCKET, z);
}

static int have_card;                   /* the blue access card (ACCESSCARD, pal 21): set in mover_setup */

/* (weap) a weapon picked up: Duke's, and in his hands if it is new */
static void set_weapon(int w)
{
    snd(SND_SELECT, 140);               /* (audio) */
    cur_w = w;
    weapon = (w == W_RPG);
    wkb = 0;
}
static void take_weapon(int w)
{
    int had = (have_w >> w) & 1;
    have_w |= 1 << w;
    if (!had && wkb == 0 && !w_remote) set_weapon(w);
}

/* (weap) a thrown pipe bomb (HEAVYHBOMB): it flies, falls, lands and waits
 * for the detonator */
#define K_BOMB 10
#define PIC_BOMB 17
static void throw_bomb(void)
{
    int i = new_thing(), c = cos_(pang), s = sin_(pang);
    unsigned char *p;
    if (i < 0) return;
    p = TR(i);
    w32(p, SP_X, px + ((c * 64) >> 14));
    w32(p, SP_Y, py + ((s * 64) >> 14));
    p[SP_FLAGS] = 0;
    p[SP_XREP] = 32;
    w16(p, SP_YREP, 32);
    p[SP_CST] = 0;
    w16(p, SP_SECT, psect);
    w16(p, SP_AXX, 0);
    w16(p, SP_AXY, 0);
    w16(p, SP_PIC, 26);
    th_kind[i] = K_BOMB;
    th_t[i] = 0;
    th_z[i] = pz + (8 << 8);
    th_vx[i] = (420 * c) >> 14;
    th_vy[i] = (420 * s) >> 14;
    th_vz[i] = ((VIEW_MID - phor) * 16 * 420) / FY - 1024;
    set_pic(i, PIC_BOMB, th_z[i]);
}

static void bomb_tic(int i)
{
    unsigned char *p = TR(i);
    int x = rd32(p + SP_X), y = rd32(p + SP_Y), z = th_z[i], sect = rd16(p + SP_SECT), k;
    for (k = 0; k < 4; k++) {
        int ns, fz, cz;
        int nx = x + (th_vx[i] >> 2), ny = y + (th_vy[i] >> 2);
        ns = find_sector(sect, nx, ny);
        if (ns < 0 || z > plane_z(ns, 1, nx, ny) || z < plane_z(ns, 0, nx, ny)) {
            th_vx[i] = 0;               /* a wall: it drops there */
            th_vy[i] = 0;
        } else {
            x = nx;
            y = ny;
            sect = ns;
        }
        z += th_vz[i] >> 2;
        fz = plane_z(sect, 1, x, y);
        cz = plane_z(sect, 0, x, y);
        if (z >= fz) {                  /* down: it stays */
            z = fz;
            th_vx[i] = 0;
            th_vy[i] = 0;
            th_vz[i] = 0;
        } else if (z < cz + 256) {
            z = cz + 256;
            if (th_vz[i] < 0) th_vz[i] = 0;
        }
    }
    if (z < plane_z(sect, 1, x, y)) th_vz[i] += 176;   /* gravity a tic */
    w32(p, SP_X, x);
    w32(p, SP_Y, y);
    w16(p, SP_SECT, sect);
    th_z[i] = z;
    set_pic(i, PIC_BOMB, z);
}

/* the detonator: every pipe bomb out goes off */
static void detonate_bombs(void)
{
    int i;
    for (i = 0; i < nth; i++) {
        unsigned char *p;
        if (th_kind[i] != K_BOMB) continue;
        p = TR(i);
        rocket_boom(i, rd32(p + SP_X), rd32(p + SP_Y), th_z[i] - (8 << 8), rd16(p + SP_SECT));
    }
}

static int bombs_out(void)
{
    int i;
    for (i = 0; i < nth; i++)
        if (th_kind[i] == K_BOMB) return 1;
    return 0;
}

static void shoot_ray(int ang, int maxd);

/* (shells) a spent casing from Duke's gun (game.c spawn SHELL / SHOTGUNSHELL
 * from the player): 128 ahead along his angle less up to 63, at the eye
 * (+3 or +6 up), off sideways (the angle - 512; the chaingun's and shotgun's
 * the other way) at xvel 20, tossed up by up to 255. 4 x 4 repeat. */
static void spawn_shell(int shotgun, int other_side)
{
    int i = new_thing(), a, d, c, s;
    unsigned char *p;
    if (i < 0) return;
    p = TR(i);
    a = (pang - (rnd() & 63) + 8) & 2047;
    w32(p, SP_X, px + (cos_(a) >> 7));
    w32(p, SP_Y, py + (sin_(a) >> 7));
    p[SP_FLAGS] = 0;
    p[SP_XREP] = 4;
    w16(p, SP_YREP, 4);
    p[SP_CST] = 2;
    w16(p, SP_SECT, psect);
    w16(p, SP_AXX, 0);
    w16(p, SP_AXY, 0);
    w16(p, SP_PIC, shotgun ? 2535 : 2533);
    d = (a - 512 + (other_side ? 1024 : 0)) & 2047;
    c = cos_(d);
    s = sin_(d);
    th_kind[i] = K_SHELL;
    th_t[i] = 0;
    th_st[i] = shotgun ? PIC_SHELL + 2 : PIC_SHELL + (rnd() & 1);
    th_z[i] = pz + ((shotgun ? 6 : 3) << 8) - ((phor - VIEW_MID) << 4);
    th_vz[i] = -(rnd() & 255);
    th_vx[i] = (10 * c) >> 14;          /* xvel 20: 10 units a tic (movesprite) */
    th_vy[i] = (10 * s) >> 14;
    th_lot[i] = 20;                     /* its xvel: 1 less a tic, gone at 0 */
    set_pic(i, th_st[i], th_z[i]);
}

/* (shells) actors.c case SHELL: it drifts, falls (zvel += 58 a tic to 512),
 * tumbles (flipped every 3 tics), gone when its xvel runs out or below the floor */
static void shell_tic(int i)
{
    unsigned char *p = TR(i);
    int x = rd32(p + SP_X) + th_vx[i], y = rd32(p + SP_Y) + th_vy[i], sect = rd16(p + SP_SECT), ns, fz;
    ns = find_sector(sect, x, y);
    if (ns >= 0) {
        sect = ns;
        w32(p, SP_X, x);
        w32(p, SP_Y, y);
        w16(p, SP_SECT, sect);
    }
    th_z[i] += th_vz[i] >> 1;
    if (th_vz[i] < 512) th_vz[i] += 58;
    fz = plane_z(sect, 1, rd32(p + SP_X), rd32(p + SP_Y));
    if (--th_lot[i] <= 0 || th_z[i] > fz + (24 << 8)) {
        th_kind[i] = K_NONE;
        return;
    }
    if (th_z[i] > fz) th_z[i] = fz;
    if (++th_t[i] % 3 == 0) p[SP_FLAGS] ^= 2;
    set_pic(i, th_st[i], th_z[i]);
}

/* a weapon's tic (Duke's kickback_pic, 26 a second): its animation, and the
 * pipe bomb leaving the hand at kb 7 */
/* (sway) Duke's weapon sway (player.c processinput / displayweapon), a tic:
 * walking, bobcounter grows by half the distance moved and the sway follows
 * it; standing (or in the air) the sway eases back to 1024 by 96 a tic. The
 * weapon then sits sin((sway / 2) + 512) / 1536 to the left and comes up by
 * 16 - |sin(sway / 2) >> 10| (at rest 0: our frames are composed at rest) */
static unsigned isqrt_(unsigned n);
static void sway_tic(void)
{
    int dx = px - bob_px, dy = py - bob_py, v, s;
    if (dx > 2000 || dx < -2000 || dy > 2000 || dy < -2000) v = 0;   /* (a transporter) */
    else v = (int)isqrt_((unsigned)(dx * dx + dy * dy));
    bob_px = px;
    bob_py = py;
    if (v < 32 || !on_ground) {
        s = w_sway & 2047;
        if (s > 1024 + 96) w_sway = s - 96;
        else if (s < 1024 - 96) w_sway = s + 96;
        else w_sway = 1024;
    } else
        w_sway = bob_cnt;
    if (on_ground) bob_cnt += v >> 1;
    bob_x = -sin_((w_sway >> 1) + 512) / 1536;
    s = sin_(w_sway >> 1) >> 10;
    if (s < 0) s = -s;
    bob_y = s - 16;
}

static void weapon_tic(void)
{
    /* (unsway) no sway_tic: the gentle bob is set in play() */
    if (qkick && ++qkick > 14) qkick = 0;
    if (!wkb) return;
    if (knuck_t) return;                /* (knuckle) the opening reload waits for the knuckles */
    wkb++;
    if (cur_w == W_PISTOL && wkb == 2) spawn_shell(0, 0);          /* (shells) */
    if (cur_w == W_SHOTGUN && wkb == 24) spawn_shell(1, 0);
    if (cur_w == W_PISTOL && wkb == 7) snd(SND_CLIPOUT, 180);      /* (audio) */
    if (cur_w == W_PISTOL && wkb == 20) snd(SND_CLIPIN, 180);
    if (cur_w == W_SHOTGUN && wkb == 13) snd(SND_COCK, 180);
    switch (cur_w) {
    case W_KNEE: if (wkb > 14) wkb = 0; break;
    case W_PISTOL:                      /* (reload) the 12th shot: the reload, kb 5-26 */
        if (wkb == 5 && (pistol_clip < 12 || pistol_ammo <= 0)) wkb = 0;
        else if (wkb > 26) { wkb = 0; pistol_clip = 0; }
        break;
    case W_SHOTGUN: if (wkb > 30) wkb = 0; break;
    case W_CHAIN: if (wkb > 3) wkb = 0; break;
    case W_RPG: if (wkb > 7) wkb = 0; break;
    case W_BOMB:
        if (w_remote) {
            if (wkb > 10) {
                wkb = 0;
                if (!bombs_out()) {
                    w_remote = 0;
                    if (!bomb_ammo) set_weapon(W_PISTOL);
                }
            }
        } else {
            if (wkb == 7) throw_bomb();
            if (wkb > 19) {
                wkb = 0;
                w_remote = 1;           /* the detonator in hand */
            }
        }
        break;
    }
}

/* the frame in Duke's hands now (player.c displayweapon) */
static int gun_pick(void)
{
    static const unsigned char pistol_f[5] = { 0, 1, 2, 0, 0 };
    static const unsigned char throw_f[21] = { 0,0,0,0,0,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2,2 };
    static const unsigned char remote_f[11] = { 0,1,1,2,1,1,0,0,0,0,0 };
    static const unsigned char knuck_f[11] = { 0,1,2,2,3,3,3,2,2,1,0 };   /* (knuckle) knuckle_frames */
    int k = wkb;
    if (fist_t) return GF_FIST;         /* (nuke) */
    if (knuck_t) return GF_KNUCK + knuck_f[knuck_t >> 1];
    if (card_t) return card_t <= 10 ? GF_CARD : card_t <= 15 ? GF_CARD + 1 : GF_CARD + 2;   /* (card) ((card3) Duke's frames: incs >> 3) */
    if (qkick) return (qkick < 5 || qkick > 9) ? GF_KNEE : GF_KNEE + 1;
    switch (cur_w) {
    case W_KNEE: return k == 0 ? GF_NONE : (k < 5 || k > 9) ? GF_KNEE : GF_KNEE + 1;
    case W_PISTOL:
        if (k < 5) return pistol_f[k];
        if (k < 10) return GF_RELOAD;
        if (k < 20) return GF_RELOAD + 1;
        if (k < 23) return GF_RELOAD + 2;
        if (k < 25) return GF_RELOAD + 3;
        return GF_RELOAD + 4;
    case W_SHOTGUN:
        if (k == 1 || k == 2) return GF_SHOT + 1;
        if (k == 3 || k == 4) return GF_SHOT + 2;
        if (k == 5 || (k >= 9 && k <= 12)) return GF_SHOT + 3;
        if (k >= 13 && k <= 15) return GF_SHOT + 4;
        if ((k >= 16 && k <= 19) || (k >= 24 && k <= 27)) return GF_SHOT + 5;
        if (k >= 20 && k <= 23) return GF_SHOT + 6;
        if (k >= 28 && k <= 30) return GF_SHOT + 7;
        return GF_SHOT;
    case W_CHAIN: return k == 0 ? GF_CHAIN : (k & 1) ? GF_CHAIN + 1 : GF_CHAIN + 2;
    case W_RPG: return (k > 0 && k < 8) ? GF_RPG + 1 : GF_RPG;
    case W_BOMB:
        if (w_remote) return GF_REMOTE + remote_f[k < 11 ? k : 0];
        return GF_THROW + throw_f[k < 21 ? k : 0];
    }
    return 0;
}

/* B: the weapon in hand fires (as soon as it is ready) */
static void fire_weapon(void)
{
    int k;
    if (card_t) return;                 /* (card) the hand is busy */
    switch (cur_w) {
    case W_KNEE:
        wkb = 1;
        snd(SND_KICK, 160);             /* (audio) */
        shoot_ray(pang, 1024);
        break;
    case W_PISTOL:
        if (pistol_ammo <= 0) return;
        pistol_ammo--;
        pistol_clip++;
        wkb = 1;
        muzzle = 4;
        snd(SND_PISTOL, 200);           /* (audio) */
        shoot_ray(pang, 8192);
        break;
    case W_SHOTGUN:
        if (shot_ammo <= 0) return;
        shot_ammo--;
        wkb = 1;
        muzzle = 4;
        snd(SND_SHOTGUN, 220);          /* (audio) */
        for (k = 0; k < 7; k++)         /* 7 pellets, spread */
            shoot_ray((pang + (rnd() & 63) - 32) & 2047, 8192);
        break;
    case W_CHAIN:
        if (chain_ammo <= 0) return;
        chain_ammo--;
        wkb = 1;
        snd(SND_CHAINGUN, 180);         /* (audio) */
        if (++chain_shell % 3 == 0) spawn_shell(0, 1);            /* (shells) */
        muzzle = 3;
        shoot_ray((pang + (rnd() & 15) - 8) & 2047, 8192);
        break;
    case W_RPG:
        if (rpg_ammo <= 0) return;
        rpg_ammo--;
        wkb = 1;
        muzzle = 6;
        snd(SND_RPG, 220);              /* (audio) */
        fire_rpg();
        break;
    case W_BOMB:
        if (w_remote) {
            wkb = 1;
            detonate_bombs();
        } else if (bomb_ammo > 0) {
            bomb_ammo--;
            wkb = 1;
        }
        break;
    }
}

/* (inv) checkavailinven: the first item left */
static void inv_avail(void)
{
    int k;
    inv_icon = 0;
    for (k = 1; k < INV_N; k++)
        if (inv[k] > 0) { inv_icon = k; return; }
}

static void inv_next(void)
{
    int k, j = inv_icon;
    for (k = 1; k < INV_N; k++) {
        j = j + 1 < INV_N ? j + 1 : 1;
        if (inv[j] > 0) { inv_icon = j; return; }
    }
}

static void inv_use(void)
{
    int j;
    switch (inv_icon) {
    case 1:                             /* first aid: up to 100 health, what is left stays */
        j = 100 - p_health;
        if (j <= 0) return;
        if (inv[1] > j) { inv[1] -= j; p_health = 100; }
        else { p_health += inv[1]; inv[1] = 0; inv_avail(); }
        snd(SND_GETITEM, 200);
        break;
    case 2:                             /* steroids: once, then they wear off */
        if (inv[2] == 400) { inv[2]--; snd(SND_GETITEM, 200); }
        break;
    case 3: holo_on ^= 1; break;        /* (no enemies yet to fool) */
    case 4:
        if (jet_on) { jet_on = 0; on_ground = 0; pvz = 0; snd(SND_JETOFF, 200); }   /* (sfx) */
        else { jet_on = 1; snd(SND_JETON, 200); }
        break;
    case 5: heat_on ^= 1; break;        /* (no green view yet) */
    }
}

static void inv_tic(void)
{
    if (inv[2] > 0 && inv[2] < 400 && !--inv[2]) inv_avail();
    if (heat_on && --inv[5] <= 0) { inv[5] = 0; heat_on = 0; inv_avail(); }
    if (holo_on && --inv[3] <= 0) { inv[3] = 0; holo_on = 0; inv_avail(); }
    if (jet_on) {
        if (jet_on < 11) { jet_on++; pz -= jet_on << 7; }  /* lifting off */
        if (--inv[4] <= 0) { inv[4] = 0; jet_on = 0; on_ground = 0; pvz = 0; inv_avail(); }
    }
}

/* an item at Duke's feet: his */
static void pickup_tic(int i)
{
    unsigned char *p = TR(i);
    int dx = rd32(p + SP_X) - px, dy = rd32(p + SP_Y) - py, dz = rd32(p + SP_ZBOT) - (pz + PHEIGHT), pic;
    if (dx > 400 || dx < -400 || dy > 400 || dy < -400 || dz > (32 << 8) || dz < -(32 << 8)) return;
    pic = rd16(p + SP_PIC);
    {   /* (inv) first aid, steroids, holoduke, jetpack, night vision: into the inventory (if not full) */
        int k = pic == 53 ? 1 : pic == 55 ? 2 : pic == 1348 ? 3 : pic == 57 ? 4 : pic == 59 ? 5 : 0;
        if (k) {
            if (inv[k] >= inv_full[k]) return;
            inv[k] = inv_full[k];
            inv_icon = k;
            pic = -1;
        }
    }
    if (pic == RPGSPRITE_PIC) {
        have_rpg = 1;
        rpg_ammo += 4;
        take_weapon(W_RPG);
    } else if (pic == RPGAMMO_PIC)
        rpg_ammo += 4;
    else if (pic == 60)                 /* ACCESSCARD */
        have_card = 1;
    /* (weap) GAME.CON / USER.CON amounts */
    else if (pic == 21) pistol_ammo += 48;          /* FIRSTGUNSPRITE */
    else if (pic == 40) pistol_ammo += 12;          /* AMMO (PISTOLAMMOAMOUNT) */
    else if (pic == 28) { shot_ammo += 10; take_weapon(W_SHOTGUN); }   /* SHOTGUNSPRITE */
    else if (pic == 49) shot_ammo += 10;            /* SHOTGUNAMMO */
    else if (pic == 22) { chain_ammo += 50; take_weapon(W_CHAIN); }    /* CHAINGUNSPRITE */
    else if (pic == 41) chain_ammo += 50;           /* BATTERYAMMO */
    else if (pic == 47) { bomb_ammo += 5; take_weapon(W_BOMB); }       /* HBOMBAMMO (HANDBOMBBOX) */
    else if (pic == 26) { bomb_ammo += 1; take_weapon(W_BOMB); }       /* HEAVYHBOMB */
    else if (pic == 51) p_health += 10;             /* COLA */
    else if (pic == 52) p_health += 30;             /* SIXPAK */
    /* (inv) FIRSTAID (53) goes into the inventory now */
    else if (pic == 100) { p_health += 50; if (p_health > 200) p_health = 200; }   /* ATOMICHEALTH */
    else if (pic == 54) p_armor = 100;              /* SHIELD */
    if (pic != 100 && p_health > 100 && pic >= 51 && pic <= 53) p_health = 100;
    if (pistol_ammo > 200) pistol_ammo = 200;
    if (shot_ammo > 50) shot_ammo = 50;
    if (chain_ammo > 200) chain_ammo = 200;
    if (bomb_ammo > 50) bomb_ammo = 50;
    th_kind[i] = K_NONE;
    pickup_flash = 8;
    if (pic == 21 || pic == 22 || pic == 23 || pic == 28) snd_duke(SND_GETWEAPON + (rnd() & 3), 256);   /* (level) his line, his voice */   /* (audio) Duke's line */
    else snd(SND_GETITEM, 200);
}

/* ── touchplates, activators and lifts (SE 31) ── */
#define D_TRIG 14
#define MAXTRIG 48
#define MAXLIFT 8
#define LIFT_SPEED 512                  /* z units a tic */
static int ntrig, trig_kind[MAXTRIG], trig_sect[MAXTRIG], trig_lot[MAXTRIG];
static int nlift, lift_sect[MAXLIFT], lift_a[MAXLIFT], lift_b[MAXLIFT], lift_z[MAXLIFT], lift_goal[MAXLIFT];
static int lift_ceil[MAXLIFT], lift_spd[MAXLIFT];   /* (se32) a ceiling (SE 32), z units a tic */
static int touch_last = -1;

static void trig_setup(void)
{
    const unsigned char *e = item(D_TRIG);
    int n = rd32(e), k;
    ntrig = nlift = 0;
    for (k = 0; k < n; k++) {
        const unsigned char *r = e + 4 + k * 16;
        int kind = rd16(r);
        if (kind == 5) {                /* (se32) SE 32: the ceiling between its z (shut) and its own;
                                         * assets.py already shut it (the angle not 1536) */
            if (nlift == MAXLIFT) continue;
            lift_sect[nlift] = rd16(r + 2);
            lift_a[nlift] = rd32(r + 8);
            lift_b[nlift] = rd32(r + 12);
            lift_z[nlift] = rd16(r + 4) == 1536 ? lift_b[nlift] : lift_a[nlift];
            lift_goal[nlift] = lift_z[nlift];
            lift_ceil[nlift] = 1;
            lift_spd[nlift] = rd16(r + 6);
            nlift++;
            continue;
        }
        if (kind == 3) {                /* SE 31: between its z and the floor's own */
            if (nlift == MAXLIFT) continue;
            lift_sect[nlift] = rd16(r + 2);
            lift_a[nlift] = rd32(r + 8);
            lift_b[nlift] = rd32(r + 12);
            lift_z[nlift] = rd16(r + 4) == 1536 ? lift_b[nlift] : lift_a[nlift];
            lift_goal[nlift] = lift_z[nlift];
            lift_ceil[nlift] = 0;
            lift_spd[nlift] = LIFT_SPEED;
            *(int *)(SEC(lift_sect[nlift]) + S_FLOORZ) = lift_z[nlift];
            nlift++;
        } else if (ntrig < MAXTRIG) {
            trig_kind[ntrig] = kind;
            trig_sect[ntrig] = rd16(r + 2);
            trig_lot[ntrig] = rd16(r + 4);
            ntrig++;
        }
    }
}

/* the activators of this lotag operate their sectors (Duke's
 * operateactivators): a lift sets off, a door opens or shuts (operate_sector,
 * by the sector's lotag); a locked activator (kind 4) locks or unlocks its
 * sector instead */
static int trig_lock[MAXTRIG];
static void operate_sector(int s);
static void activate(int lotag)
{
    int k, l;
    for (k = 0; k < ntrig; k++) {
        if (trig_lot[k] != lotag) continue;
        if (trig_kind[k] == 4) {
            trig_lock[k] = !trig_lock[k];
            continue;
        }
        if (trig_kind[k] != 2) continue;
        for (l = 0; l < nlift; l++)
            if (lift_sect[l] == trig_sect[k] && lift_z[l] == lift_goal[l]) {
                lift_goal[l] = lift_z[l] == lift_a[l] ? lift_b[l] : lift_a[l];
                if (lift_ceil[l]) snd(SND_EDOOR, 200);   /* (se32) its MUSICANDSFX: DOOR_OPERATE4 */
            }
        operate_sector(trig_sect[k]);
    }
}

/* is sector s locked (an ACTIVATORLOCKED in it, not yet unlocked) */
static int sector_locked(int s)
{
    int k, r = 0;
    for (k = 0; k < ntrig; k++)
        if (trig_kind[k] == 4 && trig_sect[k] == s && trig_lock[k]) r = 1;
    return r;
}

/* Duke stepping onto a touchplate's sector */
static void touch_tic(void)
{
    int k;
    if (!on_ground || psect == touch_last) return;
    touch_last = psect;
    for (k = 0; k < ntrig; k++)
        if (trig_kind[k] == 1 && trig_sect[k] == psect) activate(trig_lot[k]);
}

/* lifts move, and the things standing in them (the floor is committed
 * between frames, commit_sectors) */
static void lifts_tic(void)
{
    int l, i;
    for (l = 0; l < nlift; l++) {
        int d = lift_goal[l] - lift_z[l];
        if (!d) continue;
        if (d > lift_spd[l]) d = lift_spd[l];
        if (d < -lift_spd[l]) d = -lift_spd[l];
        lift_z[l] += d;
        if (lift_ceil[l]) continue;     /* (se32) a ceiling carries nothing */
        ride(lift_sect[l], d);          /* (lift) enemies too */
    }
}

/* between frames: the lifts' floors into the sector records */
static void lifts_commit(void)
{
    int l;
    for (l = 0; l < nlift; l++)
        *(int *)(SEC(lift_sect[l]) + (lift_ceil[l] ? S_CEILZ : S_FLOORZ)) = lift_z[l];   /* (se32) */
}

/* ── light switches (SE 12) ──────────────────────────────────────────────
 * C on a switch sprite flips every switch of its channel (lotag) between its
 * two pictures and steps that channel's light effectors (SE 12, hitag =
 * channel): off -> 1, flickering on -> 3, on -> 3 (sector.c checkhitswitch).
 * Each tic (actors.c): 1 brings the sector's floor and ceiling shade and its
 * walls' down by 2 until the floor is at the effector's shade (then 2, on);
 * 3 puts the floor and ceiling back to their own shades, the walls to the
 * floor's (as Duke), then 0. Sprites in the sector take its shade (Duke's
 * animatesprites: all but pickups, cracks, explosions). D_LIGHT from
 * assets.py; the theatre's start lit (state 2, shades already brought down). */
#define D_LIGHT 16
#define MAXSE12 40                      /* E1L1 has 33 */
#define MAXSWPIC 8
#define SWITCH_REACH 1280               /* neartag's reach */
static int se12_n, se12_sect[MAXSE12], se12_hit[MAXSE12], se12_shade[MAXSE12], se12_t1[MAXSE12], se12_t2[MAXSE12], se12_st[MAXSE12], se12_nw[MAXSE12];
static const short *se12_w[MAXSE12];
static int sw_n, sw_base[MAXSWPIC], sw_pic[MAXSWPIC];
static int sw_dbg;
static int lights_busy;                 /* effectors in state 1 or 3: lights_tic has work */

static void lights_setup(void)
{
    /* plain indexing: jcc68k got "int b = *d++, pk = *d++;" wrong (d moved
     * once), and the misread count ran se12_w over sw_n and sw_base */
    const short *d = (const short *)item(D_LIGHT);
    int k, o, n, nsw;
    lights_busy = 0;                    /* (statics aren't zeroed at boot: set them) */
    sw_dbg = 0;
    nsw = d[0];
    o = 1;
    sw_n = 0;
    for (k = 0; k < nsw; k++) {
        if (sw_n < MAXSWPIC) {
            sw_base[sw_n] = d[o];
            sw_pic[sw_n] = d[o + 1];
            sw_n++;
        }
        o += 2;
    }
    n = d[o];
    o++;
    if (n > MAXSE12) n = MAXSE12;
    se12_n = n;
    for (k = 0; k < se12_n; k++) {
        se12_sect[k] = d[o];
        se12_hit[k] = d[o + 1];
        se12_shade[k] = d[o + 2];
        se12_t1[k] = d[o + 3];
        se12_t2[k] = d[o + 4];
        se12_st[k] = d[o + 5];
        se12_nw[k] = d[o + 6];
        se12_w[k] = d + o + 7;
        o += 7 + se12_nw[k];
    }
}

/* the things in sector s take its shade (its ceiling's under a sky) */
static void sector_sprites_shade(int s)
{
    const unsigned char *sa = SEC(s);
    int l = (sa[S_CSTAT] & 1) ? rd8s(sa + S_CSHADE) : rd8s(sa + S_FSHADE), i;
    for (i = 0; i < nth; i++) {
        int kd = th_kind[i];
        if (kd == K_NONE || kd == K_PICKUP || kd == K_CRACK || kd == K_BOOM || kd == K_ROCKET || kd == K_SEENINE) continue;
        if (rd16(TR(i) + SP_SECT) != s) continue;
        TR(i)[SP_SHADE] = (unsigned char)l;
    }
}

static void lights_tic(void)
{
    int k, j;
    if (!lights_busy) return;           /* (33 effectors a tic cost the 68000 ~5% of its frames) */
    for (k = 0; k < se12_n; k++) {
        unsigned char *sa = SEC(se12_sect[k]);
        if (se12_st[k] == 3) {          /* lights going off */
            sa[S_FSHADE] = (unsigned char)se12_t1[k];
            sa[S_CSHADE] = (unsigned char)se12_t2[k];
            for (j = 0; j < se12_nw[k]; j++)
                WAL(se12_w[k][j])[W_SHADE] = (unsigned char)se12_t1[k];
            se12_st[k] = 0;
            lights_busy--;
            sector_sprites_shade(se12_sect[k]);
        } else if (se12_st[k] == 1) {   /* flickering on */
            if (rd8s(sa + S_FSHADE) > se12_shade[k]) {
                sa[S_FSHADE] = (unsigned char)(rd8s(sa + S_FSHADE) - 2);
                sa[S_CSHADE] = (unsigned char)(rd8s(sa + S_CSHADE) - 2);
                for (j = 0; j < se12_nw[k]; j++) {
                    unsigned char *wa = WAL(se12_w[k][j]);
                    wa[W_SHADE] = (unsigned char)(rd8s(wa + W_SHADE) - 2);
                }
            } else {
                se12_st[k] = 2;
                lights_busy--;
            }
            sector_sprites_shade(se12_sect[k]);
        }
    }
}

/* which of the switch pictures pic is (either frame), or -1. (A function,
 * not a loop with break: jcc68k looped forever on that inner break.) */
static int sw_index(int pic)
{
    int k;
    for (k = 0; k < sw_n; k++)
        if (pic == sw_base[k] || pic == sw_base[k] + 1) return k;
    return -1;
}

/* C: the switch Duke faces within reach (45 degrees either side): flip it.
 * 1 if there was one */
static int use_switch_(void);
static void sw_flip(int best);
static int use_switch(void)
{
    int r = use_switch_();
    if (r == 1) snd(SND_SWITCH, 200);   /* (audio) ((card) 2: an access switch, quiet until the card goes in) */
    return r;
}
static int use_switch_(void)
{
    int i, best = -1, bestd = SWITCH_REACH * SWITCH_REACH, fx = cos_(pang), fy = sin_(pang), lot, k;
    for (i = 0; i < nth; i++) {
        unsigned char *p = TR(i);
        int dx, dy, d2, proj;
        if (th_kind[i] == K_NONE || !(p[SP_CST] & 64)) continue;
        dx = rd32(p + SP_X) - px;
        dy = rd32(p + SP_Y) - py;
        if (dx > SWITCH_REACH || dx < -SWITCH_REACH || dy > SWITCH_REACH || dy < -SWITCH_REACH) continue;
        d2 = dx * dx + dy * dy;
        if (d2 >= bestd) continue;
        proj = (dx * (fx >> 2) + dy * (fy >> 2)) >> 12;   /* along the view */
        if (proj <= 0 || proj * proj * 2 < d2) continue;
        best = i;
        bestd = d2;
    }
    sw_dbg = (sw_dbg & 0xFFFF0000) + 0x10000 + (best + 1);
    if (best < 0) return 0;
    if (TR(best)[SP_CST] & 128) {       /* (card) an access switch: with the card Duke's hand puts it in */
        if (have_card && !card_t) {     /* (sector.c ACCESSSWITCH: access_incs = 1); it works at 12 */
            card_t = 1;
            card_sw = best;
        }
        return 2;
    }
    sw_flip(best);
    return 1;
}

/* every switch of best's channel flips, its lights and activators work */
static void sw_flip(int best)
{
    int i, lot, k;
    lot = rd16(TR(best) + SP_LOTAG);
    for (i = 0; i < nth; i++) {         /* every switch of the channel flips */
        unsigned char *p = TR(i);
        int pic;
        if (th_kind[i] == K_NONE || !(p[SP_CST] & 64) || rd16(p + SP_LOTAG) != lot) continue;
        pic = rd16(p + SP_PIC);
        k = sw_index(pic);
        if (k >= 0) {
            int on = pic == sw_base[k];          /* off now: on next */
            const unsigned char *e = pic_entry(sw_pic[k] + on);
            w32(p, SP_ADDR, rd32(e));
            p[SP_LH] = e[4];
            w16(p, SP_PIC, sw_base[k] + on);
        }
    }
    for (k = 0; k < se12_n; k++)
        if (se12_hit[k] == lot) {
            int st = se12_st[k];
            if (st == 0 || st == 2) lights_busy++;     /* 1 and 3 already are */
            st = st == 0 ? 1 : 3;
            se12_st[k] = st;
        }
    activate(lot);                      /* and the channel's activators (checkhitswitch) */
}

/* (card) a tic of the card going in (player.c access_incs): at 12 the switch
 * works (checkhitswitch) and the card stays in it (got_access cleared) */
/* (knuckle) player.c: Duke cracks his knuckles as the level starts and
 * after 777 tics (30 s) with no input: knuckle_incs 1 .. 21, the crack's
 * sound at 10 (and, after the first 8.5 s, "What are you waiting for?" or
 * "Come on!"); B stops it */
static void knuck_tic(void)
{
    knuck_clock++;
    if (p_dead) {
        knuck_t = 0;
        return;
    }
    if (crack_time > 0 && --crack_time == 0) {
        knuck_t = 1;
        crack_time = 777;
    }
    if (!knuck_t) return;
    if (++knuck_t == 10) {
        if (knuck_clock > 1024 * 26 / 120)
            snd_duke(SND_KNUCKLE + 1 + (rnd() & 1), 256);
        snd(SND_KNUCKLE, 256);
    } else if (knuck_t == 22)
        knuck_t = 0;
}

static void card_tic(void)
{
    if (!card_t) return;
    if (++card_t == 12 && card_sw >= 0) {
        sw_flip(card_sw);
        snd(SND_SWITCH, 200);
        have_card = 0;
        card_sw = -1;
    }
    if (card_t > 20) card_t = 0;
}

/* ── swinging doors (sector lotag 23 + SE 11) and SE 10 ──────────────────
 * As Duke (sector.c operatesectors case 23, actors.c case 11): C on a
 * swinging door starts every door of its SE's hitag that is in the same
 * state (shut or open); each reverses its direction and turns its sector's
 * points about the SE (the pivot) a step a tic until a quarter turn, the
 * neighbours' matching points with them (Build's dragpoint). If Duke is
 * within 144 of a door's wall, it steps back and waits 8 tics. Duke's step
 * is (sector extra >> 3) x 2, and every sector's extra is 256 as the level
 * loads (premap.c; no GPSPEED in these doors): 64 a tic, 8 tics a quarter turn. SE 10 in a door's sector shuts it again after its
 * hitag in tics while Duke is not in that sector (the ceiling doors too).
 * The walls are written between frames (swing_commit), with the collision
 * normals of every wall that moved or ends at a moved point. */
#define D_SWING 17
#define MAXSWING 16                     /* E1L1 has 11 */
#define SWING_STEP 32                   /* x the direction (+-2): 256 >> 3 */
static int sd_n, sd_sect[MAXSWING], sd_hit[MAXSWING], sd_dir[MAXSWING], sd_close[MAXSWING], sd_px[MAXSWING], sd_py[MAXSWING];
static int sd_ang[MAXSWING], sd_go[MAXSWING], sd_wait[MAXSWING], sd_open[MAXSWING], sd_cnt[MAXSWING], sd_dirty[MAXSWING];
static int sd_nw[MAXSWING], sd_nr[MAXSWING];
/* (bdoor) its panel sprite: thing, centre and axis at angle 0 (from the
 * pivot), the room it stands in, the door sector's own heights and the room's */
static int sd_th[MAXSWING], sd_cx[MAXSWING], sd_cy[MAXSWING], sd_ax[MAXSWING], sd_ay[MAXSWING];
static int sd_room[MAXSWING], sd_cz[MAXSWING], sd_fz[MAXSWING];
static const int *sd_walls[MAXSWING];
static const int *sd_renorm[MAXSWING];
static int cd_delay[MAXDOORS], cd_cnt[MAXDOORS];

static void swing_setup(void)
{
    const int *d = (const int *)item(D_SWING);
    int k, o, n, j, q, nw, nc;
    n = d[0];
    o = 1;
    sd_n = 0;
    for (k = 0; k < n; k++) {
        nw = d[o + 6];
        q = o + 7;
        for (j = 0; j < nw; j++)
            q += 4 + d[q + 3];
        if (sd_n < MAXSWING) {
            sd_sect[sd_n] = d[o];
            sd_hit[sd_n] = d[o + 1];
            sd_dir[sd_n] = d[o + 2];
            sd_close[sd_n] = d[o + 3];
            sd_px[sd_n] = d[o + 4];
            sd_py[sd_n] = d[o + 5];
            sd_nw[sd_n] = nw;
            sd_walls[sd_n] = d + o + 7;
            sd_nr[sd_n] = d[q];
            sd_renorm[sd_n] = d + q + 1;
            sd_ang[sd_n] = 0;
            sd_go[sd_n] = 0;
            sd_wait[sd_n] = 0;
            sd_open[sd_n] = 0;
            sd_cnt[sd_n] = 0;
            sd_dirty[sd_n] = 0;
#ifdef SWING_TEST                         /* a test build: the doors start turned (as opening would) */
            sd_ang[sd_n] = 0 - SWING_TEST * sd_dir[sd_n] / 2;   /* (hinge) the opening way */
            sd_dirty[sd_n] = 1;
#endif
            sd_n++;
        }
        o = q + 1 + d[q];
    }
    for (k = 0; k < MAXDOORS; k++) {
        cd_delay[k] = 0;
        cd_cnt[k] = 0;
    }
    nc = d[o];
    o++;
    for (k = 0; k < nc; k++) {
        for (j = 0; j < ndoors; j++)
            if (doors[j] == d[o]) cd_delay[j] = d[o + 1];
        o += 2;
    }
    for (k = 0; k < sd_n; k++) {        /* (bdoor) the panels (things_setup ran first) */
        sd_th[k] = -1;
        sd_cz[k] = rd32(SEC(sd_sect[k]) + S_CEILZ);
        sd_fz[k] = rd32(SEC(sd_sect[k]) + S_FLOORZ);
    }
    for (j = 0; j < nth; j++) {
        unsigned char *p;
        if (th_kind[j] != K_DOOR) continue;
        p = TR(j);
        k = rd16(p + SP_HITAG);
        if (k >= sd_n) continue;
        sd_th[k] = j;
        sd_cx[k] = rd32(p + SP_X) - sd_px[k];
        sd_cy[k] = rd32(p + SP_Y) - sd_py[k];
        sd_ax[k] = (short)rd16(p + SP_AXX);
        sd_ay[k] = (short)rd16(p + SP_AXY);
        sd_room[k] = rd16(p + SP_SECT);
    }
}

static unsigned isqrt_(unsigned n)
{
    unsigned r = 0, b = 1u << 30;
    while (b > n) b >>= 2;
    while (b) {
        if (n >= r + b) {
            n -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return r;
}

/* a wall's unit normal into its sector again (as assets.py) */
static void wall_renorm(int w)
{
    unsigned char *wa = WAL(w);
    const unsigned char *wb = WAL(rd16(wa + W_POINT2));
    int dx = rd32(wb + W_X) - rd32(wa + W_X), dy = rd32(wb + W_Y) - rd32(wa + W_Y), l;
    if (dx > 23000 || dx < -23000 || dy > 23000 || dy < -23000) return;
    l = (int)isqrt_((unsigned)(dx * dx) + (unsigned)(dy * dy));
    if (l == 0) return;
    w16(wa, W_NX, (0 - dy) * 16384 / l);
    w16(wa, W_NY, dx * 16384 / l);
}

/* door k's points at its angle (between frames) */
static void swing_apply(int k)
{
    const int *d = sd_walls[k];
    int j, i, q = 0, a = sd_ang[k] & 2047, c = sintab[(a + 512) & 2047], s = sintab[a];
    for (j = 0; j < sd_nw[k]; j++) {
        int w = d[q], mx = d[q + 1], my = d[q + 2], nd = d[q + 3];
        int x = sd_px[k] + ((mx * c - my * s) >> 14);
        int y = sd_py[k] + ((my * c + mx * s) >> 14);
        w32(WAL(w), W_X, x);
        w32(WAL(w), W_Y, y);
        for (i = 0; i < nd; i++) {
            w32(WAL(d[q + 4 + i]), W_X, x);
            w32(WAL(d[q + 4 + i]), W_Y, y);
        }
        q += 4 + nd;
    }
    for (j = 0; j < sd_nr[k]; j++)
        wall_renorm(sd_renorm[k][j]);
    if (sd_th[k] >= 0) {                /* (bdoor) shut: the sector; turned: the panel */
        unsigned char *p = TR(sd_th[k]), *sa = SEC(sd_sect[k]);
        if (a == 0) {
            p[SP_CST] |= 4;
            w32(sa, S_CEILZ, sd_cz[k]);
            w32(sa, S_FLOORZ, sd_fz[k]);
        } else {
            int x = sd_px[k] + ((sd_cx[k] * c - sd_cy[k] * s) >> 14);
            int y = sd_py[k] + ((sd_cy[k] * c + sd_cx[k] * s) >> 14);
            int ns;
            w32(p, SP_X, x);
            w32(p, SP_Y, y);
            w16(p, SP_AXX, (sd_ax[k] * c - sd_ay[k] * s) >> 14);
            w16(p, SP_AXY, (sd_ay[k] * c + sd_ax[k] * s) >> 14);
            ns = find_sector(sd_room[k], x, y);
            w16(p, SP_SECT, ns >= 0 ? ns : sd_room[k]);
            p[SP_CST] &= ~4;
            w32(sa, S_CEILZ, rd32(SEC(sd_room[k]) + S_CEILZ));
            w32(sa, S_FLOORZ, rd32(SEC(sd_room[k]) + S_FLOORZ));
        }
    }
}

/* ── sliding doors (lotag 25 + SE 15) and stretching sectors (27 + SE 20) ──
 * sector.c case 25: every SE 15 of the used one's hitag reverses (ang +=
 * 1024) and opens or shuts; actors.c case 15: the sector's points move 16 a
 * tic along the SE's angle (Duke's ms() with no turn: pivot + offset) for
 * extra >> 3 tics (32: 512 units), then back. case 27 / actors.c case 20:
 * the SE's two nearest points move 8 a tic along its angle, out until
 * t3 >> 6 reaches extra >> 6 (the stage curtains: 2560), back to 0. Both
 * written between frames (mover_commit), as the swinging doors. */
#define D_MOVER 18
#define MAXSLIDE 8                      /* E1L1 has 4 */
#define MAXSTRETCH 8                    /* E1L1 has 6 */
static int sl_n, sl_sect[MAXSLIDE], sl_hit[MAXSLIDE], sl_ang[MAXSLIDE], sl_max[MAXSLIDE], sl_px[MAXSLIDE], sl_py[MAXSLIDE];
static int sl_t3[MAXSLIDE], sl_t4[MAXSLIDE], sl_open[MAXSLIDE], sl_dirty[MAXSLIDE], sl_nw[MAXSLIDE], sl_nr[MAXSLIDE];
static const int *sl_walls[MAXSLIDE];
static const int *sl_renorm[MAXSLIDE];
static int st_n, st_sect[MAXSTRETCH], st_ang[MAXSTRETCH], st_max[MAXSTRETCH], st_t0[MAXSTRETCH], st_t3[MAXSTRETCH], st_open[MAXSTRETCH];
static int st_mx[MAXSTRETCH], st_my[MAXSTRETCH], st_dirty[MAXSTRETCH], st_nr[MAXSTRETCH];
static int st_xa[MAXSTRETCH], st_ya[MAXSTRETCH], st_xb[MAXSTRETCH], st_yb[MAXSTRETCH];
static const int *st_walls[MAXSTRETCH];
static const int *st_renorm[MAXSTRETCH];
static int mv_busy;                     /* a slider or stretcher was started: mover_tic has work */
static void swing_operate(int s);

static void mover_setup(void)
{
    const int *d = (const int *)item(D_MOVER);
    int k, o, n, j, q, nw, w2;
    n = d[0];
    o = 1;
    sl_n = 0;
    for (k = 0; k < n; k++) {
        nw = d[o + 6];
        q = o + 7;
        for (j = 0; j < nw; j++)
            q += 4 + d[q + 3];
        if (sl_n < MAXSLIDE) {
            sl_sect[sl_n] = d[o];
            sl_hit[sl_n] = d[o + 1];
            sl_ang[sl_n] = d[o + 2];
            sl_max[sl_n] = d[o + 3];
            sl_px[sl_n] = d[o + 4];
            sl_py[sl_n] = d[o + 5];
            sl_nw[sl_n] = nw;
            sl_walls[sl_n] = d + o + 7;
            sl_nr[sl_n] = d[q];
            sl_renorm[sl_n] = d + q + 1;
            sl_t3[sl_n] = 0;
            sl_t4[sl_n] = 0;
            sl_open[sl_n] = 0;
            sl_dirty[sl_n] = 0;
            sl_n++;
        }
        o = q + 1 + d[q];
    }
    n = d[o];
    o++;
    st_n = 0;
    for (k = 0; k < n; k++) {
        q = o + 4;
        w2 = q + 2 + d[q + 1];          /* the second point's record */
        for (j = 0; j < d[o + 3]; j++)
            q += 2 + d[q + 1];
        if (st_n < MAXSTRETCH) {
            st_sect[st_n] = d[o];
            st_ang[st_n] = d[o + 1];
            st_max[st_n] = d[o + 2];
            st_walls[st_n] = d + o + 4;
            st_nr[st_n] = d[q];
            st_renorm[st_n] = d + q + 1;
            st_xa[st_n] = rd32(WAL(d[o + 4]) + W_X);
            st_ya[st_n] = rd32(WAL(d[o + 4]) + W_Y);
            st_xb[st_n] = rd32(WAL(d[w2]) + W_X);
            st_yb[st_n] = rd32(WAL(d[w2]) + W_Y);
            st_t0[st_n] = 0;
            st_t3[st_n] = 0;
            st_open[st_n] = 0;
            st_mx[st_n] = 0;
            st_my[st_n] = 0;
            st_dirty[st_n] = 0;
            st_n++;
        }
        o = q + 1 + d[q];
    }
    for (k = 0; k < ntrig; k++)
        trig_lock[k] = trig_kind[k] == 4;   /* ACTIVATORLOCKED: locked at the start */
    have_card = 0;
    mv_busy = 0;
#ifdef TEST_CARD                          /* a test build: Duke has the access card */
    have_card = 1;
#endif
}

/* the walls that share a point (dragpoint) to (x, y) */
static void drag_to(const int *r, int nd, int x, int y)
{
    int i;
    for (i = 0; i < nd; i++) {
        w32(WAL(r[i]), W_X, x);
        w32(WAL(r[i]), W_Y, y);
    }
}

static void slide_apply(int k)
{
    const int *d = sl_walls[k];
    int j, q = 0;
    for (j = 0; j < sl_nw[k]; j++) {
        int x = sl_px[k] + d[q + 1], y = sl_py[k] + d[q + 2];
        w32(WAL(d[q]), W_X, x);
        w32(WAL(d[q]), W_Y, y);
        drag_to(d + q + 4, d[q + 3], x, y);
        q += 4 + d[q + 3];
    }
    for (j = 0; j < sl_nr[k]; j++)
        wall_renorm(sl_renorm[k][j]);
}

static void stretch_apply(int k)
{
    const int *d = st_walls[k];
    int j, q = d[1] + 2;
    w32(WAL(d[0]), W_X, st_xa[k] + st_mx[k]);
    w32(WAL(d[0]), W_Y, st_ya[k] + st_my[k]);
    drag_to(d + 2, d[1], st_xa[k] + st_mx[k], st_ya[k] + st_my[k]);
    w32(WAL(d[q]), W_X, st_xb[k] + st_mx[k]);
    w32(WAL(d[q]), W_Y, st_yb[k] + st_my[k]);
    drag_to(d + q + 2, d[q + 1], st_xb[k] + st_mx[k], st_yb[k] + st_my[k]);
    for (j = 0; j < st_nr[k]; j++)
        wall_renorm(st_renorm[k][j]);
}

static void mover_commit(void)
{
    int k;
    for (k = 0; k < sl_n; k++)
        if (sl_dirty[k]) {
            slide_apply(k);
            sl_dirty[k] = 0;
        }
    for (k = 0; k < st_n; k++)
        if (st_dirty[k]) {
            stretch_apply(k);
            st_dirty[k] = 0;
        }
}

/* the sliding doors of sector s's SE 15 (and its hitag) */
static void slide_operate(int s)
{
    int k, j = -1;
    for (k = 0; k < sl_n; k++)
        if (sl_sect[k] == s && j < 0) j = k;
    if (j < 0) return;
    for (k = 0; k < sl_n; k++)
        if (sl_hit[k] == sl_hit[j]) {
            sl_open[k] = !sl_open[k];
            sl_ang[k] = (sl_ang[k] + 1024) & 2047;
            sl_t4[k] = sl_open[k] ? 1 : 2;
            mv_busy = 1;
        }
}

/* the stretching sector s (its first SE 20) */
static void stretch_operate(int s)
{
    int k, j = -1;
    for (k = 0; k < st_n; k++)
        if (st_sect[k] == s && j < 0) j = k;
    if (j < 0) return;
    st_open[j] = !st_open[j];
    st_t0[j] = st_open[j] ? 1 : 2;
    mv_busy = 1;
}

static void mover_tic(void)
{
    int k, xv, x, y, any = 0;
    if (!mv_busy) return;               /* (10 movers a tic in jcc68k's code: ~2% of the frames) */
    for (k = 0; k < sl_n; k++)
        if (sl_t4[k]) any = 1;
    for (k = 0; k < st_n; k++)
        if (st_t0[k]) any = 1;
    mv_busy = any;
    for (k = 0; k < sl_n; k++) {
        if (!sl_t4[k]) continue;
        if (sl_t4[k] == 1) {
            if (sl_t3[k] >= sl_max[k]) {
                sl_t4[k] = 0;
                continue;
            }
            sl_t3[k]++;
        } else {
            if (sl_t3[k] < 1) {
                sl_t4[k] = 0;
                continue;
            }
            sl_t3[k]--;
        }
        sl_px[k] += (16 * sintab[(sl_ang[k] + 512) & 2047]) >> 14;
        sl_py[k] += (16 * sintab[sl_ang[k] & 2047]) >> 14;
        sl_dirty[k] = 1;
    }
    for (k = 0; k < st_n; k++) {
        if (!st_t0[k]) continue;
        xv = st_t0[k] == 1 ? 8 : -8;
        x = (xv * sintab[(st_ang[k] + 512) & 2047]) >> 14;
        y = (xv * sintab[st_ang[k] & 2047]) >> 14;
        st_t3[k] += xv;
        if (st_t3[k] <= 0 || (st_t3[k] >> 6) >= st_max[k]) {
            st_t0[k] = 0;               /* (t3 keeps the step, as Duke's) */
            continue;
        }
        st_mx[k] += x;
        st_my[k] += y;
        st_dirty[k] = 1;
    }
}

/* a door sector does what its lotag says (operatesectors) */
static void operate_sector(int s)
{
    int lt = rd16(SEC(s) + S_LOTAG);
    if (lt == 20) ceiling_door(s);
    else if (lt == 23) swing_operate(s);
    else if (lt == 25) slide_operate(s);
    else if (lt == 27) stretch_operate(s);
    /* (card) its sound however it was worked (C, a switch, the access card):
     * the sliding doors' and the curtains' MUSICANDSFX is DOOR_OPERATE3 */
    if (lt == 25 || lt == 27) snd(SND_EDOOR, 200);
    else if (lt == 20) snd(SND_SLIDEDOOR, 180);
}

/* C: a door sector of this lotag in front of Duke; 1 if there was one
 * (a locked one does nothing) */
static int use_sector(int lotag)
{
    int s = door_ahead(lotag);
    if (s < 0) return 0;
    if (!sector_locked(s)) {
        operate_sector(s);               /* ((card) its sound there) */
    }
    return 1;
}

/* the sector that owns wall w (-1: none) */
static int wall_sector(int w)
{
    int s;
    for (s = 0; s < sb_n; s++) {
        const unsigned char *sa = SEC(s);
        int w0 = rd16(sa + S_WALLPTR);
        if (w >= w0 && w < w0 + rd16(sa + S_WALLNUM)) return s;
    }
    return -1;
}

static void sb_unbound(int w)
{
    int s = wall_sector(w);
    if (s < 0) return;
    sb_x0[s] = -0x7FFFFFFF;
    sb_y0[s] = -0x7FFFFFFF;
    sb_x1[s] = 0x7FFFFFFF;
    sb_y1[s] = 0x7FFFFFFF;
}

/* inside()'s boxes: after swing_setup (the door walls that move) */
static void inside_setup(void)
{
    int s, w, k, j, i, q, n = rd16(item(D_HEAD) + 16);
    if (n > SB_MAX) n = SB_MAX;
    for (s = 0; s < n; s++) {
        const unsigned char *sa = SEC(s);
        int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM);
        int x0 = 0x7FFFFFFF, x1 = -0x7FFFFFFF, y0 = 0x7FFFFFFF, y1 = -0x7FFFFFFF;
        for (w = w0; w < w0 + wn; w++) {
            int x = rd32(WAL(w) + W_X), y = rd32(WAL(w) + W_Y);
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        sb_x0[s] = x0;
        sb_x1[s] = x1;
        sb_y0[s] = y0;
        sb_y1[s] = y1;
    }
    sb_n = n;
    for (k = 0; k < sd_n; k++) {
        const int *d = sd_walls[k];
        q = 0;
        for (j = 0; j < sd_nw[k]; j++) {
            sb_unbound(d[q]);
            for (i = 0; i < d[q + 3]; i++)
                sb_unbound(d[q + 4 + i]);
            q += 4 + d[q + 3];
        }
    }
    for (k = 0; k < sl_n; k++)          /* the sliding doors' and curtains' walls too */
        for (j = 0; j < sl_nr[k]; j++)
            sb_unbound(sl_renorm[k][j]);
    for (k = 0; k < st_n; k++)
        for (j = 0; j < st_nr[k]; j++)
            sb_unbound(st_renorm[k][j]);
}

static void swing_commit(void)
{
    int k;
    for (k = 0; k < sd_n; k++)
        if (sd_dirty[k]) {
            swing_apply(k);
            sd_dirty[k] = 0;
        }
}

/* Build's clipinsidebox: does wall w cross the square of half-side r about (x, y) */
static int box_hits(int w, int x, int y, int r)
{
    const unsigned char *wa = WAL(w);
    const unsigned char *wb = WAL(rd16(wa + W_POINT2));
    int rr = r + r;
    int x1 = rd32(wa + W_X) + r - x, y1 = rd32(wa + W_Y) + r - y;
    int x2 = rd32(wb + W_X) + r - x, y2 = rd32(wb + W_Y) + r - y;
    if (x1 < 0 && x2 < 0) return 0;
    if (y1 < 0 && y2 < 0) return 0;
    if (x1 >= rr && x2 >= rr) return 0;
    if (y1 >= rr && y2 >= rr) return 0;
    x2 = x2 - x1;
    y2 = y2 - y1;
    if (x2 * (r - y1) >= y2 * (r - x1)) {
        if (x2 > 0) x2 = x2 * (0 - y1); else x2 = x2 * (rr - y1);
        if (y2 > 0) y2 = y2 * (rr - x1); else y2 = y2 * (0 - x1);
        return x2 < y2;
    }
    if (x2 > 0) x2 = x2 * (rr - y1); else x2 = x2 * (0 - y1);
    if (y2 > 0) y2 = y2 * (0 - x1); else y2 = y2 * (rr - x1);
    return x2 >= y2;
}

/* is Duke in door k's way (any of its walls within 144) */
static int swing_blocked(int k)
{
    const int *d = sd_walls[k];
    int j, q = 0, hit = 0, dx = px - sd_px[k], dy = py - sd_py[k];
    if (dx > 2048 || dx < -2048 || dy > 2048 || dy < -2048) return 0;
    for (j = 0; j < sd_nw[k]; j++) {
        if (box_hits(d[q], px, py, 144)) hit = 1;
        q += 4 + d[q + 3];
    }
    return hit;
}

/* the swinging doors of sector s's SE (sector.c case 23) */
static void swing_operate(int s)
{
    snd(SND_OPENDOOR, 200);             /* (audio) */
    int k, j = -1, l;
    for (k = 0; k < sd_n; k++)
        if (sd_sect[k] == s && !sd_go[k] && j < 0) j = k;
    if (j < 0) return;
    l = sd_open[j];
    for (k = 0; k < sd_n; k++)
        if (sd_open[k] == l && sd_hit[k] == sd_hit[j] && !sd_go[k]) {
            sd_open[k] = !l;
            sd_go[k] = 1;
            sd_dir[k] = 0 - sd_dir[k];
            sd_cnt[k] = 0;
        }
}

/* C: a swinging door Duke faces. 1 if there was one */
static int use_swing(void)
{
    int s = door_ahead(23);
    if (s < 0) return 0;
    swing_operate(s);
    return 1;
}

static void swing_tic(void)
{
    int k, step;
    for (k = 0; k < sd_n; k++) {
        if (sd_wait[k] > 0) {
            sd_wait[k]--;
            continue;
        }
        if (sd_go[k]) {
            step = SWING_STEP * sd_dir[k];      /* (hinge) with t[3], as actors.c: stall doors open outward (was against it) */
            if (swing_blocked(k)) {     /* back a step, wait */
                sd_wait[k] = 8;
                sd_ang[k] -= step;
                sd_go[k] -= step;
                sd_dirty[k] = 1;
                continue;
            }
            sd_ang[k] += step;
            sd_go[k] += step;
            sd_dirty[k] = 1;
            if (sd_go[k] <= -511 || sd_go[k] >= 512) {
                sd_go[k] = 0;
                sd_ang[k] &= ~255;
            }
        } else if (sd_close[k] && sd_open[k] && psect != sd_sect[k]) {   /* SE 10 */
            if (sd_cnt[k] > sd_close[k]) {
                swing_operate(sd_sect[k]);
                sd_cnt[k] = 0;
            } else
                sd_cnt[k]++;
        }
    }
    for (k = 0; k < ndoors; k++) {      /* SE 10 in a ceiling door */
        unsigned char *sa = SEC(doors[k]);
        if (!cd_delay[k] || sa[S_DSTATE] || doors[k] == psect || rd32(sa + S_DCZ) >= rd32(sa + S_DSHUT)) {
            cd_cnt[k] = 0;
            continue;
        }
        if (cd_cnt[k] > cd_delay[k]) {
            *(int *)(sa + S_DGOAL) = rd32(sa + S_DSHUT);
            sa[S_DSTATE] = 1;
            cd_cnt[k] = 0;
        } else
            cd_cnt[k]++;
    }
}

/* the first thing i (i0 <= i < n) whose kind is a bit in mask, else n: a
 * hand-written scan of th_kind (move.l / btst / dbne, ~30 cycles a thing;
 * jcc68k's loop + switch took ~15 times that). Globals: the asm uses them. */
unsigned nt_p, nt_left, nt_mask, nt_found;
#ifdef GCC68K
static int next_ticker(int i0, int n, unsigned mask)
{
    int i;
    for (i = i0; i < n; i++)
        if ((mask >> th_kind[i]) & 1) return i;
    return n;
}
#else
static int next_ticker(int i0, int n, unsigned mask)
{
    if (i0 >= n) return n;
    nt_p = (unsigned)&th_kind[i0];
    nt_left = (unsigned)(n - i0);
    nt_mask = mask;
    asm("	movea.l	nt_p,a0\n"
        "	move.l	nt_left,d0\n"
        "	subq.l	#1,d0\n"
        "	move.l	nt_mask,d1\n"
        "	move.l	d2,-(a7)\n"
        "1:\n"
        "	move.l	(a0)+,d2\n"
        "	btst	d2,d1\n"
        "	dbne	d0,1b\n"
        "	movem.l	(a7)+,d2\n"          /* (movem leaves the flags alone) */
        "	sne	d0\n"
        "	andi.l	#1,d0\n"
        "	move.l	d0,nt_found\n"
        "	move.l	a0,nt_p\n");
    if (!nt_found) return n;
    return (int)((nt_p - (unsigned)&th_kind[0]) >> 2) - 1;
}
#endif

/* where Duke was when the pickups were last checked: they don't move and
 * only his position decides them, so while he stands still there's nothing
 * new to check (pk_ok: reset by things_setup) */
static int pk_x, pk_y, pk_z, pk_ok;

/* (ai) Duke hurt: his armor takes 20-49 % (player.c), the view flashes red */
static int pain_t;                      /* (sfx) tics until Duke grunts again */
static void duke_hurt(int dmg)
{
    if (p_dead) return;
    if (p_armor > 0) {
        int a = dmg * (20 + rnd() % 30) / 100;
        dmg -= a;
        p_armor -= a;
        if (p_armor < 0) {
            dmg -= p_armor;
            p_armor = 0;
        }
    }
    p_health -= dmg;
    hurt_flash = 10;
    if (p_health <= 0) {
        p_health = 0;
        p_dead = 1;
        dead_t = 0;
        snd_duke(SND_DEAD, 256);        /* (sfx) DUKE_DEAD ((mix) Duke's voice) */
    } else if (!pain_t) {               /* (sfx) a grunt, not every hit */
        snd_duke(SND_PAIN + (rnd() & 3), 256);   /* (mix) Duke's voice, full */
        pain_t = 12;
    }
}

/* (ai) Duke again at the start, as a player respawns: 100 health, the pistol */
static void duke_respawn(void)
{
    int k;
    px = st_px;
    py = st_py;
    pang = st_pang;
    psect = st_psect;
    pz = plane_z(psect, 1, px, py) - PHEIGHT;
    pvz = 0;
    on_ground = 1;
    phor = VIEW_MID;
    p_health = 100;
    p_armor = 0;
    p_dead = 0;
    hurt_flash = 0;
    pistol_ammo = 48;
    pistol_clip = 0;
    shot_ammo = chain_ammo = bomb_ammo = rpg_ammo = 0;
    have_rpg = 0;
    have_w = (1 << W_KNEE) | (1 << W_PISTOL);
    wkb = 0;
    weapon = 0;
    set_weapon(W_PISTOL);
    knuck_t = 1;                        /* (knuckle) premap.c: a new life starts with the knuckles */
    crack_time = 777;
    for (k = 0; k < INV_N; k++) inv[k] = 0;
    inv_icon = 0;
    jet_on = holo_on = heat_on = 0;
}

/* (ai) can enemy i see Duke (d away)? Its eye to his, in 64-unit steps
 * through the sectors (a wall, floor or ceiling between: no) */
static int en_sees(int i, int d)
{
    unsigned char *p = TR(i);
    int ex = rd32(p + SP_X), ey = rd32(p + SP_Y), zt = rd32(p + SP_ZTOP);
    int ez = zt + ((rd32(p + SP_ZBOT) - zt) >> 2);
    int n = (d >> 6) + 1, k, sect = rd16(p + SP_SECT);
    int x = ex << 8, y = ey << 8, z = ez << 6;
    int sx = ((px - ex) << 8) / n, sy = ((py - ey) << 8) / n, sz = ((pz - ez) << 6) / n;
    for (k = 1; k < n; k++) {
        int X, Y, Z;
        x += sx;
        y += sy;
        z += sz;
        X = x >> 8;
        Y = y >> 8;
        Z = z >> 6;
        sect = find_sector(sect, X, Y);
        if (sect < 0 || Z < plane_z(sect, 0, X, Y) || Z > plane_z(sect, 1, X, Y)) return 0;
    }
    return 1;
}

static void en_pose(int i, int base)
{
    if (th_st[i] != base) {
        th_st[i] = base;
        th_shot[i] = -1;                /* enemy_view: the view again */
    }
}

/* (ai) a shot at Duke: the trooper's laser (FIRELASER 7), the pig cop's
 * shotgun; nearer hits more often, a crouching Duke less */
static void en_fire(int i, int d)
{
    int t = en_type[i], ch, v = 220 - (d >> 5);
    if (t != 2) v = v * 5 / 8;          /* (mix) the laser sample is loud: under Duke's voice ((duck) 5/8) */
    snd(t == 2 ? SND_SHOTGUN : SND_LASER, v < 50 ? 50 : v);   /* (sfx) PIG_ATTACK, PRED_ATTACK */
    ch = d < 1024 ? 180 : d < 2048 ? 130 : d < 4096 ? 90 : 50;
    if (crouch) ch -= 40;
    if ((rnd() & 255) >= ch) return;
    ch = t == 2 ? 8 + rnd() % 10 : 7;
    if (skill >= 3) ch += ch >> 1;      /* (skill) sector.c checkhitsprite: COME GET SOME and up, an enemy's hit x 1.5 */
    duke_hurt(ch);
}

/* (walk) a thing from one sector's list to another's */
static void th_relink(int i, int from, int to)
{
    int k = SEC_FIRST[from];
    if (k == i)
        SEC_FIRST[from] = TH_NEXT[i];
    else {
        while (k >= 0 && TH_NEXT[k] != i) k = TH_NEXT[k];
        if (k < 0) return;              /* not on that list: leave it */
        TH_NEXT[k] = TH_NEXT[i];
    }
    TH_NEXT[i] = SEC_FIRST[to];
    SEC_FIRST[to] = i;
}

/* (walk) a step (sx, sy) if the sector there takes it: its floor at most 24
 * up or 32 down, 48 of room, and a point 128 further on in a sector too (off
 * the walls); 1 if it moved */
static int en_step(int i, int sx, int sy)
{
    unsigned char *p = TR(i);
    int sect = rd16(p + SP_SECT), nx = rd32(p + SP_X) + sx, ny = rd32(p + SP_Y) + sy, ns, fz, cz, k;
    k = (sx < 0 ? -sx : sx) + (sy < 0 ? -sy : sy);
    if (k == 0) return 0;
    ns = find_sector(sect, nx, ny);
    if (ns < 0) return 0;
    fz = plane_z(ns, 1, nx, ny);
    cz = plane_z(ns, 0, nx, ny);
    if (fz < th_z[i] - (24 << 8) || fz > th_z[i] + (32 << 8) || fz - cz < (48 << 8)) return 0;
    if (find_sector(ns, nx + sx * 128 / k, ny + sy * 128 / k) < 0) return 0;
    if (ns != sect) {
        th_relink(i, sect, ns);
        w16(p, SP_SECT, ns);
    }
    w32(p, SP_X, nx);
    w32(p, SP_Y, ny);
    th_z[i] = fz;
    th_shot[i] = -1;                    /* enemy_view: set_pic again (the new z) */
    return 1;
}

/* (walk) seekplayer: a tic's walk (54 units: TROOPWALKVELS / PIGWALKVELS 72
 * through movesprite) towards Duke; blocked, a few tics' detour in a random
 * direction. The walking frames change every 4 tics. */
#define EN_SPEED 54
/* (fly) AITROOPJETPACK: a step (sx, sy) in the air; the sector there must
 * hold it (its feet above the floor, its head 8 under the ceiling), and a
 * point 128 further on be in a sector */
#define JT_H (60 << 8)                  /* about its height */
static int en_fly(int i, int sx, int sy)
{
    unsigned char *p = TR(i);
    int sect = rd16(p + SP_SECT), nx = rd32(p + SP_X) + sx, ny = rd32(p + SP_Y) + sy, ns, k;
    k = (sx < 0 ? -sx : sx) + (sy < 0 ? -sy : sy);
    if (k == 0) return 0;
    ns = find_sector(sect, nx, ny);
    if (ns < 0) return 0;
    if (th_z[i] > plane_z(ns, 1, nx, ny) || th_z[i] - JT_H < plane_z(ns, 0, nx, ny) + (8 << 8)) return 0;
    if (find_sector(ns, nx + sx * 128 / k, ny + sy * 128 / k) < 0) return 0;
    if (ns != sect) {
        th_relink(i, sect, ns);
        w16(p, SP_SECT, ns);
    }
    w32(p, SP_X, nx);
    w32(p, SP_Y, ny);
    th_shot[i] = -1;
    return 1;
}

/* (fly) up or down towards Duke's eye (its feet there), 2 a tic, kept
 * between its sector's floor and ceiling */
static void en_hover(int i)
{
    unsigned char *p = TR(i);
    int s = rd16(p + SP_SECT), x = rd32(p + SP_X), y = rd32(p + SP_Y), z = th_z[i];
    int fz = plane_z(s, 1, x, y), cz = plane_z(s, 0, x, y) + (8 << 8) + JT_H;
    if (z < pz - (2 << 8)) z += 2 << 8;
    else if (z > pz + (2 << 8)) z -= 2 << 8;
    if (z > fz) z = fz;
    if (z < cz) z = cz;
    if (z != th_z[i]) {
        th_z[i] = z;
        th_shot[i] = -1;
    }
}

static void en_walk(int i, int dx, int dy, int d)
{
    int t = en_type[i], sx, sy;
    if (t == 3) {                       /* (fly) TROOPJETPACKVELS 64 (x 3/4, as the walkers' 72 -> 54) */
        if (d < 1) d = 1;
        sx = dx * 48 / d;
        sy = dy * 48 / d;
        if (!en_fly(i, sx, sy) && !en_fly(i, sx, 0)) en_fly(i, 0, sy);
        return;
    }
    if (en_turn[i]) {
        en_turn[i]--;
        sx = (cos_(en_dir[i]) * EN_SPEED) >> 14;
        sy = (sin_(en_dir[i]) * EN_SPEED) >> 14;
        th_t[i] = (en_dir[i] + 128) & 0x700;
    } else {
        if (d < 1) d = 1;
        sx = dx * EN_SPEED / d;
        sy = dy * EN_SPEED / d;
    }
    if (!en_step(i, sx, sy) && !en_step(i, sx, 0) && !en_step(i, 0, sy)) {
        en_turn[i] = (unsigned char)(8 + (rnd() & 15));
        en_dir[i] = (short)(rnd() & 2047);
        return;
    }
    if (++en_anim[i] >= 4) {
        en_anim[i] = 0;
        en_frame[i] = (unsigned char)((en_frame[i] + 1) & 3);
    }
    if (t == 3) return;                 /* (fly) one picture */
    en_pose(i, en_frame[i] == 0 ? PIC_ENEMY + t * 5 : en_pics + 26 + (t == 2 ? 15 : 0) + (en_frame[i] - 1) * 5);
}

/* (toilet) GAME.CON LIZTROOPONTOILET: "ifcount 24 { sound FLUSH_TOILET operate
 * ai AITROOPSEEKPLAYER cactor LIZTROOP }": it flushes, opens the (stall) door
 * nearest it, and is a trooper */
/* (twake) the swinging door nearest the toilet trooper (its stall's): turned
 * (opening or open)? With none near, yes */
static int toilet_door_open(int i)
{
    unsigned char *p = TR(i);
    int k, best = -1, bd = 1400, x = rd32(p + SP_X), y = rd32(p + SP_Y);
    for (k = 0; k < sd_n; k++) {
        int dx = sd_px[k] - x, dy = sd_py[k] - y, dd;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        dd = dx + dy;
        if (dd < bd) {
            bd = dd;
            best = k;
        }
    }
    return best < 0 || sd_ang[best] != 0;
}

static void toilet_up(int i)
{
    unsigned char *p = TR(i);
    int k, best = -1, bd = 1400, x = rd32(p + SP_X), y = rd32(p + SP_Y);
    snd(SND_FLUSH, 220);
    en_type[i] = 0;
    en_st[i] = 1;
    en_cnt[i] = 0;
    th_shot[i] = -1;
    en_pose(i, PIC_ENEMY);
    for (k = 0; k < sd_n; k++) {
        int dx = sd_px[k] - x, dy = sd_py[k] - y, dd;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        dd = dx + dy;
        if (dd < bd && !sd_open[k]) {
            bd = dd;
            best = k;
        }
    }
    if (best >= 0) swing_operate(sd_sect[best]);
}

static void en_tic(int i)
{
    unsigned char *p = TR(i);
    int dx = px - rd32(p + SP_X), dy = py - rd32(p + SP_Y);
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, d = ax > ay ? ax + (ay >> 1) : ay + (ax >> 1);
    int t = en_type[i];
    if (t == 4) {                       /* (toilet) sitting: Duke's view reaches its sector (or a shot
                                         * wakes it), then 24 tics on it gets up */
        if (p_dead) return;
        if (en_st[i] == 0) {
            if (d < 6144 && toilet_door_open(i)) {   /* (twake) only once its stall door opens (or a shot); seen
                                                 * (as Duke's actors wake): the stall door shut, it waits */
                en_st[i] = 1;
                en_cnt[i] = 0;
            }
            return;
        }
        if (++en_cnt[i] >= 24) toilet_up(i);
        return;
    }
    if (p_dead) {                       /* Duke down: back to waiting */
        en_st[i] = 0;
        en_pose(i, EN_STAND(t));
        return;
    }
    en_cnt[i]++;
    if (t == 3 && en_st[i]) en_hover(i);   /* (fly) */
    switch (en_st[i]) {
    case 0:                             /* waiting: Duke's view reached its sector last frame, he is near, it sees him */
        if ((en_cnt[i] & 7) == 0 && d < 6144 && sec_seen[rd16(p + SP_SECT) & 511] == seen_frame && en_sees(i, d)) {
            en_st[i] = 1;
            en_say(i, 0);                   /* (sfx) PRED_RECOG / PIG_RECOG */
            en_cnt[i] = (short)-(rnd() & 15);
        }
        break;
    case 1:                             /* (walk) seeking: towards Duke (a crouching trooper stays down
                                         * until its first shot); now and then, or near him, it shoots */
        if (!en_turn[i]) th_t[i] = ang8(dx, dy);
        if (en_cnt[i] >= 12 && d < 6144 && (d < 1024 || (rnd() & 255) < 16) && en_sees(i, d)) {
            en_st[i] = 2;
            en_cnt[i] = 0;
            en_turn[i] = 0;
            th_t[i] = ang8(dx, dy);
            en_pose(i, t == 3 ? jt_pics : en_pics + t * 5);
        } else if (t != 1 && d > 768)
            en_walk(i, dx, dy, d);
        else {
            en_frame[i] = 0;
            en_pose(i, EN_STAND(t));
        }
        break;
    case 2:                             /* shooting: once (a trooper sometimes twice), then seeking again */
        th_t[i] = ang8(dx, dy);
        if (en_cnt[i] == 2) en_fire(i, d);
        if (t != 2 && en_cnt[i] == 8 && (rnd() & 1)) en_fire(i, d);
        if (en_cnt[i] >= 14) {
            if (t == 1) en_type[i] = 0;     /* the crouching trooper gets up */
            en_st[i] = 1;
            en_cnt[i] = (short)-(rnd() & 31);
            en_frame[i] = 0;
            en_pose(i, EN_STAND(en_type[i]));
        }
        break;
    }
}

/* (ai) hurt: woken; at 0 its dying frames (one view) begin */
/* (sfx) an enemy's sight (0), pain (1), death (2) sound: the pig cop's own, else the trooper's */
static void en_say_k(int i, int sound)   /* (suffer) any sound, at the enemy's distance */
{
    unsigned char *p = TR(i);
    int dx = px - rd32(p + SP_X), dy = py - rd32(p + SP_Y), d, v;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    d = dx > dy ? dx + (dy >> 1) : dy + (dx >> 1);
    v = 240 - (d >> 5);
    snd(sound, v < 70 ? 70 : v);
}

static void en_say(int i, int k)
{
    en_say_k(i, SND_RECOG + k + (en_type[i] == 2 ? 3 : 0));
}

static void en_hurt(int i, int dmg)
{
    unsigned char *p = TR(i);
    if (th_kind[i] != K_ENEMY) return;
    en_hp[i] -= dmg;
    if (en_st[i] == 0) {
        en_st[i] = 1;
        en_cnt[i] = 0;
    }
    if (en_hp[i] > 0) {
        if ((rnd() & 3) == 0) en_say(i, 1);   /* (sfx) PRED_PAIN / PIG_PAIN, now and then */
        return;
    }
    en_say(i, 2);                       /* (sfx) PRED_DYING / PIG_DYING */
    en_killed++;                        /* (nuke) */
    en_hp[i] = dmg >= 140 ? -1 : 0;     /* (skill) -1: blown up (RADIUSEXPLOSION's jibs: it never gets up) */
    if (en_type[i] <= 1 && dmg < 140 && (rnd() & 255) < SUF_ODDS) {   /* (suffer) GAME.CON checktroophit: ifrnd 32 iffloordistl 32 */
        en_say_k(i, SND_BEG);           /* LIZARD_BEG; BLOODPOOL left out */
        (*(volatile unsigned *)0x17F0CC)++;   /* for tests: troopers that went down suffering */
        th_kind[i] = K_ESUF;
        p[SP_CST] &= ~8;                /* bullets still hit it; Duke walks over it */
        en_cnt[i] = 0;
        en_frame[i] = 0;
        th_st[i] = sf_pics + 1;
        set_pic(i, th_st[i], th_z[i]);
        return;
    }
    th_kind[i] = K_EDIE;
    p[SP_CST] &= ~(1 | 8);              /* bullets pass, Duke walks over it */
    p[SP_FLAGS] &= ~2;
    en_cnt[i] = 0;
    if (en_type[i] == 3) {              /* (fly) it falls to the floor under it */
        th_z[i] = plane_z(rd16(p + SP_SECT), 1, rd32(p + SP_X), rd32(p + SP_Y));
        en_type[i] = 0;
    }
    th_st[i] = en_pics + (en_type[i] == 2 ? 20 : 15);
    set_pic(i, th_st[i], th_z[i]);
}

/* (suffer) GAME.CON: ATROOPSUFFERING (59-60, a frame each ~5 tics) for 14
 * frames, or until shot again (PRED_DYING); then ATROOPSUFFERDEAD (58) two
 * frames, then dead (54, the last dying frame). PLAYDEAD (a 1 in 4 fake that
 * gets up again) is left out */
static void en_suf_end(int i)
{
    th_kind[i] = K_EDIE;                /* en_die_tic shows 58 then steps to the last dying frame */
    TR(i)[SP_CST] &= ~(1 | 8);
    en_cnt[i] = -4;                     /* 58 a little longer */
    th_st[i] = en_pics + 18;            /* en_die_tic's next: + 19, dead */
    set_pic(i, sf_pics, th_z[i]);
}

static void en_suf_tic(int i)
{
    if (++en_cnt[i] < 5) return;
    en_cnt[i] = 0;
    th_st[i] = th_st[i] == sf_pics + 1 ? sf_pics + 2 : sf_pics + 1;
    set_pic(i, th_st[i], th_z[i]);
    if (++en_frame[i] >= 14) en_suf_end(i);
}

static void en_die_tic(int i)
{
    int last = en_pics + (en_type[i] == 2 ? 25 : 19);
    if (++en_cnt[i] < 4) return;
    en_cnt[i] = 0;
    th_st[i]++;
    set_pic(i, th_st[i], th_z[i]);
    if (th_st[i] >= last) {             /* dead ((skill) DAMN I'M GOOD: not blown up, it gets up again) */
        th_kind[i] = (skill == 4 && en_hp[i] == 0) ? K_EDEAD : K_STATIC;
        en_cnt[i] = 0;
    }
}

/* (skill) GAME.CON: ifrespawn ifcount RESPAWNACTORTIME (768 tics) { spawn
 * TRANSPORTERSTAR cstat 257 strength TROOPSTRENGTH ai AITROOPSEEKENEMY }:
 * a dead trooper or pig cop stands up at full strength, after Duke (the
 * transporter star left out: its pictures aren't in the cartridge) */
static void en_dead_tic(int i)
{
    unsigned char *p = TR(i);
    int t;
    if (++en_cnt[i] < 768) return;
    if (en_type[i] > 2) en_type[i] = 0;  /* (the toilet one stands as a trooper) */
    t = en_type[i];
    th_kind[i] = K_ENEMY;
    p[SP_CST] |= 1 | 8;
    en_hp[i] = t == 2 ? 100 : 30;
    en_st[i] = 1;                       /* after Duke at once */
    en_cnt[i] = 0;
    th_st[i] = EN_STAND(t);
    th_shot[i] = -1;
    set_pic(i, th_st[i], th_z[i]);
}

static void game_tic(void)
{
    int i, n = nth;
    inv_tic();                          /* (inv) */
    if (pain_t) pain_t--;               /* (sfx) */
    unsigned mask = (1u << K_CAR) | (1u << K_BOOM) | (1u << K_SEENINE) | (1u << K_ROCKET) | (1u << K_BOMB) | (1u << K_SHELL)
                  | (1u << K_ENEMY) | (1u << K_EDIE) | (1u << K_SPRAY) | (1u << K_ESUF)    /* (ai) (spray) (suffer) */
                  | (1u << K_EDEAD);                                           /* (skill) */
    if (!pk_ok || px != pk_x || py != pk_y || pz != pk_z) {
        mask |= 1u << K_PICKUP;
        pk_x = px;
        pk_y = py;
        pk_z = pz;
        pk_ok = 1;
    }
    {   /* (sect) the map's things that may tick */
        int k;
        for (k = 0; k < ntk; k++) {
            i = tk[k];
            if (!((mask >> th_kind[i]) & 1)) continue;
            switch (th_kind[i]) {
            case K_CAR: car_tic(i); break;
            case K_BOOM: boom_tic(i); break;
            case K_SEENINE: seenine_tic(i); break;
            case K_ROCKET: rocket_tic(i); break;
            case K_PICKUP: pickup_tic(i); break;
            case K_ENEMY: en_tic(i); break;         /* (ai) */
            case K_EDIE: en_die_tic(i); break;
            case K_EDEAD: en_dead_tic(i); break;   /* (skill) */
            case K_ESUF: en_suf_tic(i); break;     /* (suffer) */
            case K_BOMB: bomb_tic(i); break;
            case K_SHELL: shell_tic(i); break;
            }
        }
    }
    for (i = next_ticker(n_map, n, mask); i < n; i = next_ticker(i + 1, n, mask)) {
        switch (th_kind[i]) {
        case K_CAR: car_tic(i); break;
        case K_BOOM: boom_tic(i); break;
        case K_SEENINE: seenine_tic(i); break;
        case K_ROCKET: rocket_tic(i); break;
        case K_PICKUP: pickup_tic(i); break;
        case K_BOMB: bomb_tic(i); break;
        case K_SHELL: shell_tic(i); break;
        case K_SPRAY: spray_tic(i); break;   /* (spray) */
        }
    }
    lifts_tic();
    amb_tic();                          /* (amb) */
    plat_tic();                         /* (elev) */
    lights_tic();
    swing_tic();
    fan_tic();
    anim_tic();                         /* (anim) */
    nuke_tic();                         /* (nuke) */
    weapon_tic();
    card_tic();                         /* (card) */
    knuck_tic();                        /* (knuckle) */
    mover_tic();
    touch_tic();
    se13_tic();
    if (quake) quake--;
}

static void things_setup(void)
{
    const unsigned char *src = item(D_SPRITES) + 4;
    int n = *(const int *)item(D_SPRITES), i;
    if (n > MAXTH - 24) n = MAXTH - 24;   /* room for explosions and rockets */
    copy_longs((unsigned)th_rec, src, (unsigned)(n * SPR_SIZE));
    for (i = 0; i < MAXTH; i++) th_lot[i] = th_shot[i] = 0;   /* (nuke) as the statics they were */
    nb_pics = (int)rd32(item(D_PICS)) - NB_N;   /* (nuke) */
    an_pics = nb_pics - AN_N;           /* (anim) */
    nuke_th = -1;
    nan = 0;
    sf_pics = an_pics - SF_N;           /* (suffer) */
    gl_pics = sf_pics - GL_N;           /* (glass) */
    sp_pics = gl_pics - SPR_N;          /* (spray) */
    jt_pics = sp_pics - JT_N;           /* (fly) */
    br_pics = jt_pics - BR_N;           /* (break) */
    for (i = 0; i < n; i++) {
        int pic = rd16(TR(i) + SP_PIC);
        int cst = TR(i)[SP_CST];
        th_kind[i] = pic == DUKECAR_PIC ? K_CAR : pic == SEENINE_PIC ? K_SEENINE : pic == FAN_PIC ? K_FAN
                   : (cst & 16) ? K_PICKUP : (cst & 32) ? K_CRACK : K_STATIC;
        if (rd16(TR(i) + SP_LOTAG) == DOOR_PANEL) th_kind[i] = K_DOOR;
        if (th_kind[i] == K_FAN) th_z[i] = rd32(TR(i) + SP_ADDR);   /* (fan) its frame 0 */
        if (pic == 2271 || pic == 2311) anim_add(i, 1);   /* (anim) FIRE, FIRE2 */
        else if (pic == 142) {          /* (nuke) NUKEBUTTON */
            nuke_th = i;
            nb_z = rd32(TR(i) + SP_ZBOT);
        }
        else if (pic == 100) anim_add(i, 0);   /* (anim) ATOMICHEALTH */
        if (pic == 571 || pic == 569 || pic == 981 || pic == 595) th_kind[i] = K_BREAK;   /* (grate) GRATE1 too: the bathroom's vent */   /* (break) STALL, TOILET, HYDRENT */
        th_st[i] = 0;
        th_t[i] = 0;
        th_shot[i] = 0;
        th_lot[i] = rd16(TR(i) + SP_LOTAG);
        {   /* (enemy) the record is its first view as assets.py made it (frame 1
             * draws it so, as ref.c does); its z from the record back */
            int b = (pic == 1680 || pic == 1682 || pic == 1741) ? 0 : pic == 1744 ? 5 : (pic == 2000 || pic == 2001) ? 10
                  : pic == 1725 ? 15 : -1;    /* (fly) 15: the jetpack trooper */
            if (b >= 0) {
                unsigned char *p = TR(i);
                const unsigned char *e = pic_entry(EN_STAND(b / 5));
                int yrep = rd16(p + SP_YREP), h = rd16(e + 8), yoff = rd8s(e + 11);
                int z = rd32(p + SP_ZBOT) + yoff * yrep * 4;
                if (p[SP_CST] & 2) z -= h * yrep * 2;
                th_kind[i] = K_ENEMY;
                th_st[i] = EN_STAND(b / 5);
                th_t[i] = rd16(p + SP_LOTAG) & 2047;
                th_z[i] = z;
                th_shot[i] = -1;
                en_type[i] = (unsigned char)(b / 5);        /* (ai) */
                if (pic == 1741) {          /* (toilet) on the toilet (type 4): its own picture, standing on the floor later */
                    en_type[i] = 4;
                    th_z[i] = plane_z(rd16(p + SP_SECT), 1, rd32(p + SP_X), rd32(p + SP_Y));
                }
                en_hp[i] = b == 10 ? 100 : 30;              /* PIGCOPSTRENGTH, TROOPSTRENGTH */
                en_st[i] = 0;
                en_cnt[i] = (short)(i & 7);
                if ((rd16(p + SP_LOTAG) >> 12) > skill) {   /* (skill) not at this skill (game.c: lotag > player_skill) */
                    th_kind[i] = K_NONE;
                    p[SP_CST] = 4;          /* hidden: not drawn, not hit, not counted */
                }
            }
        }
    }
    nth = n;
    pk_ok = 0;                          /* game_tic: check the pickups at once */
    nblk = 0;                           /* (fix68) */
    nfan = 0;
    for (i = 0; i < n; i++) {
        unsigned char *p = TR(i);
        if ((p[SP_CST] & 8) && (p[SP_FLAGS] & 1) && nblk < MAXBLK) blk[nblk++] = i;
        if (th_kind[i] == K_FAN && nfan < 4) fans[nfan++] = i;
    }
    n_map = n;                          /* (sect) */
    nmov = 0;
    ntk = 0;
    for (i = 0; i < 512; i++) SEC_FIRST[i] = -1;
    for (i = 0; i < 512; i++) sec_seen[i] = 0xFFFFFFFFu;   /* (nuke) DRAM now: no frame yet */
    for (i = n - 1; i >= 0; i--) {
        int k = th_kind[i];
        unsigned s = (unsigned)rd16(TR(i) + SP_SECT);
        if (k == K_CAR || k == K_DOOR || s >= 512) {
            if (nmov < MAXMOV) mov[nmov++] = i;
        } else {
            TH_NEXT[i] = SEC_FIRST[s];
            SEC_FIRST[s] = i;
        }
        if ((k == K_CAR || k == K_SEENINE || k == K_PICKUP || k == K_CRACK || k == K_FAN || k == K_ENEMY) && ntk < MAXTK)
            tk[ntk++] = i;
    }
    en_pics = br_pics - EN_N;           /* (ai) */
    en_total = en_killed = sec_total = sec_found = 0;   /* (nuke) */
    for (i = 0; i < n; i++)
        if (th_kind[i] == K_ENEMY || rd16(TR(i) + SP_PIC) == 1741) en_total++;   /* (LIZTROOPONTOILET too) */
    {
        int s, ns = rd16(item(D_HEAD) + 16);
        for (s = 0; s < ns; s++) if (rd16(SEC(s) + S_LOTAG) == 32767) sec_total++;
    }
    lvl_t0 = K_FIELDS;
    se13_setup();
    trig_setup();
}

/* the things on show into SPRITES for the GPU (it's idle): the first frame
 * the first MAXSPR (as ref.c), then those in sectors the last frame visited
 * (V's queue, VQUEUE / VNV, as S reads it) or near Duke -- the GPU takes
 * MAXSPR */
#define MAXSECT 512
/* (enemy) the direction (dx, dy) in Build angle units, to the nearest 256 */
static int ang8(int dx, int dy)
{
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax > 32767 || ay > 32767) {
        ax >>= 4;
        ay >>= 4;
    }
    if (ay * 256 < ax * 106) return dx >= 0 ? 0 : 1024;        /* tan 22.5 = 0.414 */
    if (ax * 256 < ay * 106) return dy >= 0 ? 512 : 1536;
    if (dx >= 0) return dy >= 0 ? 256 : 1792;
    return dy >= 0 ? 768 : 1280;
}

/* (enemy) the view an enemy shows Duke (game.c animatesprites: 5 views, the
 * other 3 mirrored) */
static void enemy_view(int i)
{
    unsigned char *p = TR(i);
    if (en_type[i] == 4) return;        /* (toilet) sitting: the map's own picture */
    int a = ang8(rd32(p + SP_X) - px, rd32(p + SP_Y) - py);
    int k = (((th_t[i] + 3072 + 128 - a) & 2047) >> 8) & 7, flip = 0;
    if (k > 4) {
        k = 8 - k;
        flip = 1;
    }
    if (k + flip * 8 == th_shot[i]) return;
    th_shot[i] = k + flip * 8;
    if (flip) p[SP_FLAGS] |= 2;
    else p[SP_FLAGS] &= ~2;
    set_pic(i, th_st[i] + k, th_z[i]);
}

/* (sect) a thing into the GPU's list if it shows (seen sector or near Duke) */
static unsigned spr_one(int i, unsigned frame, unsigned dst)
{
    unsigned char *p;
    int dx, dy;
    unsigned sect;
    if (th_kind[i] == K_NONE || (TR(i)[SP_CST] & 4)) return dst;
    p = TR(i);
    dx = rd32(p + SP_X) - px;
    dy = rd32(p + SP_Y) - py;
    sect = (unsigned)rd16(p + SP_SECT);
    if ((sect >= MAXSECT || sec_seen[sect] != frame) && (dx > 3072 || dx < -3072 || dy > 3072 || dy < -3072)) return dst;
    if (th_kind[i] == K_ENEMY) enemy_view(i);
    copy_longs(dst, p, SPR_SIZE);
    nspr++;
    return dst + SPR_SIZE;
}

/* (sect) a sector's map things, once a frame (spr_done) */
#define spr_done ((unsigned *)0x08E000)   /* (mmain) MAXSECT longs in DRAM ((skycache) $08E000-$08E7FF, after the
                                           pistol's reload frames at $080000-$08D2C8): the program image was full */
static unsigned spr_sector(unsigned s, unsigned frame, unsigned dst, int seen)
{
    int i;
    if (s >= MAXSECT || spr_done[s] == frame) return dst;
    spr_done[s] = frame;
    for (i = SEC_FIRST[s]; i >= 0 && nspr < MAXSPR; i = TH_NEXT[i]) {
        unsigned char *p;
        if (th_kind[i] == K_NONE || (TR(i)[SP_CST] & 4)) continue;
        p = TR(i);
        if (!seen) {                    /* (a neighbour V didn't reach: near Duke only) */
            int dx = rd32(p + SP_X) - px, dy = rd32(p + SP_Y) - py;
            if (dx > 3072 || dx < -3072 || dy > 3072 || dy < -3072) continue;
        }
        if (th_kind[i] == K_ENEMY) enemy_view(i);
        copy_longs(dst, p, SPR_SIZE);
        dst += SPR_SIZE;
        nspr++;
    }
    return dst;
}

static void things_to_gpu(unsigned frame, unsigned dst)
{
    int i, nv = *(volatile int *)VNV;
    volatile unsigned *q = (volatile unsigned *)VQUEUE;
    seen_frame = frame;                 /* (ai) */
    if (nv > MAXVISITS) nv = MAXVISITS;
    for (i = 0; i < nv; i++) {
        unsigned s = q[i * 2];
        if (s < MAXSECT) sec_seen[s] = frame;
    }
    nspr = 0;
    if (frame) {                        /* (sect) the visited sectors' things, Duke's and his neighbours', */
        int k, w, w0, wn;               /* the movers, the spawned ones */
        for (k = 0; k < nv && nspr < MAXSPR; k++)
            dst = spr_sector(q[k * 2], frame, dst, 1);
        w0 = rd16(SEC(psect) + S_WALLPTR);
        wn = rd16(SEC(psect) + S_WALLNUM);
        dst = spr_sector((unsigned)psect, frame, dst, 0);
        for (w = w0; w < w0 + wn; w++) {
            int ns = (short)rd16(WAL(w) + W_NEXTSECT);
            if (ns >= 0) dst = spr_sector((unsigned)ns, frame, dst, 0);
        }
        for (k = 0; k < nmov && nspr < MAXSPR; k++)
            dst = spr_one(mov[k], frame, dst);
        for (i = n_map; i < nth && nspr < MAXSPR; i++)
            dst = spr_one(i, frame, dst);
        return;
    }
    for (i = 0; i < nth && nspr < MAXSPR; i++) {
        if (th_kind[i] == K_NONE || (TR(i)[SP_CST] & 4)) continue;
        if (frame) {
            unsigned char *p = TR(i);
            int dx = rd32(p + SP_X) - px, dy = rd32(p + SP_Y) - py;
            unsigned sect = (unsigned)rd16(p + SP_SECT);
            if ((sect >= MAXSECT || sec_seen[sect] != frame) && (dx > 3072 || dx < -3072 || dy > 3072 || dy < -3072)) continue;
        }
        if (frame && th_kind[i] == K_ENEMY) enemy_view(i);   /* (enemy) */
        copy_longs(dst, TR(i), SPR_SIZE);
        dst += SPR_SIZE;
        nspr++;
    }
}

/* the pistol's bullet: along the view from the eye (the crosshair, row 100),
 * through the sectors in 64-unit steps until a wall, floor or ceiling; the
 * nearest thing bullets hit, nearer than that, within its width and height */
/* (break) a shot from (ox, oy) to (x, y) crossing from sector s into ns
 * through a GLASS wall (masked, overpicnum 503): checkhitwall breaks it
 * (cstat 0 both sides: no longer solid; we never drew it); 1 if it did */
/* (glass) sector.c lotsofglass: GLASSPIECES flying from the pane (here the
 * casing's flight, K_SHELL: they drift, fall, are gone after 30 tics) */
static void spawn_glass(int x, int y, int sect, int z)
{
    int i = new_thing(), a = rnd() & 2047, v = 4 + (rnd() & 7);
    unsigned char *p;
    if (i < 0) return;
    p = TR(i);
    w32(p, SP_X, x);
    w32(p, SP_Y, y);
    p[SP_FLAGS] = 0;
    p[SP_XREP] = 36;
    w16(p, SP_YREP, 36);
    p[SP_CST] = 2;
    w16(p, SP_SECT, sect);
    w16(p, SP_AXX, 0);
    w16(p, SP_AXY, 0);
    w16(p, SP_PIC, 1031);
    th_kind[i] = K_SHELL;
    th_t[i] = 0;
    th_st[i] = gl_pics + rnd() % 3;
    th_z[i] = z;
    th_vz[i] = -(rnd() & 1023);
    th_vx[i] = (v * cos_(a)) >> 14;
    th_vy[i] = (v * sin_(a)) >> 14;
    th_lot[i] = 30;
    set_pic(i, th_st[i], th_z[i]);
}

static int glass_hit(int s, int ns, int ox, int oy, int x, int y)
{
    const unsigned char *sa = SEC(s);
    int w0 = rd16(sa + S_WALLPTR), wn = rd16(sa + S_WALLNUM), w, nw;
    for (w = w0; w < w0 + wn; w++) {
        unsigned char *wa = WAL(w);
        if ((short)rd16(wa + W_NEXTSECT) != ns || !(rd16(wa + W_CSTAT) & 16) || rd16(wa + W_OVERPIC) != 503) continue;
        if ((wall_dist(w, ox, oy) > 0) == (wall_dist(w, x, y) > 0)) continue;
        w16(wa, W_CSTAT, 0);
        nw = (short)rd16(wa + W_NEXTWALL);
        if (nw >= 0) w16(WAL(nw), W_CSTAT, 0);
        snd(SND_GLASS, 240);
        {                               /* (glass) the pane's sprite goes, its pieces fly */
            const unsigned char *a2 = WAL(rd16(wa + W_POINT2));
            int wx = rd32(wa + W_X), wy = rd32(wa + W_Y), ex = rd32(a2 + W_X), ey = rd32(a2 + W_Y);
            int mx = (wx + ex) >> 1, my = (wy + ey) >> 1, i, k;
            for (i = 0; i < n_map; i++) {
                unsigned char *p = TR(i);
                int dx = rd32(p + SP_X) - mx, dy = rd32(p + SP_Y) - my;
                if (th_kind[i] != K_NONE && rd16(p + SP_PIC) == 503 && dx < 16 && dx > -16 && dy < 16 && dy > -16)
                    th_kind[i] = K_NONE;
            }
            for (k = 0; k < 8; k++) {
                int f = rnd() & 255;
                spawn_glass(wx + (((ex - wx) * f) >> 8), wy + (((ey - wy) * f) >> 8), s, pz - (16 << 8) + ((rnd() & 31) << 8));
            }
        }
        return 1;
    }
    return 0;
}

static void shoot_ray(int ang, int maxd)
{
    int c = cos_(ang), s = sin_(ang), sect = psect, d, stop = maxd, i, best = -1, ox = px, oy = py, os;
    int zstep = ((VIEW_MID - phor) * 16 * 64) / FY, z = pz;
    /* (ai) USER.CON's strengths: the kick 10, pistol 6 + 0-4, shotgun pellet 10, chaingun 9 */
    shot_dmg = maxd == 1024 ? 10 : cur_w == W_PISTOL ? 6 + rnd() % 5 : cur_w == W_SHOTGUN ? 10 : 9;
    for (d = 64; d <= maxd; d += 64) {
        int x = px + ((d * c) >> 14), y = py + ((d * s) >> 14);
        z += zstep;
        os = sect;
        sect = find_sector(sect, x, y);
        if (sect < 0 || z < plane_z(sect, 0, x, y) || z > plane_z(sect, 1, x, y)) {
            stop = d;
            break;
        }
        if (sect != os && glass_hit(os, sect, ox, oy, x, y)) {   /* (break) */
            stop = d;
            break;
        }
        ox = x;
        oy = y;
    }
    for (i = 0; i < nth; i++) {
        unsigned char *p = TR(i);
        int dx, dy, along, lat, r, zr;
        if (th_kind[i] == K_NONE || (!(p[SP_CST] & 1) && th_kind[i] != K_BREAK)) continue;   /* (break) a urinal, hydrant: not hitscan in the map */
        dx = rd32(p + SP_X) - px;
        dy = rd32(p + SP_Y) - py;
        if (dx > 8192 || dx < -8192 || dy > 8192 || dy < -8192) continue;
        along = (dx * c + dy * s) >> 14;
        if (along <= 0 || along >= stop) continue;
        lat = (dy * c - dx * s) >> 14;
        r = rd16(p + SP_WIDTH) >> 1;
        if (r < 64) r = 64;
        if (lat > r || lat < -r) continue;
        zr = pz + (along * (VIEW_MID - phor) * 16) / FY;
        if (zr < rd32(p + SP_ZTOP) - (th_kind[i] == K_BREAK ? 48 << 8 : 0) || zr > rd32(p + SP_ZBOT)) continue;   /* (break) a low urinal, toilet, hydrant: hit from up to 48 over it (Duke's aim) */
        stop = along;
        best = i;
    }
    if (best >= 0) hit_thing(best);
}

/* things that block Duke (the fan, a wall sprite): keep (x, y) RADIUS off
 * its line, on the side (ox, oy) was */
static void thing_block(int ox, int oy, int *xp, int *yp)
{
    int k;
    for (k = 0; k < nblk; k++) {
        int i = blk[k];
        unsigned char *p = TR(i);
        int sx, sy, ax, ay, dx, dy, t, d, od, left, width, push;
        if (th_kind[i] == K_NONE || !(p[SP_CST] & 8) || !(p[SP_FLAGS] & 1)) continue;
        sx = rd32(p + SP_X);
        sy = rd32(p + SP_Y);
        dx = *xp - sx;
        dy = *yp - sy;
        if (dx > 2048 || dx < -2048 || dy > 2048 || dy < -2048) continue;
        ax = (short)rd16(p + SP_AXX);
        ay = (short)rd16(p + SP_AXY);
        left = (short)rd16(p + SP_LEFT);
        width = (short)rd16(p + SP_WIDTH);
        t = (dx * ax + dy * ay) >> 14;
        if (t < left - RADIUS || t > left + width + RADIUS) continue;
        d = (dy * ax - dx * ay) >> 14;   /* along the normal (-ay, ax) */
        if (d >= RADIUS || d <= -RADIUS) continue;
        od = ((oy - sy) * ax - (ox - sx) * ay) >> 14;
        push = (od >= 0 ? RADIUS : -RADIUS) - d;
        *xp += (push * -ay) >> 14;
        *yp += (push * ax) >> 14;
    }
}

/* the transporters (SE 7): Duke falling past one (within 6144 of its z, or
 * through that band this step, from oz) comes out at its partner */
static void transport(int oz)
{
    const unsigned char *e = item(D_TELE);
    int n = rd32(e), k;
    for (k = 0; k < n; k++) {
        const unsigned char *r = e + 4 + k * 32;
        int tz = rd32(r + 12);
        if (rd16(r) != psect || on_ground) continue;
        if ((pz - tz >= 6144 || tz - pz >= 6144) && !(oz < tz && pz >= tz)) continue;
        px += rd32(r + 20) - rd32(r + 4);
        py += rd32(r + 24) - rd32(r + 8);
        pz = rd32(r + 28) + 6144;
        psect = rd16(r + 16);
        return;
    }
}

static unsigned last_pad;
static unsigned pad_latch;              /* buttons seen down while waiting for the GPU */
static unsigned pad_raw;                /* the pad as last read (play or the wait loop) */
static unsigned pad_edge;               /* buttons pressed (up -> down) since the last play() */
static int a_presses;                   /* A presses not yet fired (at most 2 kept) */

/* read the pad, noting presses: a release and a new press between two
 * frames (a frame is ~10 fields) still counts as a press (it was lost
 * before: "the fire button doesn't work most of the time" on hardware) */
#define PAD_POLL() do { unsigned r_ = read_pad(); pad_edge |= r_ & ~pad_raw; \
                        if ((r_ & ~pad_raw & PAD_B) && a_presses < 2) a_presses++; \
                        pad_latch |= r_; pad_raw = r_; } while (0)

static void play(int dt)
{
    unsigned pad, press;
    PAD_POLL();
    pad = pad_raw | pad_latch;
    press = (pad & ~last_pad) | pad_edge;
    pad_latch = 0;
    pad_edge = 0;
    int fwd = 0, side = 0, nx, ny, fz, cz, oz, eyeh, sp;
    last_pad = pad;
    if (dt > 4) dt = 4;

    /* (ctrl) Budfolk's layout: the d-pad walks and turns; with C held it
     * strafes (left / right) and looks (up / down); keypad 4 / 6 strafe too */
    if (press & PAD_PAUSE) paused ^= 1;
    if (paused) return;
    if (p_dead) {                       /* (ai) dead: the view sinks to the floor; A or B after 2 s: the start again */
        int f = plane_z(psect, 1, px, py) - (8 << 8);
        dead_t += dt;
        if (pz < f) {
            pz += 96 * dt;
            if (pz > f) pz = f;
        }
        if (dead_t > 120 && (press & (PAD_A | PAD_B))) duke_respawn();
        return;
    }
    if (press & PAD_OPTION) run_on ^= 1;
    sp = run_on ? WALK : WALK / 2;
    if (crouch) sp >>= 1;
    if (pad & PAD_HASH) {
        /* (bright) # + up / down: brightness, not walking */
    } else if (pad & PAD_C) {
        if (pad & PAD_LEFT) side = -STRAFE;
        if (pad & PAD_RIGHT) side = STRAFE;
        if (pad & PAD_UP) phor -= 2 * dt;
        if (pad & PAD_DOWN) phor += 2 * dt;
    } else {
        if (pad & PAD_LEFT) pang -= TURN * dt;
        if (pad & PAD_RIGHT) pang += TURN * dt;
        if (pad & PAD_UP) fwd = sp;
        if (pad & PAD_DOWN) fwd = -sp;
    }
    pang &= 2047;
    if (pad & PAD_K4) side = -STRAFE;
    if (pad & PAD_K6) side = STRAFE;
    if (crouch) side /= 2;
    if (phor < VIEW_MID - 70) phor = VIEW_MID - 70;
    if (phor > VIEW_MID + 70) phor = VIEW_MID + 70;

    if (inv[2] > 0 && inv[2] < 400 && !jet_on) {   /* (inv) steroids: twice the speed */
        fwd *= 2;
        side *= 2;
    }
    if (fwd || side) {
        int c = cos_(pang), s = sin_(pang);
        int dx = ((short)(fwd * dt) * (short)c - (short)(side * dt) * (short)s) >> 14;
        int dy = ((short)(fwd * dt) * (short)s + (short)(side * dt) * (short)c) >> 14;
        /* in pieces of at most 64 units: a step longer than RADIUS could
         * cross a thin sector and the wall behind it at once (the projector
         * booth's window ledge is 160 deep) and leave Duke outside his
         * sector -- the view is garbage from there */
        int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        int n = ((ax > ay ? ax : ay) + 63) >> 6, i, sx = 0, sy = 0;
        for (i = 1; i <= n; i++) {
            int tx = dx * i / n, ty = dy * i / n, ox = px, oy = py, os = psect;
            nx = px + tx - sx;
            ny = py + ty - sy;
            sx = tx;
            sy = ty;
            clip_move(px, py, &nx, &ny);
            thing_block(px, py, &nx, &ny);
            px = nx;
            py = ny;
            update_sector();
            if (!inside(psect, px, py)) {      /* lost: stay put */
                px = ox;
                py = oy;
                psect = os;
                break;
            }
        }
        /* (unsway) the gentle bob again (the user: Duke's sway made the pistol jerk) */
        bob_x = (sin_((int)K_FIELDS * 24) * 4) >> 14;
        bob_y = (sin_((int)K_FIELDS * 48) * 3) >> 14;
        if (bob_y < 0) bob_y = -bob_y;
    }

    /* up and down: gravity, steps, jumping */
    oz = pz;
    fz = plane_z(psect, 1, px, py);
    cz = plane_z(psect, 0, px, py);
    fspr_z(psect, px, py, pz, &fz, &cz);   /* (bridge) */
    /* (ctrl) * crouches (and Duke stays down under a low ceiling) */
    crouch = !jet_on && ((pad & PAD_STAR) || (on_ground && fz - cz < PHEIGHT + HEADROOM));
    eyeh = crouch ? CROUCH_H : PHEIGHT;
    if (jet_on) {
        /* (inv) the jetpack (player.c): A up, * down, 2048 a tic (880 a
         * field); it holds Duke 32 above the floor and 18 under the ceiling */
        on_ground = 0;
        pvz = 0;
        fall_f = 0;                     /* (fall) the jetpack holds him */
        if (pad & PAD_A) pz -= 880 * dt;
        if (pad & PAD_STAR) pz += 880 * dt;
        if (pz > fz - (32 << 8)) pz += ((fz - (32 << 8)) - pz) >> 1;
        if (pz < cz + (18 << 8)) pz = cz + (18 << 8);
    } else {
    if (on_ground && (press & PAD_A)) {
        pvz = -JUMP_V;                  /* (snd) no grunt: Duke jumps silently (GAME.CON's DUKE_GRUNT is a hurt) */
        on_ground = 0;
    }
    if (!on_ground) {
        /* exact for a constant pull: v dt + g dt^2 / 2 (a 4-field step of
         * v += g dt; z += v dt took a fifth off the jump) */
        pz += pvz * dt + ((GRAVITY * dt * dt) >> 1);
        pvz += GRAVITY * dt;
        if (pvz > FALL_MAX) pvz = FALL_MAX;
        if (pvz > FALL_FAST) {          /* (fall) */
            fall_f += dt;
            if (!fall_scream && fall_f * 26 >= 38 * fall_hz) {
                fall_scream = 1;
                snd_duke(SND_SCREAM, 256);
            }
        }
    }
    if (pz + eyeh >= fz) {                  /* landed, or walked onto something */
        if (!on_ground && pvz > 2048) snd(SND_LAND, 200);   /* (audio) a fall */
        if (!on_ground && fall_f) {     /* (fall) the landing */
            int tics = fall_f * 26 / fall_hz;
            if (rd16(SEC(psect) + S_LOTAG) != 1) {
                if (tics > 62) duke_hurt(p_health + p_armor + 999);
                else if (tics > 9) {
                    int a = p_armor;
                    p_armor = 0;        /* player.c takes it from extra: armor doesn't help */
                    pain_t = 12;        /* its own grunt below, not duke_hurt's */
                    duke_hurt(tics - (rnd() & 3));
                    p_armor = a;
                    if (!p_dead) snd_duke(SND_LANDHURT, 256);
                }
            }
        }
        fall_f = 0;
        fall_scream = 0;
        if (on_ground && pz + eyeh > fz) {
            pz -= (pz + eyeh - fz + 1) >> 1;        /* step up smoothly */
            if (pz + eyeh - fz < 256) pz = fz - eyeh;
        } else
            pz = fz - eyeh;
        pvz = 0;
        on_ground = 1;
    } else if (on_ground && pz + eyeh < fz - 256) {
        if (crouch && pz + eyeh >= fz - (PHEIGHT - CROUCH_H) - 256)
            pz += ((fz - eyeh) - pz + 1) >> 1;      /* (ctrl) down into a crouch, smoothly */
        else {
            on_ground = 0;                  /* walked off an edge */
            pvz = 0;
        }
    } else if (on_ground)
        pz = fz - eyeh;
    }                                   /* (inv) the jetpack's else */
    if (pz - HEADROOM < cz) {
        pz = cz + HEADROOM;
        if (pvz < 0) pvz = 0;
    }

    transport(oz);

    /* (ctrl) C (with no direction held: with one it strafes or looks) or
     * keypad 8: open, use */
    /* (inv) keypad 8 uses the inventory's item (with none it opens, as before), 9 the next item */
    if ((press & PAD_K8) && inv_icon) {
        inv_use();
        press &= ~PAD_K8;
    }
    if (press & PAD_K9) inv_next();
    if ((pad & (PAD_C | PAD_K8)) && !(pad & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN)))
        use_drink();                    /* (drink) held, as ifhitspace */
    if ((((press & PAD_C) && !(pad & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN))) || (press & PAD_K8))
        && !use_nuke() && !use_switch() && !use_swing() && !use_sector(25) && !use_sector(27) && !use_plat() && !use_door())
        use_search();                   /* (snd) nothing to use: Duke's "hm" at a wall */
    move_doors(dt);

    /* (weap) keypad 1-6: Duke's weapons (4 and 6 tapped: held, they strafe);
     * 7: a quick kick */
    {
        int want = -1;
        if (press & PAD_K1) want = W_KNEE;
        if (press & PAD_K2) want = W_PISTOL;
        if (press & PAD_K3) want = W_SHOTGUN;
        if (press & PAD_K5) want = W_RPG;
        if (pad & PAD_K4) k4t += dt;
        else {
            if (k4t > 0 && k4t < 15) want = W_CHAIN;
            k4t = 0;
        }
        if (pad & PAD_K6) k6t += dt;
        else {
            if (k6t > 0 && k6t < 15) want = W_BOMB;
            k6t = 0;
        }
        if (want == W_RPG && have_rpg) have_w |= 1 << W_RPG;
        if (want == W_BOMB && (bomb_ammo > 0 || w_remote)) have_w |= 1 << W_BOMB;
        if (want >= 0 && ((have_w >> want) & 1) && want != cur_w && wkb == 0) set_weapon(want);
        if ((press & PAD_K7) && !qkick) {
            qkick = 1;
            shoot_ray(pang, 1024);
        }
    }

    /* #: the stage timer on the status bar (pressed alone); # held + up /
     * down: brightness (bright); 0: the frame counter */
    if (pad & PAD_HASH) {
        if (press & PAD_UP) {
            if (bright_lv < 7) bright_lv++;
            hash_used = 1;
            flashing = -1;              /* the palette again */
        }
        if (press & PAD_DOWN) {
            if (bright_lv > 0) bright_lv--;
            hash_used = 1;
            flashing = -1;
        }
    } else if (hash_was) {
        if (!hash_used) {
            timer_on ^= 1;
            timer_dirty = 1;
        }
        hash_used = 0;
    }
    hash_was = (pad & PAD_HASH) != 0;
    if ((press & PAD_K0) && (pad & PAD_HASH)) {   /* (jswitch) # + 0: the Jerry split off / on (a test on the console) */
        js_off ^= 1;
        hash_used = 1;                  /* (not the stage timer's # either) */
        snd(js_off ? SND_SWITCH : SND_GETITEM, 256);
    } else if (press & PAD_K0) {
        fps_on ^= 1;
        if (!fps_on) sbar_fps_off();
    }

    /* B: fire -- held, it keeps firing (as Duke's pistol does); each press
     * fires once, as soon as the gun is ready (two taps inside one frame
     * are two shots) */
    if (pad) crack_time = 777;          /* (knuckle) any input: no idle knuckles yet */
    if (knuck_t && ((pad & PAD_B) || a_presses)) knuck_t = 0;   /* (knuckle) fire stops them */
    if (((pad & PAD_B) || a_presses) && wkb == 0) {
        if (a_presses) a_presses--;
        fire_weapon();
    }
    if (muzzle) {
        muzzle -= dt;
        if (muzzle < 0) muzzle = 0;
    }
    gun_frame = gun_pick();
    if (hurt_flash) {                   /* (ai) */
        hurt_flash -= dt;
        if (hurt_flash < 0) hurt_flash = 0;
    }
    if (pickup_flash) {
        pickup_flash -= dt;
        if (pickup_flash < 0) pickup_flash = 0;
    }
}

/* ── main ────────────────────────────────────────────────────────────── */

#ifdef JSPLIT
/* (jsplit) start Jerry on the next frame's V (the GPU is past T) */
static void js_kick(unsigned frame)
{
    if (js_off) return;                 /* (jswitch) */
    JV_CAM[C_X] = px;
    JV_CAM[C_Y] = py;
    JV_CAM[C_COS] = cos_(pang);
    JV_CAM[C_SIN] = sin_(pang);
    JV_CAM[C_SECT] = psect;
    JV_CAM[C_NSECT] = rd16(item(D_HEAD) + 16);
    JV_CAM[C_FRAME] = (int)(frame + 1);     /* the WCACHE stamp T will look for */
    js_px = px;
    js_py = py;
    js_ang = pang;
    js_sect = psect;
    js_n++;
    JS_VREQ = js_n;
    js_pending = 1;
}

/* (jsplit) before G_GO: overlay V by Jerry's answer, or by the GPU */
static void js_settle(void)
{
    int skip = 0;
    if (js_pending) {
        unsigned t0 = K_FIELDS;
        while (JS_DONE != js_n && K_FIELDS - t0 < 8) {
            quiet();
            PAD_POLL();
        }
        if (JS_DONE != js_n) {          /* no answer: restart Jerry (the mixer and keeper too) */
            JS_STATS[2]++;
            dsp_boot();
        } else if (px == js_px && py == js_py && pang == js_ang && psect == js_sect) {
            *(volatile int *)VNV = JS_VNV;
            skip = 1;
            JS_STATS[0]++;
        } else
            JS_STATS[1]++;
        js_pending = 0;
    }
    OVTAB[0] = js_ov[skip ? 2 : 0];
    OVTAB[1] = js_ov[skip ? 3 : 1];
}
#endif

/* (nuke) the level is over: BONUSSCREEN in the 3D view (the GPU idle), at
 * least 2 s, then any of A B C Pause: the game again from the cartridge's
 * boot stub ($802000 copies the program back and starts it) */
static int bx_w = 160;                  /* (romspeed) the screen's row: 160, the menus' 320 */
static int bx_text(unsigned fb, int x, int y, const char *t)
{
    const unsigned char *f = item(D_FONT);
    for (; *t; t++) {
        int c = *t, r, k;
        const unsigned char *g;
        if (c < 32 || c > 90) c = 32;
        g = f + (c - 32) * 81;
        for (r = 0; r < 8; r++)
            for (k = 0; k < g[0]; k++) {
                int v = g[1 + r * 10 + k];
                if (v == 255) continue;
                if (x + k + 1 < bx_w && y + r + 1 < 166) ((volatile unsigned char *)fb)[(y + r + 1) * bx_w + x + k + 1] = 0;   /* a shadow */
                if (x + k < bx_w && y + r < 166) ((volatile unsigned char *)fb)[(y + r) * bx_w + x + k] = (unsigned char)v;
            }
        x += g[0] + 1;
    }
    return x;
}

static char *bx_num(char *p, int v)
{
    char b[8];
    int n = 0;
    if (v < 0) v = 0;
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 7);
    while (n) *p++ = b[--n];
    *p = 0;
    return p;
}

static void bx_stats(unsigned fb, unsigned secs)
{
    char line[24], *p;
    bx_text(fb, 52, 4, "COMPLETED");
    p = line; *p++ = 'T'; *p++ = 'I'; *p++ = 'M'; *p++ = 'E'; *p++ = ' ';
    p = bx_num(p, (int)(secs / 60)); *p++ = ':';
    if (secs % 60 < 10) *p++ = '0';
    bx_num(p, (int)(secs % 60));
    bx_text(fb, 4, 120, line);
    p = line; *p++ = 'K'; *p++ = 'I'; *p++ = 'L'; *p++ = 'L'; *p++ = 'S'; *p++ = ' ';
    p = bx_num(p, en_killed); *p++ = '/';
    if (skill > 3) { *p++ = 'N'; *p++ = '/'; *p++ = 'A'; *p = 0; }   /* (skill) game.c: they get up again */
    else bx_num(p, en_total);
    bx_text(fb, 4, 132, line);
    p = line; *p++ = 'S'; *p++ = 'E'; *p++ = 'C'; *p++ = 'R'; *p++ = 'E'; *p++ = 'T'; *p++ = 'S'; *p++ = ' ';
    p = bx_num(p, sec_found); *p++ = '/'; bx_num(p, sec_total);
    bx_text(fb, 4, 144, line);
}

static void end_level(unsigned frame)
{
    const unsigned char *b = item(D_BONUS);
    unsigned t0;
    while (G_DONE != frame) quiet();
#ifdef JSPLIT
    if (js_pending) {                   /* Jerry finishes his V before the reset */
        t0 = K_FIELDS;
        while (JS_DONE != js_n && K_FIELDS - t0 < 8) quiet();
    }
#endif
    {
        unsigned secs = (K_FIELDS - lvl_t0) / (unsigned)fall_hz;   /* (fall_hz: the field rate) */
        copy_longs(FB0, b, 160 * 166);
        bx_stats(FB0, secs);
        copy_longs(FB1, (const unsigned char *)FB0, 160 * 166);
        copy_longs(FB2, (const unsigned char *)FB0, 160 * 166);
    }
    fist_t = 0;
    nuke_flash = 0;
    gun_frame = GF_NONE;
    no_cross = 1;
    set_palette(0);
    show(FB0);
    t0 = K_FIELDS;
    while (K_FIELDS - t0 < 120) quiet();
    while (!(read_pad() & (PAD_A | PAD_B | PAD_C | PAD_PAUSE))) quiet();
    G_CTRL = 0;
    D_CTRL = 0;
    ((void (*)(void))0x802000)();
}

/* (menu) the difficulty menu (menues.c case 110: SELECT SKILL) before the
 * level, with Grabbag. The picture is assets.py's (D_MENU, the icons D_NUKEI);
 * up / down move the spinning nuke icons, A B C or Pause pick (a button held
 * from before -- the bonus screen's -- counts once let go). The skill is kept
 * in skill (1-4); the game itself stays as it was (LET'S ROCK's enemies) for
 * now. Music: Jerry runs dsp_m.s (cartridge $DF2000) and mixes; the 68000
 * plays song.bin (xm2jag.py) tick by tick as ref_mus.py does, a request of up
 * to MUS_CHUNK samples at a time while the ring (2048) has room. dsp_boot()
 * after it puts the game's Jerry back (the music stops). */
#define D_SONG 24
#define D_MENU 25
#define D_NUKEI 26
#define D_TPAL 27
#define D_MMAIN 29                      /* (mmain) the main menu, 320 x 200 */
#define D_MOPTS 30                      /* (mmain) OPTIONS: the controls, 320 x 200 */
#define CART_DSPM 0xDF2000u
/* (dram) all shared in DRAM: the 68000 writing into Jerry's RAM while he ran
 * black-screened the console (dsp_m.s REQ, MNV_D, VTD) */
#define MUS_REQ (*(volatile unsigned *)0x097008)   /* samples asked for so far */
#define MUS_NVD (*(volatile unsigned *)0x09700C)   /* voices */
#define MVT  ((volatile unsigned *)0x097100)       /* the voices, 8 longs each (to $097500) */
#define MUS_PLAYED (*(volatile unsigned short *)0x097002)   /* the low half of dsp_m.s's PLAYED */
#define MUS_DONE (*(volatile unsigned *)0x097004)           /* (mbox) dsp_m.s's WRITTEN_D: samples it has mixed */
#define MUS_RING 2048
#define MUS_CHUNK 256
#define MUS_NV 32
#define MUL16(a, b) ((int)(short)(a) * (int)(short)(b))
#ifdef SKILL
int skill = SKILL;                      /* (skill) a test build: -DSKILL=n */
#else
int skill = 2;
#endif
static const unsigned char *mus_b, *mus_rp;
static int mus_nv, mus_speed, mus_tk;
static unsigned mus_spt, mus_acc, mus_written, mus_left;
/* the channels: DRAM after the ring ($09A000, 7 x 32 longs; the level's things use it
 * only after the menu): the program image's statics reach $1FFF0 otherwise */
#define mc_ins  ((int *)0x09A000)
#define mc_vol  ((int *)0x09A080)
#define mc_pan  ((int *)0x09A100)
#define mc_env  ((int *)0x09A180)
#define mc_key  ((int *)0x09A200)
#define mc_fade ((int *)0x09A280)
#define mc_amp  ((int *)0x09A300)

static void mus_row(void)
{
    const unsigned char *p = mus_rp;
    if (*p == 0xFE) p = mus_b + rd32(mus_b + 48);       /* the end: back to the restart */
    for (;;) {
        int c = *p++, fl;
        if (c == 0xFF) break;
        fl = *p++;
        if (fl & 1) {
            mc_ins[c] = *p++;
            mc_env[c] = 0;
            mc_key[c] = 1;
            mc_fade[c] = 32768;
        }
        if (fl & 2) {
            const volatile unsigned char *pv = p;   /* (malign) two byte reads: GCC merged them into one word read, odd here: an address error on the 68000 */
            int t = (pv[0] << 8) | pv[1], j;
            const unsigned char *tr = mus_b + rd32(mus_b + 36) + t * 8;
            volatile unsigned *v = MVT + c * 8;
            p += 2;
            j = rd16(tr) & 0xFFFF;
            if (j == 0xFFFF) v[0] = 0;
            else {
                const unsigned char *sm = mus_b + rd32(mus_b + 32) + j * 16;
                unsigned base = (unsigned)(mus_b + rd32(mus_b + 52)), st = (unsigned)rd32(tr + 4);
                v[0] = base + (unsigned)rd32(sm);
                v[1] = 0;
                v[2] = st >> 16;
                v[3] = st << 16;
                v[4] = base + (unsigned)rd32(sm + 4);
                v[5] = (unsigned)rd32(sm + 8);
                mc_amp[c] = rd16(sm + 12);
            }
        }
        if (fl & 4) {
            mc_key[c] = 0;
            if (mc_ins[c] >= 0 && !mus_b[rd32(mus_b + 28) + mc_ins[c] * 8]) mc_vol[c] = 0;
        }
        if (fl & 8) mc_vol[c] = *p++;
        if (fl & 16) mc_pan[c] = *p++;
        if (fl & 32) mus_speed = *p++;
        if (fl & 64) mus_spt = (unsigned)rd32(mus_b + 4) * 640u / *p++;
    }
    mus_rp = p;
}

/* one tick: the row's events (its first tick), envelopes, fades, the voices'
 * volumes; returns the tick's samples */
static unsigned mus_tick(void)
{
    int c;
    unsigned n;
    if (mus_tk == 0) mus_row();
    for (c = 0; c < mus_nv; c++) {
        volatile unsigned *v = MVT + c * 8;
        int i = mc_ins[c], e = 64, f = 32768, fv, V;
        if (i < 0) {
            v[6] = 0;
            v[7] = 0;
            continue;
        }
        {
            const unsigned char *in = mus_b + rd32(mus_b + 28) + i * 8;
            if (in[0]) {
                int len = rd16(in + 2) & 0xFFFF, fo = rd16(in + 4) & 0xFFFF;
                e = mus_b[rd32(mus_b + 40) + (rd16(in + 6) & 0xFFFF) + mc_env[c]];
                if (mc_env[c] < len - 1 && !(mc_key[c] && mc_env[c] == in[1])) mc_env[c]++;
                f = mc_fade[c];
                if (!mc_key[c]) mc_fade[c] = f > fo ? f - fo : 0;
            }
        }
        fv = MUL16(mc_vol[c], e);
        fv = MUL16(fv, f >> 7) >> 8;
        V = MUL16(fv, mc_amp[c]) >> 8;
        v[6] = (unsigned)(MUL16(V, 256 - mc_pan[c]) >> 8);
        v[7] = (unsigned)(MUL16(V, mc_pan[c]) >> 8);
    }
    if (++mus_tk >= mus_speed) mus_tk = 0;
    mus_acc += mus_spt;
    n = mus_acc >> 8;
    mus_acc &= 255;
    return n;
}

static void mus_start(void)
{
    int c;
    D_CTRL = 0;
    D_FLAGS = 0;
    copy_longs(0xF1B000u, (const unsigned char *)CART_DSPM, 2048);
    mus_b = item(D_SONG);
    mus_nv = rd32(mus_b + 56);
    if (mus_nv > MUS_NV) mus_nv = MUS_NV;
    mus_rp = mus_b + rd32(mus_b + 44);
    mus_speed = rd32(mus_b + 8);
    mus_spt = (unsigned)rd32(mus_b + 4) * 640u / (unsigned)rd32(mus_b + 12);
    mus_tk = 0;
    mus_acc = 0;
    mus_written = 0;
    mus_left = 0;
    for (c = 0; c < MUS_NV * 8; c++) MVT[c] = 0;
    for (c = 0; c < MUS_NV; c++) {
        mc_ins[c] = -1;
        mc_vol[c] = 0;
        mc_pan[c] = 128;
        mc_env[c] = 0;
        mc_key[c] = 0;
        mc_fade[c] = 32768;
        mc_amp[c] = 0;
    }
    MUS_REQ = 0;
    MUS_NVD = (unsigned)mus_nv;
    *(volatile unsigned *)0x097000 = 0;
    MUS_DONE = 0;
    D_PC = 0xF1B000u;
    D_CTRL = 1;
}

/* keep Jerry's ring full. (mmain) mus_pads: every button seen while it works
 * (a short tap there was lost), for the menu */
static unsigned mus_pads;
static void mus_pump(void)
{
    int chunks = 0;
    for (;;) {
        unsigned n;
        mus_pads |= read_pad();
        unsigned short pl = MUS_PLAYED;
        if ((unsigned short)((unsigned short)mus_written - pl) > MUS_RING - MUS_CHUNK) return;
        if (!mus_left) mus_left = mus_tick();
        n = mus_left > MUS_CHUNK ? MUS_CHUNK : mus_left;
        MUS_REQ = mus_written + n;
        {                               /* (mbox) wait on DRAM, off the bus: polling Jerry's RAM held him up
                                         * on the console (the keeper starved: garbage, then black) */
            int w = 0;                  /* (a count of our own waits: Jerry keeps K_FIELDS) */
            while (MUS_DONE != mus_written + n) {
                quiet();
                mus_pads |= read_pad();
                if (++w > 12000) {      /* no answer in ~half a second: start Jerry and the music again */
                    mus_start();
                    return;
                }
            }
        }
        mus_written += n;
        mus_left -= n;
        if (++chunks >= 2) return;      /* (mmain) at most 2 blocks a call: the menu runs between (when Jerry
                                         * only just keeps up, the ring never fills and it never came back) */
    }
}

/* (romspeed) Budfolk's cartridge speed test (GALERIE's boot, cart $802088 on):
 * from MEMCON1's ROM timing as the console left it, try the faster ROMSPEED
 * (bits 3-4 set), then bit 7 too, each by a test: the Blitter copies 16 KB
 * of the cartridge from $820000 (256 runs of 64 bytes, $3E00 apart, x 0-3 off
 * the phrase) once at the timing in use (to $040000) and once at the faster
 * one ($044000; the plane buffers, unused yet), three times; any long that
 * differs keeps the slower timing. Our textures are read from the cartridge
 * by the Blitter, so a faster timing that reads right speeds the frame. */
#define MEMCON1 REG16(0xF00000)
static unsigned rs_from, rs_to, rs_bad1, rs_bad2, rs_b6, rs_b8;   /* (romstep) rs_b6, rs_b8: the 6- and 8-cycle tests */
static void rs_wait(void)
{
    int g = 400000;                     /* (a Blitter that never finishes can't hang the boot) */
    while (!(REG32(0xF02238) & 1) && --g) ;
}
static void rs_set(unsigned m)
{
    rs_wait();
    MEMCON1 = (unsigned short)m;
}
static void rs_blit(unsigned dst, unsigned a)
{
    unsigned k;
    for (k = 0; k < 256; k++) {
        rs_wait();
        REG32(0xF02200) = a;            /* A1_BASE: the cartridge */
        REG32(0xF02204) = 0x15820;      /* A1_FLAGS (his) */
        REG32(0xF02208) = 0;            /* A1_CLIP */
        REG32(0xF0220C) = k & 3;        /* A1_PIXEL: 0-3 pixels into the phrase */
        REG32(0xF02218) = 0;            /* A1_FPIXEL */
        REG32(0xF02224) = dst;          /* A2_BASE: DRAM */
        REG32(0xF02228) = 0x15820;      /* A2_FLAGS */
        REG32(0xF02230) = 0;            /* A2_PIXEL */
        REG32(0xF0223C) = 0x10020;      /* B_COUNT: 1 line of 32 */
        REG32(0xF02238) = 0x01800801;   /* B_CMD: SRCEN, DSTA2, LFU_REPLACE */
        a += 0x3E00;
        dst += 64;
    }
    rs_wait();
}
static unsigned rs_try(unsigned cur, unsigned fast)
{
    unsigned bad = 0, off;
    int n;
    for (off = 0; off < 192; off += 64) {
        rs_set(cur);
        rs_blit(0x040000u, 0x820000u + off);
        rs_set(fast);
        rs_blit(0x044000u, 0x820000u + off);
        rs_set(cur);
        for (n = 0; n < 4096; n++)
            if (((volatile unsigned *)0x040000)[n] != ((volatile unsigned *)0x044000)[n]) bad++;
    }
    return bad;
}
/* (romstep) the console's report on romspeed: ROM 1865>1865 3000 FFFF, the
 * GameDrive at ROMSPEED 0 (10 cycles a read); at 5 cycles (Budfolk's only try)
 * every long of the test differed. ROMSPEED's other two: 01 8 cycles, 10 6
 * cycles. Now the fastest that reads right of 5, 6, 8 (only ones faster than
 * the console's own); bit 7 only at 5, as his */
static void rom_speed(void)
{
    static const unsigned short rsp[3] = { 0x18, 0x10, 0x08 };   /* ROMSPEED: 5, 6, 8 cycles */
    unsigned m = MEMCON1 & ~0x80u, *bad[3];
    int k;
    bad[0] = &rs_bad1;
    bad[1] = &rs_b6;
    bad[2] = &rs_b8;
    rs_from = MEMCON1;
    rs_bad1 = rs_b6 = rs_b8 = rs_bad2 = 0xFFFF;
    for (k = 0; k < 3; k++) {
        unsigned f = (m & ~0x18u) | rsp[k];
        if ((m & 0x18) >= rsp[k]) break;  /* no faster than what it has */
        *bad[k] = rs_try(m, f);
        if (!*bad[k]) {
            m = f;
            break;
        }
    }
    rs_set(m);
    if ((m & 0x18) == 0x18) {
        rs_bad2 = rs_try(m, m | 0x80);
        if (!rs_bad2) m |= 0x80;
        rs_set(m);
    }
    /* (jsafe) report only: jstore crashed on the console (garbage, speckled hands, Grabbag
     * glitching in the menu): the timing the test picked is suspect, so the console's own
     * timing stays; the menu line still shows what the test found (rs_to = what it WOULD take) */
    rs_to = m;
    rs_set(rs_from);
    fill_longs(0x040000u, 0, 0x8000);   /* the test's copies out of the plane buffers again */
}
/* (texcache) the textures read most, copied into free DRAM at the level's start
 * with a copy of the tile table pointing at them (assets.py D_TCACHE: the
 * table's DRAM address, then picture, DRAM address, bytes (0: one already
 * copied)); the GPU gets the copy's table (C_TILES). The cartridge bus is slow
 * on the console; the copies are the same bytes, so frames are unchanged. The
 * Blitter copies (as rom_speed's test does, 32 KB a run): a 68000 copy from the
 * cartridge runs at ~181 KB/s */
#define D_TCACHE 31
static unsigned tc_tab, tc_sky;         /* (skycache) tc_sky: the sky's DRAM copy */
static void tc_copy(unsigned dst, unsigned src, unsigned n)
{
    while (n) {
        unsigned b = n > 32768 ? 32768 : n;
        rs_wait();
        REG32(0xF02200) = src;          /* A1_BASE */
        REG32(0xF02204) = 0x15820;      /* A1_FLAGS */
        REG32(0xF02208) = 0;            /* A1_CLIP */
        REG32(0xF0220C) = 0;            /* A1_PIXEL */
        REG32(0xF02218) = 0;            /* A1_FPIXEL */
        REG32(0xF02224) = dst;          /* A2_BASE */
        REG32(0xF02228) = 0x15820;      /* A2_FLAGS */
        REG32(0xF02230) = 0;            /* A2_PIXEL */
        REG32(0xF0223C) = 0x10000u | (b >> 1);   /* B_COUNT: 1 line of b / 2 16-bit pixels */
        REG32(0xF02238) = 0x01800801;   /* B_CMD: SRCEN, DSTA2, LFU_REPLACE */
        src += b;
        dst += b;
        n -= b;
    }
    rs_wait();
}
static void tc_setup(void)
{
    const unsigned char *t = item(D_TCACHE), *tiles = item(D_TILES);
    int n = rd32(t), k;
    unsigned tab = (unsigned)rd32(t + 4);
    tc_copy(tab, (unsigned)tiles, 4096 * 8);
    for (k = 0; k < n; k++) {
        const unsigned char *r = t + 8 + k * 12;
        int pic = rd32(r);
        unsigned dst = (unsigned)rd32(r + 4), len = (unsigned)rd32(r + 8);
        if (pic < 0) {                  /* (skycache) -1: the sky (D_SKY), 256 KB at $1C0000 */
            tc_copy(dst, (unsigned)rd32(item(D_SKY)), len);
            tc_sky = dst;
            continue;
        }
        if (len) tc_copy(dst, (unsigned)rd32(tiles + pic * 8), len);
        *(volatile unsigned *)(tab + (unsigned)pic * 8) = dst;
    }
    tc_tab = tab;
}

static char *rs_hex(char *p, unsigned v, int n)
{
    while (n--) {
        unsigned d = (v >> (n * 4)) & 15;
        *p++ = (char)(d < 10 ? '0' + d : 'A' + d - 10);
    }
    return p;
}

/* (mmain) the menus: 320 x 200 screens (assets.py D_MMAIN, D_MENU, D_MOPTS),
 * rows 0-165 in FB0 (320 a row), 166-199 in the status bar's place, shown as
 * the bar is (narrow pixels: dsp_m.s keeps PWIDTH 4 from the top) */
static void menu_load(const unsigned char *scr)
{
    char t[40], *p = t;
    copy_longs(FB0, scr, 320 * ROWS);
    copy_longs(SBAR_RAM, scr + 320 * ROWS, 320 * SBAR_H);
    *p++ = 'R'; *p++ = 'O'; *p++ = 'M'; *p++ = ' ';   /* (romspeed) MEMCON1 before > after, each test's bad longs */
    p = rs_hex(p, rs_from, 4); *p++ = '>';
    p = rs_hex(p, rs_to, 4); *p++ = ' ';
    p = rs_hex(p, rs_bad1, 4); *p++ = ' ';
    p = rs_hex(p, rs_b6, 4); *p++ = ' ';   /* (romstep) 5, 6, 8 cycles, then bit 7 */
    p = rs_hex(p, rs_b8, 4); *p++ = ' ';
    p = rs_hex(p, rs_bad2, 4); *p = 0;
    bx_w = 320;
    bx_text(FB0, 4, 156, t);
    bx_w = 160;
}

static void menu_show(void)
{
    volatile unsigned *s = op_stage;
    unsigned live = (unsigned)op_live;
    while (K_LISTREQ) quiet();
    bitmap_object(s, FB0, live + 16, ROWS, 0, BASE_X, 320 / 8, 0);
    bitmap_object(s + 4, SBAR_RAM, live + 32, SBAR_H, ROWS, BASE_X, SBAR_W / 8, 0);   /* no gap: no mode change */
    s[8] = 0;                           /* STOP */
    s[9] = 4;
    s[10] = 0;
    s[11] = 0;
    K_LISTREQ = 1;
}

/* a spinning nuke (D_NUKEI frame f) at probe()'s point cx, cy; draw 0 puts
 * the screen back over its box */
static void menu_icon(const unsigned char *ic, const unsigned char *scr, int f, int cx, int cy, int draw)
{
    const unsigned char *e = ic + f * 12, *px = ic + rd32(e + 8);
    int x0 = cx + rd16(e), y0 = cy + rd16(e + 2), w = rd16(e + 4), h = rd16(e + 6), x, y;
    volatile unsigned char *fb = (volatile unsigned char *)FB0;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            int o = (y0 + y) * 320 + x0 + x, c = px[y * w + x];
            if (!draw) fb[o] = scr[o];
            else if (c != 255) fb[o] = (unsigned char)c;
        }
}

/* the main menu (NEW GAME, OPTIONS), the skill menu (NEW GAME's), OPTIONS
 * (the controls). Up / down moves, A C or Pause picks, B goes back; on
 * OPTIONS any of them goes back. A held button counts once let go. */
static void menu_skill(void)
{
    const unsigned char *ic = item(D_NUKEI);
    const unsigned char *scr[3];
    static const short iy[3] = { 67, 70, 0 }, idy[3] = { 16, 19, 0 }, inn[3] = { 2, 4, 0 };
    int page = 0, sel = 0, t = -1, old = -1, ft, k;
    unsigned pad, press, prev = 0xFFFFFFFFu;
    scr[0] = item(D_MMAIN);
    scr[1] = item(D_MENU);
    scr[2] = item(D_MOPTS);
    menu_load(scr[0]);
    no_cross = 1;
    menu_show();
    mus_start();
    {                                   /* titlepal (D_TPAL), as Duke's title; main sets the game's after the level */
        const unsigned short *tp = (const unsigned short *)item(D_TPAL);
        while (K_CLUT_REQ) quiet();
        for (k = 0; k < 256; k++) clut_shadow[k] = tp[k];
        K_CLUT_REQ = 1;
    }
    for (;;) {
        mus_pump();
        quiet();                        /* (mbox) off the bus a while each pass */
        ft = (int)(K_FIELDS >> 2);      /* 15 frames a second (totalclock >> 3) */
        if (inn[page] && (ft != t || sel != old)) {
            if (old >= 0) {
                int y = iy[page] + idy[page] * old - 4;
                menu_icon(ic, scr[page], t % 7, 160 - 110, y, 0);
                menu_icon(ic, scr[page], 6 - (6 + t) % 7, 160 + 110, y, 0);
            }
            t = ft;
            old = sel;
            {
                int y = iy[page] + idy[page] * sel - 4;
                menu_icon(ic, scr[page], t % 7, 160 - 110, y, 1);
                menu_icon(ic, scr[page], 6 - (6 + t) % 7, 160 + 110, y, 1);
            }
        }
        pad = read_pad() | mus_pads;    /* (and what came and went while the music was mixed) */
        mus_pads = 0;
        press = pad & ~prev;
        prev = pad;
        if (page == 2) {                /* OPTIONS: any button back to the main menu */
            if (press & (PAD_A | PAD_B | PAD_C | PAD_PAUSE | PAD_OPTION)) {
                page = 0;
                sel = 1;
                old = -1;
                menu_load(scr[0]);
            }
            continue;
        }
        if (press & PAD_UP) sel = (sel + inn[page] - 1) % inn[page];
        if (press & PAD_DOWN) sel = (sel + 1) % inn[page];
        if (press & (PAD_A | PAD_C | PAD_PAUSE)) {
            if (page == 1) break;       /* a skill: the game */
            page = sel ? 2 : 1;         /* NEW GAME: the skills (LET'S ROCK first); OPTIONS */
            sel = 1;
            old = -1;
            menu_load(scr[page]);
        } else if ((press & PAD_B) && page == 1) {
            page = 0;                   /* back to the main menu, on NEW GAME */
            sel = 0;
            old = -1;
            menu_load(scr[0]);
        }
    }
    skill = sel + 1;
    D_CTRL = 0;                         /* the music off; dsp_boot() loads the game's Jerry */
    fill_longs(FB0, 0, 3 * 0x10000);
    no_cross = 0;
    sbar_setup();
    sbar_fps(0);
}

int main(void)
{
    int i, ntsc, k;
    unsigned width, hmid, height, vmid, olp;
    unsigned screens[3];
    unsigned frame = 0, last_fields;
    int tic_acc = 0, field_hz;          /* (bright) flashing: a global now */

#ifdef GCC68K
    __asm__ volatile("move.w #0x2700,%%sr" ::: "cc");
#else
    asm("	move.w	#$2700,sr\n");
#endif
    VI = 0xFFFF;
    rom_speed();                        /* (romspeed) before anything reads the cartridge */
    JOYSTICK = 0x8100;
    for (i = 0; i < 256; i++) CLUT[i] = 0;
    fill_longs(FB0, 0, 3 * 0x10000);

    K_LISTREQ = 0;
    K_FIELDS = 0;
    K_CLUT_REQ = 0;
    G_GO = 0;
    G_DONE = 0;

    /* the pistol's pictures into DRAM */
    {
        const unsigned char *g = item(D_GUN);
        unsigned dst = GUN_RAM2;
        int n = *(const int *)g;
        const unsigned char *pix = g + 4 + n * 12;
        for (k = 0; k < NGUN && k < n; k++) {
            const unsigned char *e = g + 4 + k * 12;
            gun_w[k] = *(const short *)e;
            gun_h[k] = *(const short *)(e + 2);
            gun_ox[k] = *(const short *)(e + 4);
            gun_oy[k] = *(const short *)(e + 6);
            if (dst + (unsigned)(gun_w[k] * gun_h[k]) > 0x160000u && dst >= GUN_RAM2 && dst < 0x160000u) dst = 0x080000u;   /* (reload) the rest */
            if (k == GF_KNUCK) dst = KN_RAM;    /* (knuckle) */
            if (k == GF_KNUCK + 3) dst = KN_RAM2;   /* (skycache) */
            if (k == GF_CARD) dst = GUN_RAM;    /* (card3) $080000 holds only 64 KB (the things from $090000); the card's frames from here */
            gun_data[k] = dst;
            copy_longs(dst, pix + *(const unsigned *)(e + 8), (unsigned)(gun_w[k] * gun_h[k]));
            dst += ((unsigned)(gun_w[k] * gun_h[k]) + 15) & ~15u;
        }
    }

    sbar_setup();
    sbar_fps(0);
    p_health = 100;                     /* (hud) Duke starts with 100 health, no armor, 48 pistol rounds */
    p_armor = 0;
    pistol_ammo = 48;
    inv_shown[0] = -1;                  /* (inv) nothing held */
    cur_w = W_PISTOL;                   /* (weap) */
    weapon = 0;
    have_w = (1 << W_KNEE) | (1 << W_PISTOL);
    wkb = 0;
    w_remote = 0;
    qkick = 0;
    muzzle = 0;
    k4t = 0;
    k6t = 0;
    pistol_clip = 0;
    chain_shell = 0;
    w_sway = 1024;                      /* (sway) */
    knuck_t = 1;                        /* (knuckle) first Duke cracks his knuckles (premap.c) */
    wkb = 5;                            /* (hand) then starts loading his pistol: the reload, */
    pistol_clip = 12;                   /* kb 5 .. 26 (weapon_tic), clip out and in */
    bob_cnt = 0;
    bob_x = 0;
    bob_y = 0;
    shot_ammo = 0;
    chain_ammo = 0;
    bomb_ammo = 0;
    gun_frame = GF_NONE;                /* (knuckle) nothing in his hands while the level loads */
    hud_shown[0] = -1;
    hud_shown[1] = -1;
    hud_shown[2] = -1;
    wl_shown[0] = -1;                   /* (wlist) */
    show(FB0);
    /* LIVE and the DSP's SHADOW both: DRAM powers up random on the console */
    for (i = 0; i < 32; i++) {
        op_live[i] = op_stage[i];
        op_dsp_shadow[i] = op_stage[i];
    }
    K_LISTREQ = 0;
    ntsc   = (CONFIG & 0x10) != 0;
    field_hz = ntsc ? 60 : 50;
    fall_hz = field_hz;                 /* (fall) */
    width  = ntsc ? 1409u : 1381u;
    hmid   = ntsc ?  823u :  843u;
    height = ntsc ?  241u :  287u;
    vmid   = ntsc ?  266u :  322u;
    HDE  = (unsigned short)((width / 2u - 1u) | 0x400u);
    HDB1 = (unsigned short)(hmid - width / 2u + 4u);
    HDB2 = (unsigned short)(hmid - width / 2u + 4u);
    VDB  = (unsigned short)(vmid - height);
    VDE  = 0xFFFF;
    BORD1 = 0;
    BORD2 = 0;
    BG    = 0;
    olp = (unsigned)op_live;
    OLP = (olp >> 16) | (olp << 16);
    OBF = 0;
    INT1 = 0;
    VMODE = 0x0EC7;                     /* PWIDTH 8: each pixel two wide (Jaguar Doom, Budfolk's 160-column mode) */
#ifndef NOMENU
    menu_skill();                       /* (menu) */
#endif
    dsp_boot();
    tc_setup();                         /* (texcache) after the menus: they use the screens' slack */
#ifdef JSPLIT
    JS_STATS[0] = JS_STATS[1] = JS_STATS[2] = 0;
#endif

    /* the map into DRAM (the doors change it) */
    copy_longs(SECT, item(D_SECT), item_len(D_SECT));
    copy_longs(WALL, item(D_WALL), item_len(D_WALL));
    copy_longs(SLOPE, item(D_SLOPE), item_len(D_SLOPE));
    fill_longs(SECVIS, 0, 4096 * 4);
    fill_longs(WCACHE, 0xFFFFFFFFu, 2048 * 32);  /* V's per-wall set-up: no frame stamp matches */
    sintab = (const short *)item(D_SIN);
    sb_n = 0;                           /* inside(): no boxes yet (statics aren't zeroed) */
    door_setup();
    things_setup();                     /* after the doors: SE 13 shuts its sectors */
    lights_setup();
    swing_setup();                      /* after door_setup: the ceiling doors' SE 10 */
    plat_setup();                       /* (elev) */
    mover_setup();                      /* after trig_setup: the locks */
    inside_setup();                     /* after swing_setup, mover_setup: their moving walls */
    flashing = 0;
    bright_lv = 0;                      /* (look) Duke's palette as it is (# + up / down: brighter) */
    set_palette(0);

    overlays();
    gpu_boot();

    /* the start: E1L1's rooftop */
    {
        const unsigned char *h = item(D_HEAD);
        px = rd32(h);
        py = rd32(h + 4);
        pang = rd16(h + 12) & 2047;
#ifdef START_ANG                          /* a test build can face elsewhere */
        pang = START_ANG;
#endif
        psect = rd16(h + 14);
#ifdef START_X                            /* a test build can start elsewhere on the roof */
        px = START_X;
        py = START_Y;
#ifdef START_SECT
        psect = START_SECT;
#else
        update_sector();
#endif
#endif
        pz = plane_z(psect, 1, px, py) - PHEIGHT;
        on_ground = 1;
#ifdef START_RPG                          /* a test build can start with the RPG */
        have_rpg = 1;
        rpg_ammo = 4;
        weapon = 1;
        cur_w = W_RPG;                  /* (weap) */
        have_w |= 1 << W_RPG;
#endif
    }
    snd_duke(SND_PAY, 256);             /* (audio) "Those alien bastards..." (E1L1's start sector); (level) Duke's voice */
    st_px = px;                         /* (ai) where Duke comes back */
    st_py = py;
    st_pang = pang;
    st_psect = psect;
    bob_px = px;                        /* (sway) */
    bob_py = py;
    screens[0] = FB0;
    screens[1] = FB1;
    screens[2] = FB2;
    k = 0;
    spr_k = 0;                          /* (statics aren't zeroed at boot) */
    {   /* (sect) */
        int z_;
        for (z_ = 0; z_ < MAXSECT; z_++) spr_done[z_] = 0xFFFFFFFFu;
    }
    run_on = 1;                         /* (ctrl) */
    crouch = 0;
    fps_on = 1;
    paused = 0;
    fan_frame = 0;
#ifdef TIMER_ON                         /* a test build can start with the stage timer showing */
    timer_on = 1;
    timer_dirty = 1;
#else
    timer_on = 0;
    timer_dirty = 0;
#endif
    vc_max = 0;
    tm_n = 0;
    tm_prev_ok = 0;
    for (k = 0; k < 6; k++) tm_sum[k] = 0;
    k = 0;
    last_fields = K_FIELDS;

    for (;;) {
        unsigned now = K_FIELDS;
        int dt = (int)(now - last_fields);
        unsigned fb;
        last_fields = now;
        if (dt < 1) dt = 1;
        if (dt > 30) dt = 30;           /* a hitch: don't leap half a second */
        /* the whole time since the last frame, in steps of at most 4 fields
         * (a frame takes ~12): one big step could carry Duke through a wall,
         * so play() keeps each step short; a button press acts in the first */
        if (!paused) tic_acc += dt * 26;   /* Duke's 26 tics a second ((ctrl) none while paused) */
        while (dt > 0) {
            int step = dt > 4 ? 4 : dt;
            play(step);
            dt -= step;
        }
        while (tic_acc >= field_hz) {
            tic_acc -= field_hz;
            game_tic();
        }
        if (eol) end_level(frame);      /* (nuke) */
        {   /* the palette: the pistol's flash, the RPG's, a pickup's */
            int want = nuke_flash ? 64 : muzzle ? 6 : (hurt_flash || p_dead) ? 16 + 8 : pickup_flash ? 3 : heat_on ? 32 : 0;   /* (weap) (ai) */
            if (want != flashing) {
                set_palette(want);
                flashing = want;
            }
        }

        /* JagRacer's pipeline: the next frame's sprite list into the other
         * buffer while the GPU still draws this one, so the GPU's idle gap
         * between frames is only the hand-over below. It needs this frame's
         * visits (VQUEUE / VNV), final once the GPU reaches W (phase 3) */
        if (frame) {
            while (G_DONE != frame && !(GPU_FRAME == frame && GPU_PHASE >= 3)) {
                quiet();
                PAD_POLL();
                VC_TRACK();
            }
        }
        things_to_gpu(frame, spr_k ? SPRITES2 : SPRITES);
#ifdef JSPLIT
        js_kick(frame);                 /* (jsplit) Jerry: the next frame's V, meanwhile */
#endif

        /* the GPU idle: show what it drew, give it the next frame */
        while (G_DONE != frame) {       /* waiting: catch button taps shorter than a frame */
            quiet();
            PAD_POLL();
            VC_TRACK();
        }
        hud_update();                   /* (hud) */
        if (frame) show(screens[k]);
        k = k == 2 ? 0 : k + 1;
        fb = screens[k];
        CAMB[C_X] = px;
        CAMB[C_Y] = py;
        CAMB[C_Z] = pz;
        CAMB[C_COS] = cos_(pang);
        CAMB[C_SIN] = sin_(pang);
        CAMB[C_HOR] = quake ? phor + (rnd() & 7) - 3 : phor;     /* the earthquake shakes the view */
        CAMB[C_SECT] = psect;
        CAMB[C_FB] = (int)fb;
        CAMB[C_ANG] = pang;
        CAMB[C_SKYADDR] = tc_sky ? (int)tc_sky : *(const int *)item(D_SKY);   /* (skycache) */
        CAMB[C_TILES] = (int)tc_tab;    /* (texcache) the DRAM copy of the tile table */
        CAMB[C_FRAME] = (int)(frame + 1);
        CAMB[C_NSECT] = rd16(item(D_HEAD) + 16);
        commit_sectors();
        swing_commit();
        mover_commit();
        lifts_commit();
        {   /* for a debugger: where Duke is (free longs after the camera block) */
            volatile int *dbg = (volatile int *)0x17F0E0;
            dbg[0] = px; dbg[1] = py; dbg[2] = pz; dbg[3] = psect;
            dbg[4] = weapon | have_rpg << 8 | rpg_ammo << 16;   /* $17F0F0 */
            dbg[-4] = pistol_ammo | pistol_clip << 16 | wkb << 24;   /* (hand) $17F0D0, for tests */
            dbg[5] = sw_dbg;                                         /* $17F0F4: C presses << 16, the switch found + 1 */
            dbg[6] = (int)pad_raw;                                   /* $17F0F8: the pad as last read */
            dbg[7] = pang;                                           /* $17F0FC: the view angle */
            dbg[-3] = p_health | fall_f << 16;                       /* (fall) $17F0D4: health, the fall's fields, for tests */
        }
        CAMB[C_SPR] = (int)(spr_k ? SPRITES2 : SPRITES);
        CAMB[C_NSPR] = nspr;
        {   /* the sky's horizon moves a quarter as much (Duke's LA sky) */
            int skyhor = VIEW_MID + (((phor - VIEW_MID) * 17) >> 6);
            CAMB[C_SKYV0] = 150 * 65536 - skyhor * 65536;
        }
#ifdef JSPLIT
        js_settle();                    /* (jsplit) */
#endif
        frame++;
        G_GO = frame;
        spr_k ^= 1;                     /* the next list goes in the other buffer */
        if (frame >= 2) timer_frame();  /* PTIME2: the frame the GPU just finished */
        {   /* the frame counter: every half second (after G_GO: the GPU is busy) */
            static unsigned fps_t0, fps_frames;
            unsigned nowf = K_FIELDS;
            if (!fps_t0) fps_t0 = nowf;
            fps_frames++;
            if (nowf - fps_t0 >= (unsigned)(field_hz >> 1)) {
                if (fps_on) sbar_fps((int)((fps_frames * (unsigned)field_hz * 10u) / (nowf - fps_t0)));
                timer_show();
                fps_t0 = nowf;
                fps_frames = 0;
            }
        }
#ifdef ONEFRAME                          /* debug: draw one frame, then stop */
        while (G_DONE != frame) quiet();
        show(fb);
        for (;;) ;
#endif
    }
    return 0;
}
