"""assets.py - Duke Nukem 3D's E1L1 into data.bin for the Jaguar port.

    python3 -I assets.py "<Duke assets folder>" data.bin

data.bin goes into the cartridge at DATA_BASE ($820000; (cart) it was $900000). It starts with a
table of (offset, length) longs, one pair per item in ITEMS (duke.c's D_*
numbers match). Everything is big-endian. Addresses inside items (the tile
table) are absolute: DATA_BASE + offset.

Tiles: every picture the map's walls, floors and ceilings use (and the sky)
is stored once, column by column (as in the ART files), with each column
followed by its 7 darker copies, so texel (column c, row r) at shade level L
(0..7) is at  base + (((c << 3) | L) << log2h) + r.  Widths and heights are
rounded up to powers of two by repeating the picture (Build would show the
next column's pixels there instead). Level L is Build's shade table 4*L.
"""
import types
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from buildfmt import load_map, load_art, load_palette

SRC = sys.argv[1]
OUT = sys.argv[2]
DATA_BASE = 0x820000                       # (cart) right after the program image's first 128 KB
LEVELS = 4                             # (spr4) sprites too: 4 shade copies (rows 0 9 18 27, as walls)
SKY = 89                                   # LA (E1L1's sky)
SKY_OFF = [1, 2, 1, 3, 4, 0, 2, 3]         # Duke's setupbackdrop() for LA
MAXPIC = 4096
SECT_SIZE = 128

m = load_map(os.path.join(SRC, 'E1L1.MAP'))
tiles = load_art(SRC)
# (se32) SE 32 (a "true drop ceiling", game.c spawn): unless its angle is
# 1536 the sector's ceiling starts down at the effector's z (shut: the
# projector booth's secret, a wall until the touchplate's activator raises
# it); the ceiling's own z is kept for duke.c (D_TRIG kind 5)
se32_open = {}
for _sp in m['sprites']:
    if _sp['picnum'] == 1 and _sp['lotag'] == 32:
        _sec = m['sectors'][_sp['sectnum']]
        se32_open[_sp['sectnum']] = _sec['ceilingz']
        if _sp['ang'] != 1536:
            _sec['ceilingz'] = _sp['z']
pal, npal, shades = load_palette(SRC)

# (mirror) Duke's mirrors are walls showing MIRROR (560, a 10 x 10 magenta
# marker) that Build replaces with the room drawn again, flipped. We have no
# second pass: the marker becomes dark glass instead -- slate, lighter at the
# top, two faint diagonal glints -- 64 x 64, nearest palette colours.
def _nearest(r, g, b):
    return min(range(255), key=lambda i: (pal[i * 3] - r) ** 2 + (pal[i * 3 + 1] - g) ** 2 + (pal[i * 3 + 2] - b) ** 2)


_glass = bytearray()
_cache = {}
for _x in range(64):
    for _y in range(64):
        t_ = 1.0 - _y / 80.0                         # lighter at the top
        r_, g_, b_ = 9 + 6 * t_, 11 + 7 * t_, 14 + 9 * t_   # (palette units, 0-63)
        d_ = (_x + _y) % 64
        if d_ < 3 or 20 <= d_ < 22:                  # glints
            r_, g_, b_ = r_ + 10, g_ + 11, b_ + 12
        key = (int(r_), int(g_), int(b_))
        if key not in _cache:
            _cache[key] = _nearest(*key)
        _glass.append(_cache[key])
tiles[560].w, tiles[560].h, tiles[560].anm, tiles[560].pix = 64, 64, 0, bytes(_glass)
sintab = struct.unpack_from('<2048h', open(os.path.join(SRC, 'TABLES.DAT'), 'rb').read(), 0)

# ── lights already on at the start (Duke's premap.c) ─────────────────────
# A switch sprite drawn in its "on" picture (switch + 1) turns on the light
# switch effectors (SE 12) of its channel (SE hitag = the switch's lotag) as
# the level loads: each tic the sector's floor and ceiling shade and its
# walls' (wall hitag != 1) drop by 2 until the floor is at the effector's
# shade (actors.c). In E1L1 that is the theatre (channel 135, the
# auditorium and the rooms off it) and channel 141 -- without it the
# auditorium is drawn some 10 shades darker than DOS.
SWITCHES = (130, 132, 134, 136, 138, 140, 162, 164, 166, 168, 170, 712, 860, 862, 864, 1111, 1122, 1142)
lit_channels = {sp['lotag'] for sp in m['sprites'] if sp['picnum'] - 1 in SWITCHES}
# every SE 12 as spawn() sets it up (before any light comes on): its sector,
# channel, the shade it brings the lights to, the sector's own floor and
# ceiling shade (t[1], t[2]: "lights going off" puts them back, the walls to
# t[1]), its state (2 on, 0 off) and the walls it changes (hitag != 1)
se12 = []
for sp in m['sprites']:
    if sp['picnum'] == 1 and sp['lotag'] == 12:
        sec = m['sectors'][sp['sectnum']]
        se12.append((sp['sectnum'], sp['hitag'], sp['shade'], sec['floorshade'], sec['ceilingshade'],
                     2 if sp['hitag'] in lit_channels else 0,
                     [k for k in range(sec['wallptr'], sec['wallptr'] + sec['wallnum']) if m['walls'][k]['hitag'] != 1]))
light_hitags = {e[1] for e in se12}
for sp in m['sprites']:
    if sp['picnum'] == 1 and sp['lotag'] == 12 and sp['hitag'] in lit_channels:
        sec = m['sectors'][sp['sectnum']]
        while sec['floorshade'] > sp['shade']:
            sec['floorshade'] -= 2
            sec['ceilingshade'] -= 2
            for k in range(sec['wallptr'], sec['wallptr'] + sec['wallnum']):
                if m['walls'][k]['hitag'] != 1:
                    m['walls'][k]['shade'] -= 2


def log2up(n):
    k = 0
    while (1 << k) < n:
        k += 1
    return k


def rgb16(pal6):
    out = bytearray()
    for i in range(256):
        r, g, b = (min(255, v * 255 // 63) for v in pal6[i * 3:i * 3 + 3])
        out += struct.pack('>H', (r >> 3) << 11 | (b >> 3) << 6 | (g >> 2))
    return bytes(out)


# ── the pictures ──────────────────────────────────────────────────────────
used = set()
for s in m['sectors']:
    used.add(s['ceilingpicnum'])
    used.add(s['floorpicnum'])
for w in m['walls']:
    used.add(w['picnum'])
    used.add(w['overpicnum'])
used = sorted(p for p in used if p in tiles and tiles[p].w > 0)

store = bytearray()
table = bytearray(MAXPIC * 8)
rows = [min(31, 4 * L) for L in range(LEVELS)]
WALL_LEVELS = 4                        # (lv4) walls and flats: 4 shade copies (rows 0 9 18 27); sprites keep 8
rows4 = [0, 8, 16, 24]                 # (shade8) copy L at shade 8L, as L = shade >> 3 picks: a surface its own shade or up to 7 brighter, never darker (was 0 9 18 27)


def pack_tile(w, h, column, levels=LEVELS, masked=False):
    """column(c) -> h bytes; returns (offset in store, log2w, log2h).
    masked (sprites): colour 255 stays 255 (see-through) in every shade copy,
    and nothing else becomes 255."""
    lw, lh = log2up(w), log2up(h)
    W, H = 1 << lw, 1 << lh
    if masked:                         # sprites: u stays below w (gpu_s.s), no wrap to pad for
        W = w
        H = h                          # (pack) nor rows: v stops at h - 1; columns at their real height
        lh = 2 if levels == 1 else 0   # (pack) the sprites' SP_LH: column = ((u << 2 | level) >> SP_LH) * h
    off = len(store)
    for c in range(W):
        col = column(c % w)
        col = bytes(col[r % h] for r in range(H))
        for L in range(levels):
            r = rows4[L] if levels == WALL_LEVELS else rows[L]
            sh = shades[r * 256:(r + 1) * 256]
            out = col.translate(sh)
            if masked:
                out = bytes(255 if s == 255 else (254 if v == 255 else v) for s, v in zip(col, out))
            store.extend(out)
    return off, lw, lh


entries = {}
for p in used:
    t = tiles[p]
    entries[p] = pack_tile(t.w, t.h, lambda c, t=t: t.pix[c * t.h:(c + 1) * t.h], levels=WALL_LEVELS)

# the sky: the 8 sections side by side in one picture
st = [tiles[SKY + k] for k in SKY_OFF]
sw, sh_ = st[0].w, st[0].h
# only its first 256 rows: the view reaches rows ~50 .. 250 of its 300
# (sky_v0 is 50 .. 83 texels, 200 rows of 0.83), so 256 is the stride
SKY_ROWS = 256
sky_entry = pack_tile(sw * 8, SKY_ROWS, lambda c: st[c // sw].pix[(c % sw) * sh_:(c % sw) * sh_ + SKY_ROWS], 1)
sky_h = sh_

# ── the sprites (the rooftop's for now, and Duke's crashed car-ship) ──────
# Build's rules (engine.c drawsprite): a face sprite is w * xrepeat / 5 wide
# (the 4:5 correction for VGA's tall pixels), a wall sprite w * xrepeat / 4
# along (sin a, -cos a); both h * yrepeat * 4 tall in z units, their bottom
# at z - yoff * yrepeat * 4 (cstat 128: centred on z). Effectors, sound
# markers and player starts (picnum < 11, APLAYER) are never drawn.
DUKECAR, APLAYER = 2491, 1405
SEENINE, FANSPRITE = 1247, 407
SPRITE_RANGE = 10000      # (9000 left out fence 573, the panel right of the roof's east corner)
sx0, sy0 = m['start'][0], m['start'][1]
# Items to pick up (anywhere in the level) and the cracked walls an
# explosion opens; the roof's shotgun is left out (by request).
PICKUPS = {21: 'FIRSTGUNSPRITE', 22: 'CHAINGUNSPRITE', 23: 'RPGSPRITE', 28: 'SHOTGUNSPRITE', 40: 'AMMO',
         49: 'SHOTGUNAMMO', 44: 'RPGAMMO', 47: 'HBOMBAMMO', 41: 'BATTERYAMMO', 52: 'SIXPAK', 51: 'COLA',
         100: 'ATOMICHEALTH', 53: 'FIRSTAID', 55: 'STEROIDS', 54: 'SHIELD', 57: 'JETPACK',
         1348: 'HOLODUKE', 60: 'ACCESSCARD', 26: 'HEAVYHBOMB', 59: 'HEATSENSOR'}   # (inv) night vision too
CRACKS = (546, 547, 548, 549)
SHOTGUNSPRITE = 28


def drawable(s):
    return (s['picnum'] >= 11 and s['picnum'] != APLAYER and not (s['cstat'] & 0x8000)
            and (s['cstat'] & 48) in (0, 16) and s['picnum'] in tiles and tiles[s['picnum']].w > 0
            and s['xrepeat'] > 0 and s['yrepeat'] > 0)


def is_light_switch(s):
    """a switch sprite (either picture): C flips it and works its channel (lotag):
    lights (SE 12), activators. (The name is from when only light switches were in.)"""
    return (s['picnum'] in SWITCHES or s['picnum'] - 1 in SWITCHES) and s['lotag'] > 0


ACCESS_SWITCHES = (130, 131, 170, 171)


def near_start(s):
    return abs(s['x'] - sx0) < SPRITE_RANGE and abs(s['y'] - sy0) < SPRITE_RANGE


# (deco) every decoration in the level now (4 shade copies made the room),
# the enemies left for their own change (they need their views)
ENEMY_PICS = {1680, 1682, 1715, 1725, 1744, 2000, 2001, 2045}
# (enemy) the troopers (standing, crouching) and pig cops, standing still:
# the ones Duke spawns at "Let's Rock" (lotag <= 2); each drawn with its 5
# views (duke.c picks one by the angle it is seen from); the STAYPUT ones
# are their base actor's pictures
ENEMY_BASE = {1680: 1680, 1682: 1680, 1744: 1744, 2000: 2000, 2001: 2000,
              1725: 1720}               # (fly) LIZTROOPJETPACK: ATROOPJETPACK's pictures (LIZTROOP + 40)
spr_sel = [s for s in m['sprites'] if drawable(s)
           and not (s['picnum'] == SHOTGUNSPRITE and near_start(s))
           and (s['picnum'] not in ENEMY_PICS or (s['picnum'] in ENEMY_BASE and s['lotag'] <= 4))]   # (skill) all of them: duke.c
# leaves out the ones above the skill picked (game.c spawn: lotag > player_skill), from the lotag kept in their record
# (glass) masked walls -- GLASS (503) and MASKWALL2 (913) -- as two-sided wall
# sprites over the opening (our walls draw no masked texture: a portal); one
# per wall pair, at the wall's middle, a tile across, floor to ceiling of the
# opening; the wall's shade. duke.c glass_hit takes the GLASS one away.
import math as _m
for _si, _sec in enumerate(m['sectors']):
    for _k in range(_sec['wallptr'], _sec['wallptr'] + _sec['wallnum']):
        _w = m['walls'][_k]
        if not (_w['cstat'] & 16) or _w['overpicnum'] not in (503, 913) or _w['nextwall'] < _k:
            continue
        _w2 = m['walls'][_w['point2']]
        _ns = m['sectors'][_w['nextsector']]
        _t = tiles[_w['overpicnum']]
        _dx, _dy = _w2['x'] - _w['x'], _w2['y'] - _w['y']
        _len = _m.hypot(_dx, _dy)
        _top, _bot = max(_sec['ceilingz'], _ns['ceilingz']), min(_sec['floorz'], _ns['floorz'])
        _a = (int(round(_m.atan2(_dy, _dx) * 1024 / _m.pi)) + 512) & 2047
        spr_sel.append(dict(picnum=_w['overpicnum'], cstat=16 | (4 if _w['cstat'] & 8 else 0),
                            xrepeat=max(1, min(255, int(round(_len * 4 / _t.w)))),
                            yrepeat=max(1, min(255, int(round((_bot - _top) / (_t.h * 4))))),
                            x=(_w['x'] + _w2['x']) // 2, y=(_w['y'] + _w2['y']) // 2, z=_bot, ang=_a, sectnum=_si,
                            xoffset=-(((_t.anm >> 8) & 255) ^ 128) + 128, yoffset=-(((_t.anm >> 16) & 255) ^ 128) + 128,
                            shade=min(_w['shade'], m['walls'][_w['nextwall']]['shade']), pal=0, lotag=0, hitag=0, owner=-1))
        print('glass: wall %d %s, %d x %d' % (_k, _w['overpicnum'], spr_sel[-1]['xrepeat'], spr_sel[-1]['yrepeat']))
# the roof's first (the order ref.c and duke.c both hand the GPU on frame 1)
spr_sel.sort(key=lambda s: 0 if (near_start(s) or s['picnum'] == DUKECAR) else 1)
spr_entry = {}
FULLBRIGHT = set(PICKUPS) - {p for p in PICKUPS if any(near_start(s) and s['picnum'] == p for s in spr_sel)}
_pk = {}                                   # (enemy) one copy of a picture packed for sprites, however used


# (walk) the enemies' pictures at half width (every other column): on the
# 160-column screen a texel column is two Duke columns anyway; the cartridge
# then has room for their walking frames. Their size in the world is kept
# (duke.c set_pic: D_PICS lv bit 7 = half width)
HALF = set(range(1680, 1760)) | set(range(2000, 2070)) | {573, 615, 950}   # (break) the broken urinal, toilet, hydrant too


def tex_w(p):
    return (tiles[p].w + 1) // 2 if p in HALF else tiles[p].w


def pack_spr(p, lv):
    if (p, lv) not in _pk:
        t = tiles[p]
        if p in HALF:
            _pk[(p, lv)] = pack_tile(tex_w(p), t.h, lambda c, t=t: t.pix[2 * c * t.h:(2 * c + 1) * t.h], levels=lv, masked=True)
        else:
            _pk[(p, lv)] = pack_tile(t.w, t.h, lambda c, t=t: t.pix[c * t.h:(c + 1) * t.h], levels=lv, masked=True)
    return _pk[(p, lv)]


for p in sorted(set(ENEMY_BASE.get(s['picnum'], s['picnum']) for s in spr_sel)):
    t = tiles[p]
    # items away from the roof: one shade copy (the cartridge is nearly full)
    lv = 1 if p in FULLBRIGHT else LEVELS  # ((jet5) the jetpack trooper shaded again: there is room)
    spr_entry[p] = pack_spr(p, lv) + (lv,)


# (halffade) half Duke's distance fade: every sector's fade factor (visibility + 16, what the GPU, ref.c
# and the sprite records use) times 1/2; the room's own shade (switches) stays
for _sec in m['sectors']:
    _f = (_sec['visibility'] + 16) & 255
    _sec['visibility'] = (_f * 1 // 2 - 16) & 255


def s8(v):
    return v - 256 if v > 127 else v


NEONS = (925, 926, 1007, 1008, 1009, 1046)
BULLETHOLE = 952


def duke_shade(s):
    """The shade Duke draws a sprite with (game.c animatesprites): cracks and
    bullet holes 16, neon signs and wall-aligned sprites their own, the rest
    their sector's floor shade (its ceiling's under a sky)."""
    if s['picnum'] in CRACKS or s['picnum'] == BULLETHOLE:
        return 16
    if s['picnum'] in NEONS or s['cstat'] & 16:
        return s['shade']
    sec = m['sectors'][s['sectnum']]
    l = sec['ceilingshade'] if sec['ceilingstat'] & 1 else sec['floorshade']
    return max(-127, min(127, l))


spr_recs = []
for s in spr_sel:
    t = tiles[ENEMY_BASE.get(s['picnum'], s['picnum'])]
    cs = s['cstat']
    xoff = s8((t.anm >> 8) & 255) + s['xoffset']
    yoff = s8((t.anm >> 16) & 255) + s['yoffset']
    wall = (cs & 48) == 16
    if wall and cs & 4:
        xoff = -xoff
    if wall and cs & 8:
        yoff = -yoff
    sz = s['z']
    _sec = m['sectors'][s['sectnum']]
    if s['picnum'] in ENEMY_BASE and s['picnum'] != 1725 and not (_sec['floorstat'] & 2):
        sz = max(sz, _sec['floorz'])       # (fly) Duke's enemies fall to their floor (a pig cop is placed 52 up)
    zbot = sz - yoff * s['yrepeat'] * 4
    if cs & 128:
        zbot += t.h * s['yrepeat'] * 2 + ((s['yrepeat'] * 2) if t.h & 1 else 0)
    ztop = zbot - t.h * s['yrepeat'] * 4
    if wall:
        width = t.w * s['xrepeat'] // 4
        left = -((t.w // 2 + xoff) * s['xrepeat']) // 4
        a = s['ang'] & 2047
        axx, axy = sintab[a], -sintab[(a + 512) & 2047]   # (sin a, -cos a)
    else:
        width = t.w * s['xrepeat'] // 5
        k = -xoff if cs & 4 else xoff
        left = -((t.w // 2 + k) * s['xrepeat']) // 5
        axx = axy = 0
    flags = (1 if wall else 0) | (2 if cs & 4 else 0) | (4 if (wall and cs & 64) else 0) | (8 if cs & 8 else 0)
    vis = m['sectors'][s['sectnum']]['visibility']
    off, lw, lh, lv = spr_entry[ENEMY_BASE.get(s['picnum'], s['picnum'])]
    shade, visb = duke_shade(s), (vis + 16) & 255
    if lv == 1:                            # full-bright: level 0 always (duke.c set_pic)
        shade, visb = 0, 0                 # (pack) level 0; lh is already 2: (u << 2) >> 2 = u
    if s['picnum'] == DUKECAR:             # the car-ship flies: its heading where a face sprite has no axis
        axx, axy = sintab[(s['ang'] + 512) & 2047], sintab[s['ang'] & 2047]
    # game bits (engine.h SP_CST): 1 bullets hit it, 2 centred on z, 4 hidden
    # (logic only), 8 blocks Duke -- as Duke's spawn() sets them
    cst = (2 if cs & 128 else 0)
    if s['picnum'] == SEENINE:
        cst |= 4 if s['xrepeat'] <= 8 else 1
    if s['picnum'] == FANSPRITE:
        cst |= 1 | 8
    if s['picnum'] in PICKUPS:
        cst |= 16                          # Duke picks it up
    if s['picnum'] in CRACKS and s['hitag']:
        cst |= 32                          # an explosion opens it
    if is_light_switch(s):
        cst |= 64                          # C flips it: its channel's lights and activators
        if s['picnum'] in ACCESS_SWITCHES:
            cst |= 128                     # ... once Duke has the access card
    lot = s['lotag']
    if s['picnum'] == 1741:                # (toilet) LIZTROOPONTOILET: bullets stop at it
        cst |= 1
    if s['picnum'] in ENEMY_BASE:          # (enemy) bullets stop at it; its lotag field: its angle
        cst |= 1
        lot = (s['ang'] & 2047) | (min(s['lotag'], 7) << 12)   # (skill) the lowest skill it is in, over the angle
    spr_recs.append(struct.pack('>iiiiIBBbBhhhhhhhhhhhBB',
                                s['x'], s['y'], ztop, zbot, off, lh, flags, shade, visb,
                                tex_w(ENEMY_BASE.get(s['picnum'], s['picnum'])), t.h, left, width, s['sectnum'], axx, axy, s['yrepeat'],
                                s['picnum'], lot, s['hitag'], min(255, s['xrepeat']), cst))
spr_blob = struct.pack('>I', len(spr_recs)) + b''.join(spr_recs)

# ── pictures the game switches sprites to (duke.c PIC_*) ─────────────────
# EXPLOSION2's 20 frames are full-bright: one shade copy each (duke.c draws
# them at level 0 with SP_LH = log2h - 3, so (u << 3) << (lh - 3) = u << lh);
# FANSPRITEBROKE keeps all 8.
EXPLOSION2, FANSPRITEBROKE, SEENINEDEAD = 1890, 411, 1248
# (every other EXPLOSION2 frame, each shown twice as long, and the dead
# canister's two frames full-bright too: the cartridge is nearly full)
RPG = 2605                             # the rocket in flight (its front view)
game_pics = [(EXPLOSION2 + 2 * k, 1) for k in range(10)] + [(FANSPRITEBROKE, LEVELS), (SEENINEDEAD, 1), (SEENINEDEAD + 1, 1),
                                                            (RPG, 1)]
# (fan) the vent fan's other three frames (FANSPRITE's picanm: 3 + 1 frames,
# forward), all 8 shade copies as its first: duke.c PIC_FAN = 14
game_pics += [(FANSPRITE + 1 + k, LEVELS) for k in range(3)]
game_pics += [(26, LEVELS)]                # (weap) HEAVYHBOMB, thrown: duke.c PIC_BOMB = 17
game_pics += [(b + k, LEVELS) for b in (1680, 1744, 2000) for k in range(5)]   # (enemy) PIC_ENEMY = 18: 5 views each
game_pics += [(2533, LEVELS), (2534, LEVELS), (2535, LEVELS)]   # (shells) SHELL, SHELL + 1, SHOTGUNSHELL: PIC_SHELL = 33
# the light switches' two pictures each (duke.c PIC_SW + 2k + on)
sw_bases = sorted({s['picnum'] - (s['picnum'] - 1 in SWITCHES) for s in spr_sel if is_light_switch(s)})
PIC_SW = len(game_pics)
for b in sw_bases:
    game_pics += [(b, LEVELS), (b + 1, LEVELS)]
# (ai) the enemies' other pictures, last (duke.c en_pics = the count - 26):
# shooting (trooper ATROOPSHOOT, crouching trooper ATROOPDUCKSHOOT's second
# frame, pig cop APIGSHOOT's second; 5 views each), dying (one view,
# full-bright: brief) and dead
game_pics += [(1715 + k, LEVELS) for k in range(5)] + [(1749 + k, LEVELS) for k in range(5)] + \
             [(2035 + k, LEVELS) for k in range(5)]
game_pics += [(1730 + k, 1) for k in range(4)] + [(1734, LEVELS)]
game_pics += [(2055 + k, 1) for k in range(5)] + [(2060, LEVELS)]
# (walk) walking frames 1-3 (ATROOPWALKING, APIGWALK: 4 frames, frame 0 the
# standing picture), 5 views each: trooper, then pig cop (duke.c en_pics + 26)
game_pics += [(b + 5 * f + v, LEVELS) for b in (1680, 2000) for f in (1, 2, 3) for v in range(5)]
# (break) what Duke's shots leave of a urinal, a toilet, a fire hydrant
# (STALLBROKE, TOILETBROKE, BROKEFIREHYDRENT): the very last (duke.c br_pics
# = jt_pics - 3; the AI's come just before)
game_pics += [(573, LEVELS), (615, LEVELS), (950, LEVELS), (596, LEVELS)]   # (grate) + BGRATE1
# (fly) the jetpack trooper (ATROOPJETPACK, its front view only, full-bright: 5 KB left), the very
# last (duke.c jt_pics = the count - 1; the broken ones just before)
game_pics += [(1720 + k, LEVELS) for k in range(5)]   # (jet5) its 5 views, shaded
game_pics += [(921 + k, LEVELS) for k in range(4)]    # (spray) TOILETWATER's 4 frames (duke.c sp_pics)
game_pics += [(1031 + k, 1) for k in range(3)]        # (glass) GLASSPIECES' 3, full-bright (duke.c gl_pics)
game_pics += [(1738 + k, LEVELS) for k in range(3)]   # (suffer) ATROOPSUFFERDEAD 58, ATROOPSUFFERING 59-60 (one view) (duke.c sf_pics)
# (anim) FIRE's 14 frames (GAME.CON FIRE_FRAMES: 2270-2283, FIRE2 shows them too) and ATOMICHEALTH's 16
# (picanm: 100-115), full-bright, the very last (duke.c an_pics: fire first)
game_pics += [(2270 + k, 1) for k in range(14)] + [(100 + k, 1) for k in range(16)]
# (nuke) NUKEBUTTON + 1 .. + 3 (actors.c: lit at 8 and 16 tics, pushed in as the fist lands), full-bright, the very last (duke.c nb_pics)
game_pics += [(143 + k, 1) for k in range(3)]
assert 503 in entries, 'GLASS (503) keeps its number in the wall records (duke.c glass_hit)'
pics_b = struct.pack('>I', len(game_pics))
for p, lv in game_pics:
    t = tiles[p]
    off, lw, lh = pack_spr(p, lv)
    pics_b += struct.pack('>IBBhhbb', DATA_BASE + off, lh, lv | (0x80 if p in HALF else 0), t.w, t.h,
                          s8((t.anm >> 8) & 255), s8((t.anm >> 16) & 255))

# ── sector effects: transporters (SE 7) and explosive sectors (SE 13) ─────
se = [sp for sp in m['sprites'] if sp['picnum'] == 1]
tele_b = bytearray()
ntele = 0
for a in se:
    if a['lotag'] != 7:
        continue
    for b in se:
        if b is not a and b['lotag'] == 7 and b['hitag'] == a['hitag']:
            tele_b += struct.pack('>hhiiihhiii', a['sectnum'], 0, a['x'], a['y'], a['z'],
                                  b['sectnum'], 0, b['x'], b['y'], b['z'])
            ntele += 1
tele_b = struct.pack('>I', ntele) + bytes(tele_b)
se13_b = bytearray()
nse13 = 0
for a in se:
    if a['lotag'] != 13:
        continue
    sec = m['sectors'][a['sectnum']]
    owner = 1 if abs(sec['ceilingz'] - a['z']) < abs(sec['floorz'] - a['z']) else 0
    # duke.c: at the start the ceiling (owner) or floor goes to the effector's
    # z; the explosion with the same hitag takes it back (ang 512 only)
    # (ang != 512: ceiling and floor both shut at z; the blast puts the
    # ceiling straight back and moves the floor back to its own)
    if a['ang'] != 512:
        owner = 0
    se13_b += struct.pack('>hhhhiii', a['sectnum'], a['hitag'], owner, a['ang'], a['z'],
                          sec['ceilingz'] if owner else sec['floorz'], sec['ceilingz'])
    nse13 += 1
se13_b = struct.pack('>I', nse13) + bytes(se13_b)
assert all(len(r) == 48 for r in spr_recs)

fallback = entries[used[0]]
for p in range(MAXPIC):
    off, lw, lh = entries.get(p, fallback)
    struct.pack_into('>IBBBB', table, p * 8, DATA_BASE + off, lw, lh, 0, 0)


# ── the map ───────────────────────────────────────────────────────────────
S, Wl = m['sectors'], m['walls']
sect_of = [0] * len(Wl)
for i, s in enumerate(S):
    for k in range(s['wallptr'], s['wallptr'] + s['wallnum']):
        sect_of[k] = i


def isqrt(n):
    return int(n ** 0.5)


def unit(dx, dy):
    l = (dx * dx + dy * dy) ** 0.5 or 1.0
    return dx / l, dy / l


def slope_off(sec, x, y, heinum):
    """getzsofslope's offset of a sloped plane at (x, y)."""
    w = Wl[sec['wallptr']]
    w2 = Wl[w['point2']]
    dx, dy = w2['x'] - w['x'], w2['y'] - w['y']
    i = isqrt(dx * dx + dy * dy) << 5
    if i == 0:
        return 0
    j = (dx * (y - w['y']) - dy * (x - w['x'])) >> 3
    return int(heinum * j / i)


def plane_frame(sec, stat):
    """Texture axes U, V (unit vectors) and origin for a floor or ceiling
    (Build's ceilscan: bit 6 relative to the first wall, 4 swap, 16/32 flip)."""
    if stat & 64:
        w = Wl[sec['wallptr']]
        w2 = Wl[w['point2']]
        ex, ey = unit(w2['x'] - w['x'], w2['y'] - w['y'])
        U, V, O = (ex, ey), (-ey, ex), (w['x'], w['y'])
    else:
        U, V, O = (1.0, 0.0), (0.0, -1.0), (0, 0)   # (basin) Build: u = x, v = -y (florscan ypanning = -posy); was +y, mirrored
    if stat & 4:
        U, V = V, U
    if stat & 16:
        U = (-U[0], -U[1])
    if stat & 32:
        V = (-V[0], -V[1])
    q = lambda v: max(-32767, min(32767, int(round(v * 16384))))
    return struct.pack('>hhhhii', q(U[0]), q(U[1]), q(V[0]), q(V[1]), O[0], O[1])


def picnum(p):
    return p if p in entries else used[0]


sectb = bytearray()
for s in S:
    rec = struct.pack('>hhiihhbbBBhhBBBB',
                      s['wallptr'], s['wallnum'], s['ceilingz'], s['floorz'],
                      picnum(s['ceilingpicnum']), picnum(s['floorpicnum']),
                      s['ceilingshade'], s['floorshade'], s['ceilingstat'] & 255, s['floorstat'] & 255,
                      s['lotag'], s['hitag'], s['visibility'], s['ceilingpal'], s['floorpal'], 0)
    rec += struct.pack('>hh', s['ceilingheinum'] if s['ceilingstat'] & 2 else 0,
                       s['floorheinum'] if s['floorstat'] & 2 else 0)
    rec += plane_frame(s, s['ceilingstat']) + plane_frame(s, s['floorstat'])
    rec += struct.pack('>BBBB', s['ceilingxpanning'], s['ceilingypanning'],
                       s['floorxpanning'], s['floorypanning'])
    assert len(rec) == 68, len(rec)
    # bytes 68-87: the game's (doors); 88, 92: the nearest and farthest of the
    # sector's corners from its first wall's line, for T to keep a slope's
    # sample point (the camera) inside the sector
    w0 = Wl[s['wallptr']]
    ex, ey = unit(Wl[w0['point2']]['x'] - w0['x'], Wl[w0['point2']]['y'] - w0['y'])
    ds = [int(round((w['x'] - w0['x']) * -ey + (w['y'] - w0['y']) * ex))
          for w in Wl[s['wallptr']:s['wallptr'] + s['wallnum']]]
    sectb += rec + bytes(88 - len(rec)) + struct.pack('>ii', min(ds), max(ds)) + bytes(SECT_SIZE - 96)

wallb = bytearray()
slopeb = bytearray()
for i, w in enumerate(Wl):
    w2 = Wl[w['point2']]
    dx, dy = w2['x'] - w['x'], w2['y'] - w['y']
    ux, uy = unit(dx, dy)
    nx, ny = -uy, ux                       # towards the sector's inside
    q = lambda v: max(-32767, min(32767, int(round(v * 16384))))
    rec = struct.pack('>iihhhhhhbBBBBBhhh',
                      w['x'], w['y'], w['point2'], w['nextwall'], w['nextsector'], w['cstat'],
                      picnum(w['picnum']), picnum(w['overpicnum']),
                      w['shade'], w['pal'], w['xrepeat'], w['yrepeat'], w['xpanning'], w['ypanning'],
                      q(nx), q(ny), sect_of[i])
    assert len(rec) == 32
    wallb += rec
    sec = S[sect_of[i]]
    co = slope_off(sec, w['x'], w['y'], sec['ceilingheinum']) if sec['ceilingstat'] & 2 else 0
    fo = slope_off(sec, w['x'], w['y'], sec['floorheinum']) if sec['floorstat'] & 2 else 0
    slopeb += struct.pack('>ii', co, fo)

# (weap) the weapons in Duke's hands, row by row for the object processor:
# each frame composed from Duke's own parts as player.c displayweapon draws
# them (myospal x, y: the tile's centre + picanm offset lands there), at rest
# (weapon_xoffset 12, gun_pos 80, no sway); every other column (the screen's
# pixels are two wide); Build's see-through 255 -> 0 (the OP's), black 0 -> a
# near-black index. Each frame keeps where it goes on our screen: (x - 26) / 2,
# y - 31 from Duke's 320 x 200 (fitted to where the pistol and RPG sat).
# duke.c GF_* are these frames' numbers.
black = min((i for i in range(1, 255)), key=lambda i: sum(pal[i * 3:i * 3 + 3]))
FIRSTGUN, RPGGUN, KNEE, SHOTGUN, CHAINGUN, HANDTHROW, HANDREMOTE = 2524, 2544, 2521, 2613, 2536, 2573, 2570
GUN_FRAMES = [
    [(FIRSTGUN, 195, 164)], [(FIRSTGUN + 1, 195, 164)], [(FIRSTGUN + 2, 192, 164)],      # 0-2 the pistol (kb 0, 1, 2)
    [(RPGGUN, 176, 96)], [(RPGGUN + 1, 176, 96), (RPGGUN, 176, 96)],                      # 3-4 the RPG, firing
    [(KNEE, 232, 170)], [(KNEE + 1, 172, 134)],                                           # 5-6 the kick
    [(SHOTGUN, 150, 122)],                                                                # 7 the shotgun
    [(SHOTGUN + 2, 172, 121), (SHOTGUN, 150, 122)],                                       # 8 firing (kb 1-2)
    [(SHOTGUN + 2, 202, 154), (SHOTGUN + 3, 182, 180)],                                   # 9 kb 3-4
    [(SHOTGUN + 3, 162, 140)],                                                            # 10 kb 5, 9-12
    [(SHOTGUN + 4, 202, 130)],                                                            # 11 the pump: kb 13-15
    [(SHOTGUN + 5, 238, 116)],                                                            # 12 kb 16-19, 24-27
    [(SHOTGUN + 6, 244, 116)],                                                            # 13 kb 20-23
    [(SHOTGUN + 4, 192, 126)],                                                            # 14 kb 28-30
    [(CHAINGUN, 180, 180), (CHAINGUN + 1, 190, 153)],                                     # 15 the chaingun
    [(CHAINGUN, 180, 178), (CHAINGUN + 5, 170, 127), (CHAINGUN + 2, 190, 153)],           # 16 firing
    [(CHAINGUN, 180, 179), (CHAINGUN + 3, 190, 153)],                                     # 17 firing, the other barrels
    [(HANDTHROW, 202, 180)], [(HANDTHROW + 1, 202, 170)], [(HANDTHROW + 2, 202, 170)],    # 18-20 a pipe bomb, thrown
    [(HANDREMOTE, 102, 178)], [(HANDREMOTE + 1, 102, 178)], [(HANDREMOTE + 2, 102, 178)], # 21-23 the detonator
    [],                                                                                   # 24 nothing (the kick at rest)
    # (reload) the pistol's reload, every 12 shots (displayweapon's kb 5-26; its
    # coordinates there leave out weapon_xoffset; the clip falls below our view)
    # (rlfix) 40 to the left of Duke's places: his reload coordinates leave
    # out weapon_xoffset, and on our view (Duke's x 26 .. 346) the arm ran off
    # the right edge; now the hand stays in view, centred like the pistol
    [(FIRSTGUN + 4, 174, 150)],                                                           # 25 kb 5-9
    [(FIRSTGUN + 5, 184, 140)],                                                           # 26 kb 10-19
    [(FIRSTGUN + 8, 144, 155), (FIRSTGUN + 5, 184, 130)],                                 # 27 kb 20-22
    [(FIRSTGUN + 8, 124, 165), (FIRSTGUN + 5, 184, 140)],                                 # 28 kb 23-24
    [(FIRSTGUN + 5, 164, 155)],                                                           # 29 kb 25-26
    [(2523, 160, 100)],                                                                   # 30 (aim) CROSSHAIR
    # (card) Duke's hand with the access card (player.c displayweapon,
    # access_incs): HANDHOLDINGACCESS in the card's palette (21, blue), drawn
    # at access_y 0 (170, 266: below the screen); duke.c adds access_y (x / 4)
    # as it rises and falls. (Duke's two pushing frames, HANDHOLDINGLASER + 1,
    # + 2, would not fit: 16 KB left.) Rows that never show are cut off.
    [(2568, 170, 266, 21)],                                                               # 31
    [(2564, 170, 266)], [(2565, 170, 266)],                                               # 32-33 (card3) HANDHOLDINGLASER + 1, + 2: pushing it in
    # (knuckle) CRACKKNUCKLES 2324-2327: Duke cracks his knuckles as a level
    # starts and after 777 idle tics (player.c animateknuckles: myospal(160,
    # 180, ..., orientation 4: mirrored left to right)); duke.c loads them at
    # KN_RAM ($1C0000). Rows below the view (and its 16-row bob) are cut off.
    [(2324, 160, 180, None, 1)], [(2325, 160, 180, None, 1)],                            # 34-35
    [(2326, 160, 180, None, 1)], [(2327, 160, 180, None, 1)],                            # 36-37
    # (nuke) FIST, as player.c animatefist draws it at fist_incs 0 (x 222, y 194 + sin(768) >> 9; zoom 1):
    # duke.c moves it by -fist_incs / 2 and the sine's change. Rows below the view are cut off.
    [(1640, 222, 194)],                                                                   # 38
]
gun = struct.pack('>I', len(GUN_FRAMES))
gunpix = bytearray()
for fi, parts in enumerate(GUN_FRAMES):
    boxes = []
    for part in parts:
        tn, x, y = part[:3]
        t = tiles[tn]
        if len(part) > 4 and part[4]:      # (knuckle) mirrored left to right (rotatesprite: angle 1024 + y-flip)
            t = types.SimpleNamespace(w=t.w, h=t.h, anm=t.anm & ~0xFF00 | ((-s8((t.anm >> 8) & 255)) & 255) << 8,
                                      pix=b''.join(t.pix[c * t.h:(c + 1) * t.h] for c in range(t.w - 1, -1, -1)))
        if len(part) > 3 and part[3] is not None:   # (card) in a palette (LOOKUP.DAT's remap)
            _lk = open(os.path.join(SRC, 'LOOKUP.DAT'), 'rb').read()
            _rm = [_lk[2 + i * 257:2 + i * 257 + 256] for i in range(_lk[0]) if _lk[1 + i * 257] == part[3]][0]
            t = types.SimpleNamespace(w=t.w, h=t.h, anm=t.anm, pix=bytes(v if v == 255 else _rm[v] for v in t.pix))
        xo, yo = s8((t.anm >> 8) & 255), s8((t.anm >> 16) & 255)
        boxes.append((t, x - (t.w // 2 + xo), y - (t.h // 2 + yo)))
    if not boxes:
        gun += struct.pack('>hhhhI', 8, 1, 0, 0, len(gunpix))
        gunpix += bytes(8)
        continue
    L = min(l for t, l, tp in boxes) & ~1
    T = min(tp for t, l, tp in boxes)
    R = max(l + t.w for t, l, tp in boxes)
    B = max(tp + t.h for t, l, tp in boxes)
    if fi == 38:                           # (fist) the fist down to its last drawn row (the tile's
        _t = boxes[0][0]                   # bottom rows are empty); duke.c keeps that row at or below
        B = boxes[0][2] + max(y for y in range(_t.h) if any(_t.pix[x * _t.h + y] != 255 for x in range(_t.w))) + 1
                                           # the status bar (Duke grows it 0.6x - 1.4x off his screen; it floated)
    if 31 <= fi <= 33:                     # (card) raised at most 108: Duke's rows from 197 + 108 never show
        B = min(B, 305)
    if fi >= 34:                           # (knuckle) the view's 166 rows from Duke's 31, + the bob's 16
        B = min(B, 31 + 166 + 16)
    cols, rows_ = (R - L + 1) // 2, B - T
    w8 = (cols + 7) & ~7
    ox, oy = L // 2, T - 31                # (aim) Duke's x 0 .. 320 onto our 160 columns: his centre on ours
    if 26 <= fi <= 29:                     # (look) the reload's arm reaches the view's right edge,
        ox = max(ox, 162 - cols)           # and every reload frame its bottom, as in Duke (whose
    if 25 <= fi <= 29:                     # arm runs off his screen): no arm ending in mid-air
        oy = max(oy, 168 - rows_)
    if fi == 30:                           # (aim) the crosshair: centred on column 80, row VIEW_MID (83)
        ox, oy = 80 - (cols + 1) // 2, 83 - rows_ // 2
    if fi not in (5, 6, 24, 30, 31, 32, 33) and fi < 34:   # (hand) every hand-held frame reaches 16 rows below the
        oy = max(oy, 166 + 16 - rows_)     # view: the walking bob lifts it up to 16 (duke.c sway_tic)
    gun += struct.pack('>hhhhI', w8, rows_, ox, oy, len(gunpix))
    for r in range(rows_):
        for c in range(w8):
            v = 255
            X, Y = L + 2 * c, T + r
            for t, l, tp in boxes:                 # later parts on top
                if l <= X < l + t.w and tp <= Y < tp + t.h:
                    q = t.pix[(X - l) * t.h + (Y - tp)]
                    if q != 255:
                        v = q
            gunpix.append(0 if v == 255 else (black if v == 0 else v))
gun += bytes(gunpix)
print('weapons: %d frames, %d bytes' % (len(GUN_FRAMES), len(gunpix)))
# (card3) $080000's area ends at $090000 (duke.c TH_RAM); the card's frames (31-33) go to $1A0000 (32 KB)
_fr = [struct.unpack_from('>hhhhI', gun, 4 + 12 * k) for k in range(len(GUN_FRAMES))]
_main = sum((w * h + 15) & ~15 for w, h, _, _, _ in _fr[:31])
_knb = sum((w * h + 15) & ~15 for w, h, _, _, _ in _fr[34:38])   # (knuckle) at $1C0000 (duke.c KN_RAM)
_kn3 = sum((w * h + 15) & ~15 for w, h, _, _, _ in _fr[34:37])   # (skycache) 34-36 at $1B2000, 37 and the fist at $09B000
_kn2 = sum((w * h + 15) & ~15 for w, h, _, _, _ in _fr[37:39])
assert 0x1B2000 + _kn3 <= 0x1BC900, 'knuckle frames 34-36 reach JV_CAM ($1BC900)'
assert 0x09B000 + _kn2 <= 0x0A0000, 'knuckle frame 37 and the fist reach RUNS ($0A0000)'
print('weapons: knuckles %d bytes at $1B2000, %d at $09B000' % (_kn3, _kn2))
_cardb = sum((w * h + 15) & ~15 for w, h, _, _, _ in _fr[31:34])
assert _main <= 0x30000 + 0x10000, 'the weapons outgrow $130000 .. $15FFFF + $080000 .. $08FFFF'
assert _cardb <= 0x8000, 'the card frames outgrow $1A0000 .. $1A7FFF'
print('weapons: %d bytes in $130000/$080000, card %d bytes at $1A0000' % (_main, _cardb))

# ── the status bar (BOTTOMSTATUSBAR at its full 320 columns: the DSP switches
# the screen to PWIDTH 4 for it) and the frame counter's glyphs (DIGITALNUM,
# 8 x 10) ──
BOTTOMSTATUSBAR, DIGITALNUM = 2462, 2472
t = tiles[BOTTOMSTATUSBAR]
sw = (t.w + 7) & ~7                    # whole phrases for the OP
assert t.w == 320, t.w
sbar_b = bytearray(struct.pack('>hh', sw, t.h))
for r in range(t.h):
    for c in range(sw):
        p = t.pix[c * t.h + r] if c < t.w else 255
        sbar_b.append(0 if p == 255 else p)
red = {}
for k in range(10):
    g = tiles[DIGITALNUM + k]
    for p in g.pix:
        if p != 255:
            red[p] = red.get(p, 0) + 1
red = max(red, key=red.get)
for k in range(11):
    for r in range(10):
        for c in range(8):
            if k == 10:                    # '.': a 3 x 2 dot at the bottom left
                p = red if (c < 3 and r >= 8) else 255
            else:
                g = tiles[DIGITALNUM + k]
                p = g.pix[c * g.h + r] if c < g.w and r < g.h else 255
            sbar_b.append(0 if p == 255 else p)
# (wlist) the weapon list's font (THREEBYFIVE: '0'-'9', ':', '/'), game.c
# weaponnum: first each glyph's left/top from the point Duke gives
# rotatesprite (centred: half its size plus its picanm offset), then 6 sets
# of 12 glyphs, 4 x 5, 0 = see-through: the numbers at shade 0, 12, 21
# (held now, held, not held) and the slot digit in palette 7 at 0, 2, 11
THREEBYFIVE = 3010
lk = open(os.path.join(SRC, 'LOOKUP.DAT'), 'rb').read()
pal7 = None
for i in range(lk[0]):
    if lk[1 + i * 257] == 7:
        pal7 = lk[2 + i * 257:2 + i * 257 + 256]
assert pal7 is not None
def sb(v):
    return v & 255
for k in range(12):
    g = tiles[THREEBYFIVE + k]
    xo, yo = (g.anm >> 8) & 255, (g.anm >> 16) & 255
    xo, yo = xo - 256 if xo > 127 else xo, yo - 256 if yo > 127 else yo
    sbar_b += bytes([sb(-((g.w >> 1) + xo)), sb(-((g.h >> 1) + yo))])
for remap, sh in ((None, 0), (None, 12), (None, 21), (pal7, 0), (pal7, 2), (pal7, 11)):
    for k in range(12):
        g = tiles[THREEBYFIVE + k]
        assert g.w <= 4 and g.h <= 5
        for r in range(5):
            for c in range(4):
                p = g.pix[c * g.h + r] if c < g.w and r < g.h else 255
                if p != 255:
                    if remap is not None:
                        p = remap[p]
                    p = shades[sh * 256 + p]
                    p = p or 1                 # (0 is see-through here)
                else:
                    p = 0
                sbar_b.append(p)
# (inv) the INV box (game.c coolgaugetext: the item's icon at 231, 179, "%",
# AUTO, ON / OFF in MINIFONT), one 36 x 19 patch of the bar for each item and
# state: firstaid, steroids, holoduke off / on, jetpack off / on, night
# vision off / on, scuba, boots. The percentage is drawn over it (THREEBYFIVE).
INV_X, INV_Y, INV_W, INV_H = 231, 179, 36, 19
MINIFONT = 3072
def lookup(n):
    for i in range(lk[0]):
        if lk[1 + i * 257] == n:
            return lk[2 + i * 257:2 + i * 257 + 256]
    raise KeyError(n)
def inv_patch(icon, words):
    pt = [[t.pix[(INV_X + c) * t.h + INV_Y - 166 + r] for c in range(INV_W)] for r in range(INV_H)]
    def put(tile, x0, y0, remap):
        g = tiles[tile]
        for c in range(g.w):
            for r in range(g.h):
                p = g.pix[c * g.h + r]
                x, y = x0 + c - INV_X, y0 + r - INV_Y
                if p != 255 and 0 <= x < INV_W and 0 <= y < INV_H:
                    pt[y][x] = remap[p] if remap else p
    put(icon, INV_X, INV_Y, None)
    for word, x, y, pl in words:
        for ch in word:
            put(MINIFONT + ord(ch) - ord('!'), x, y, lookup(pl) if pl else None)
            x += 4
    return bytes(0 if p == 255 else p for row in pt for p in row)
PCT, AUTO, ON, OFF = ('%', 262, 190, 6), ('AUTO', 249, 180, 2), ('ON', 258, 180, 0), ('OFF', 254, 180, 2)
for icon, words in ((2460, [PCT]), (2469, [PCT]), (2470, [PCT, OFF]), (2470, [PCT, ON]), (2467, [PCT, OFF]),
                    (2467, [PCT, ON]), (2461, [PCT, OFF]), (2461, [PCT, ON]), (2468, [PCT, AUTO]), (2463, [PCT, AUTO])):
    sbar_b += inv_patch(icon, words)
sbar_b = bytes(sbar_b)

x, y, z, ang, sect = m['start']
head = struct.pack('>iiihhhh', x, y, z, ang, sect, len(S), len(Wl))
sin_b = struct.pack('>2048h', *sintab)
sky = struct.pack('>IBBhh', DATA_BASE + sky_entry[0], sky_entry[1], sky_entry[2], sky_h, sw * 8)

# ── what sets things off: touchplates (a sector Duke steps into), activators
# (a lotag -> the sector it operates), and SE 31 lifts (the floor goes to the
# effector's z and back). 16 bytes each: kind, sect, lotag, hitag, z, z2
TOUCHPLATE, ACTIVATOR, ACTIVATORLOCKED = 3, 2, 4
trig = []
for sp in m['sprites']:
    if sp['picnum'] == ACTIVATORLOCKED:   # kind 4: its sector starts locked; the lotag unlocks / locks it
        trig.append(struct.pack('>hhhhii', 4, sp['sectnum'], sp['lotag'], sp['hitag'], sp['z'], 0))
    elif sp['picnum'] == TOUCHPLATE:
        trig.append(struct.pack('>hhhhii', 1, sp['sectnum'], sp['lotag'], sp['hitag'], sp['z'], 0))
    elif sp['picnum'] == ACTIVATOR:
        trig.append(struct.pack('>hhhhii', 2, sp['sectnum'], sp['lotag'], sp['hitag'], sp['z'], 0))
    elif sp['picnum'] == 1 and sp['lotag'] == 31:
        sec = m['sectors'][sp['sectnum']]
        trig.append(struct.pack('>hhhhii', 3, sp['sectnum'], sp['ang'], sp['hitag'], sp['z'], sec['floorz']))
for sp in m['sprites']:                    # (se32) kind 5: sector, ang, speed (its GPSPEED, else 256), shut z, open z
    if sp['picnum'] == 1 and sp['lotag'] == 32:
        spd = next((q['lotag'] for q in m['sprites'] if q['picnum'] == 10 and q['sectnum'] == sp['sectnum']), 256)
        trig.append(struct.pack('>hhhhii', 5, sp['sectnum'], sp['ang'], spd, sp['z'], se32_open[sp['sectnum']]))
trig_b = struct.pack('>I', len(trig)) + b''.join(trig)

light = [len(sw_bases)]
for k, b in enumerate(sw_bases):
    light += [b, PIC_SW + 2 * k]
light.append(len(se12))
for sect, hit, shade, t1, t2, st, walls in se12:
    light += [sect, hit, shade, t1, t2, st, len(walls)] + walls
light_b = struct.pack('>%dh' % len(light), *light)

# ── swinging doors (sector lotag 23 + SE 11) and doors that shut by
# themselves (SE 10). Per door (SE 11): its sector, channel (hitag: doors
# of one hitag swing together), direction (ang > 1024: 2, else -2; the first
# opening reverses it), SE 10's delay in its sector (0: none), the pivot, and
# per wall of the sector: the wall, its point's offset from the pivot (Duke's
# msx, msy) and the other walls that share that point (Build's dragpoint);
# then the walls whose normals change (moved walls and the walls ending at
# them). Then the ceiling doors (lotag 20) with an SE 10: sector, delay.
prev_wall = {}
for k, w in enumerate(Wl):
    prev_wall[w['point2']] = k


def drag_walls(p):
    out, t, cnt = [], p, len(Wl)
    while True:
        if Wl[t]['nextwall'] >= 0:
            t = Wl[Wl[t]['nextwall']]['point2']
            if t != p:
                out.append(t)
        else:
            t = p
            while True:
                lw = prev_wall[t]
                if Wl[lw]['nextwall'] >= 0:
                    t = Wl[lw]['nextwall']
                    if t != p:
                        out.append(t)
                else:
                    break
                cnt -= 1
                if t == p or cnt <= 0:
                    break
            break
        cnt -= 1
        if t == p or cnt <= 0:
            break
    return sorted(set(out))


se10_delay = {sp['sectnum']: sp['hitag'] for sp in m['sprites'] if sp['picnum'] == 1 and sp['lotag'] == 10}
swing = []
nswing = 0
for sp in m['sprites']:
    if not (sp['picnum'] == 1 and sp['lotag'] == 11):
        continue
    sec = S[sp['sectnum']]
    walls = list(range(sec['wallptr'], sec['wallptr'] + sec['wallnum']))
    rec = [sp['sectnum'], sp['hitag'], 2 if sp['ang'] > 1024 else -2,
           se10_delay.get(sp['sectnum'], 0) if (sec['lotag'] & 0xff) == 23 else 0,
           sp['x'], sp['y'], len(walls)]
    moved = set()
    for k in walls:
        d = drag_walls(k)
        rec += [k, Wl[k]['x'] - sp['x'], Wl[k]['y'] - sp['y'], len(d)] + d
        moved |= {k, *d}
    renorm = sorted(moved | {prev_wall[k] for k in moved})
    rec += [len(renorm)] + renorm
    swing += rec
    nswing += 1
cclose = [(i, se10_delay[i]) for i, sec in enumerate(S) if sec['lotag'] == 20 and i in se10_delay]
swing = [nswing] + swing + [len(cclose)] + [v for c in cclose for v in c]
swing_b = struct.pack('>%di' % len(swing), *swing)

# (bdoor) each swinging door's panel as a wall sprite, hidden while the door
# is shut. Turned, a door's sector leaves its slot (a stall door swings into
# the stall, a sector it has no portal to), and V gives each column of a
# visit to the nearest wall only: the doorway beats the door's own walls and
# the door vanished. duke.c shows the panel instead (turned with the door,
# two-sided, it blocks Duke) and flattens the door's sector to the room's
# heights. Lotag DOOR_PANEL marks it, hitag = the door's number (D_SWING order).
DOOR_PANEL = 0x7FFE
door_k = 0
for sp in m['sprites']:
    if not (sp['picnum'] == 1 and sp['lotag'] == 11):
        continue
    sec = S[sp['sectnum']]
    walls = list(range(sec['wallptr'], sec['wallptr'] + sec['wallnum']))
    ln = lambda k: ((Wl[Wl[k]['point2']]['x'] - Wl[k]['x']) ** 2 + (Wl[Wl[k]['point2']]['y'] - Wl[k]['y']) ** 2) ** 0.5
    w0 = max(walls, key=ln)
    a, b = Wl[w0], Wl[Wl[w0]['point2']]
    L = ln(w0)
    room = a['nextsector'] if a['nextsector'] >= 0 else sp['sectnum']
    rw = Wl[a['nextwall']] if a['nextwall'] >= 0 else a
    rs = S[room]
    cx = sum(Wl[k]['x'] for k in walls) // len(walls)
    cy = sum(Wl[k]['y'] for k in walls) // len(walls)
    up = (rs['ceilingz'], sec['ceilingz']) if sec['ceilingz'] > rs['ceilingz'] else None
    lo = (sec['floorz'], rs['floorz']) if sec['floorz'] < rs['floorz'] else None
    ztop = up[0] if up else (lo[0] if lo else sec['ceilingz'])
    zbot = lo[1] if lo else (up[1] if up else sec['floorz'])
    pic = rw['picnum'] if rw['picnum'] in entries else a['picnum']
    t = tiles[pic]
    if pic not in spr_entry:               # (lv4) a sprite's 8 copies (the wall's own has 4)
        spr_entry[pic] = pack_tile(t.w, t.h, lambda c, t=t: t.pix[c * t.h:(c + 1) * t.h], levels=LEVELS, masked=True) + (LEVELS,)
    off, lw, lh, _ = spr_entry[pic]
    yrep = max(1, min(255, (zbot - ztop) // (t.h * 4)))
    ztop = zbot - t.h * yrep * 4
    width = int(L)
    axx, axy = int((b['x'] - a['x']) * 16384 / L), int((b['y'] - a['y']) * 16384 / L)
    if pic == rw['picnum'] and rw is not a:   # (hinge) the room's wall runs b -> a: its texture that way (was mirrored: handle at the hinge)
        axx, axy = -axx, -axy
    if pic == rw['picnum'] and rw['cstat'] & 8:   # (dbldoor) Build's x-flip on that wall (one face of each double door has it)
        axx, axy = -axx, -axy
    spr_recs.append(struct.pack('>iiiiIBBbBhhhhhhhhhhhBB',
                                cx, cy, ztop, zbot, off, lh, 1, s8(rw['shade'] & 255), (rs['visibility'] + 16) & 255,
                                t.w, t.h, -(width // 2), width, room, axx, axy, yrep,
                                pic, DOOR_PANEL, door_k, 8, 4 | 8))
    door_k += 1
spr_blob = struct.pack('>I', len(spr_recs)) + b''.join(spr_recs)

# ── sliding doors (sector lotag 25 + SE 15) and stretching sectors (27 +
# SE 20: the auditorium's stage curtains). A sector's extra is 256 as the
# level loads (premap.c) unless a GPSPEED sprite sets it. SE 15: the whole
# sector slides 16 a tic along the SE's angle (reversed by each use) for
# extra >> 3 tics. SE 20: the sector's two points nearest the SE move 8 a
# tic along its angle until 64 * (extra >> 6). Longs:
#   n, (sect, hitag, ang, extra >> 3, pivot x, y, nwalls, (wall, dx, dy,
#       ndrag, drag...) each, nrenorm, renorm...) each;
#   n, (sect, ang, extra >> 6, 2, (wall, ndrag, drag...) x 2, nrenorm, renorm...) each
sect_extra = [256] * len(S)
for sp in m['sprites']:
    if sp['picnum'] == 10:                # GPSPEED
        sect_extra[sp['sectnum']] = sp['lotag']
slide = []
nsl = 0
for sp in m['sprites']:
    if not (sp['picnum'] == 1 and sp['lotag'] == 15):
        continue
    sec = S[sp['sectnum']]
    walls = list(range(sec['wallptr'], sec['wallptr'] + sec['wallnum']))
    rec = [sp['sectnum'], sp['hitag'], sp['ang'], sect_extra[sp['sectnum']] >> 3, sp['x'], sp['y'], len(walls)]
    moved = set()
    for k in walls:
        d = drag_walls(k)
        rec += [k, Wl[k]['x'] - sp['x'], Wl[k]['y'] - sp['y'], len(d)] + d
        moved |= {k, *d}
    renorm = sorted(moved | {prev_wall[k] for k in moved})
    slide += rec + [len(renorm)] + renorm
    nsl += 1
stretch = []
nst = 0
for sp in m['sprites']:
    if not (sp['picnum'] == 1 and (sp['lotag'] & 0xff) == 20):
        continue
    sec = S[sp['sectnum']]
    walls = list(range(sec['wallptr'], sec['wallptr'] + sec['wallnum']))
    dist = lambda k: ((Wl[k]['x'] - sp['x']) ** 2 + (Wl[k]['y'] - sp['y']) ** 2)
    t1 = min(walls, key=dist)              # Duke: the nearest point, then the next nearest
    t2 = min((k for k in walls if k != t1), key=dist)
    rec = [sp['sectnum'], sp['ang'], sect_extra[sp['sectnum']] >> 6, 2]
    moved = set()
    for k in (t1, t2):
        d = drag_walls(k)
        rec += [k, len(d)] + d
        moved |= {k, *d}
    renorm = sorted(moved | {prev_wall[k] for k in moved})
    stretch += rec + [len(renorm)] + renorm
    nst += 1
mover = [nsl] + slide + [nst] + stretch
# (elev) elevator platforms (sector lotag 16 / 17, sector.c operatesectors):
# n, (sector, speed a tic = extra x TICSPERFRAME 4) each
plat = []
for i, sec in enumerate(S):
    if (sec['lotag'] & 0xff) in (16, 17):
        plat += [i, sect_extra[i] * 4]
# (bright) Duke's brightness (Build setbrightness / britable): level i maps a
# colour j (0-63) to 63 (j / 63) ^ (8 / (i + 8)); our 8 levels are Build's 0, 2 .. 14
bright_b = bytes(min(63, int(round(63 * (j / 63.0) ** (8.0 / (2 * L + 8))))) for L in range(8) for j in range(64))

# ── (audio) the sound effects: Duke's VOCs, resampled to the DSP mixer's
# rate (SCLK 37: 26,590,906 / 64 / 38 = 10,934 Hz, Duke's own ~11 kHz) and
# stored as 4-bit IMA ADPCM (a quarter of 16-bit, half of Duke's 8-bit):
# nibbles low first, from predictor 0, index 0. D_SOUND: n, then per sound
# [offset from the item, samples]. The order is duke.c's SND_*.
SND_RATE = 26590906 / 64 / 38
SOUNDS = ['pistol.voc', 'shotgun7.voc', 'chaingun.voc', 'rpgfire.voc', 'bombexpl.voc', 'kickhit.voc',
          'clipout.voc', 'clipin.voc', 'shotgnck.voc', 'WPNSEL21.VOC', 'ricochet.voc',
          'cool01.voc', 'getsom1a.voc', 'groovy02.voc', 'HAIL01.VOC', 'getitm19.voc',
          'switch.voc', 'slidoor.voc', 'opendoor.voc', 'edoor10.voc', 'gbelev01.voc', 'gbelev02.voc',
          'ventbust.voc', 'land02.voc', 'exert.voc', 'pbombbnc.voc', 'pay02.voc',
          'glass.voc', 'flush.voc',
          # (sfx) USER.CON's own: PRED_ATTACK (the trooper's laser), PRED_RECOG,
          # PRED_PAIN, PRED_DYING, PIG_RECOG, PIG_PAIN, PIG_DYING, Duke's pain
          # (DUKE_LONGTERM_PAIN5-8), DUKE_DEAD, DUKE_JETPACK_ON / OFF: 29-42
          'gblasr01.voc', 'predrg.voc', 'predpn.voc', 'preddy.voc', 'pigrg.voc', 'pigpn.voc', 'pigdy.voc',
          'pain54.voc', 'pain75.voc', 'pain93.voc', 'pain68.voc', 'dmdeath.voc', 'jetpakon.voc', 'jetpakof.voc',
          'drink18.voc', 'h2ogrgl2.voc',   # (drink) DUKE_DRINKING 43, WATER_GURGLE 44
          'wind54.voc', 'fire09.voc', 'projrun.voc', 'WARAMB13.VOC',
          'knuckle.voc', 'WAITIN03.VOC', 'COMEON02.VOC',
          'WARAMB21.VOC',
          'chokn12.voc',   # (suffer) LIZARD_BEG 53: a trooper down, begging
          'pain39.voc', 'DSCREM04.voc',
          'PAIN87.VOC', 'WHRSIT05.VOC']   # (snd) DUKE_SEARCH 56, DUKE_SEARCH2 57: use with nothing to use;   # (fall) DUKE_LAND_HURT 54, DUKE_SCREAM 55   # (shipsnd) WAR_AMBIENCE2 52: the burning ship (actors.c DUKECAR)   # (knuckle) DUKE_CRACK_FIRST 49, DUKE_CRACK 50, DUKE_CRACK2 51   # (amb) WIND_AMBIENCE 45, FIRE_CRACKLE 46, GENERIC_AMBIENCE11 47, WAR_AMBIENCE1 48        # (toilet) SND_FLUSH 28                     # (break) SND_GLASS 27
_files = {}
for _r, _d, _fs in os.walk(SRC):
    for _f in _fs:
        _files.setdefault(_f.lower(), os.path.join(_r, _f))


def read_voc(path):
    d = open(path, 'rb').read()
    p, rate, out = struct.unpack_from('<H', d, 20)[0], 11025, []
    while p < len(d) and d[p] != 0:
        t, ln = d[p], d[p + 1] | d[p + 2] << 8 | d[p + 3] << 16
        b = d[p + 4:p + 4 + ln]
        if t == 1:
            rate = 1000000 // (256 - b[0])
            out += [(v - 128) << 8 for v in b[2:]]
        elif t == 2:
            out += [(v - 128) << 8 for v in b]
        elif t == 3:
            out += [0] * (struct.unpack_from('<H', b, 0)[0] + 1)
        elif t == 9:
            rate, bits = struct.unpack_from('<I', b, 0)[0], b[4]
            if bits == 8:
                out += [(v - 128) << 8 for v in b[12:]]
            else:
                out += list(struct.unpack_from('<%dh' % ((len(b) - 12) // 2), b, 12))
        p += 4 + ln
    return rate, out


def resample(x, r0, r1):
    n = int(len(x) * r1 / r0)
    out = []
    for i in range(n):
        f = i * r0 / r1
        k = int(f)
        a = x[k] if k < len(x) else 0
        b = x[k + 1] if k + 1 < len(x) else a
        out.append(int(a + (b - a) * (f - k)))
    return out


IMA_STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
            107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
            796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
            4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
            20350, 22385, 24623, 27086, 29794, 32767]
IMA_IDX = [-1, -1, -1, -1, 2, 4, 6, 8]


def ima_encode(x):
    """exactly the DSP's decoder (dsp.s v_loop) run alongside, so no drift"""
    pred, idx, nib = 0, 0, []
    for v in x:
        st = IMA_STEP[idx]
        d = v - pred
        n = 0
        if d < 0:
            n, d = 8, -d
        if d >= st: n |= 4; d -= st
        if d >= st >> 1: n |= 2; d -= st >> 1
        if d >= st >> 2: n |= 1
        diff = st >> 3
        if n & 4: diff += st
        if n & 2: diff += st >> 1
        if n & 1: diff += st >> 2
        pred = pred - diff if n & 8 else pred + diff
        pred = max(-32768, min(32767, pred))
        idx = max(0, min(88, idx + IMA_IDX[n & 7]))
        nib.append(n)
    if len(nib) & 1:
        nib.append(0)
    return bytes(nib[i] | nib[i + 1] << 4 for i in range(0, len(nib), 2)), len(x)


# (level) every sound to its group's loudness: Duke's own voice loudest,
# then weapons, then the world and the enemies, then the ambience. Loudness
# = the loudest 46 ms (512 samples at 11 kHz) RMS, which suits short sounds;
# the gain also keeps the peak under 32000. Duke's lines are the mix's top
# (the DSP turns the others down while he speaks: dsp.s (duck))
SND_GROUP = {
    'duke': ['cool01.voc', 'getsom1a.voc', 'groovy02.voc', 'HAIL01.VOC', 'exert.voc', 'pay02.voc', 'pain54.voc',
             'pain75.voc', 'pain93.voc', 'pain68.voc', 'dmdeath.voc', 'drink18.voc', 'WAITIN03.VOC', 'COMEON02.VOC',
             'pain39.voc', 'DSCREM04.voc', 'PAIN87.VOC', 'WHRSIT05.VOC'],
    'weapon': ['pistol.voc', 'shotgun7.voc', 'chaingun.voc', 'rpgfire.voc', 'bombexpl.voc', 'kickhit.voc',
               'clipout.voc', 'clipin.voc', 'shotgnck.voc', 'WPNSEL21.VOC', 'ricochet.voc', 'pbombbnc.voc'],
    'enemy': ['gblasr01.voc', 'predrg.voc', 'predpn.voc', 'preddy.voc', 'pigrg.voc', 'pigpn.voc', 'pigdy.voc',
              'chokn12.voc'],
    'world': ['getitm19.voc', 'switch.voc', 'slidoor.voc', 'opendoor.voc', 'edoor10.voc', 'gbelev01.voc',
              'gbelev02.voc', 'ventbust.voc', 'land02.voc', 'glass.voc', 'flush.voc', 'jetpakon.voc', 'jetpakof.voc',
              'h2ogrgl2.voc', 'knuckle.voc'],
    'amb': ['wind54.voc', 'fire09.voc', 'projrun.voc', 'WARAMB13.VOC', 'WARAMB21.VOC'],
}
SND_TARGET = {'duke': 17000, 'weapon': 10000, 'enemy': 8000, 'world': 8000, 'amb': 5000}
_grp = {f.lower(): g for g, fs in SND_GROUP.items() for f in fs}
assert all(n.lower() in _grp for n in SOUNDS), [n for n in SOUNDS if n.lower() not in _grp]


def loudness(x, w=512):
    best = 0
    for k in range(0, max(1, len(x) - w + 1), w // 4):
        c = x[k:k + w]
        e = sum(v * v for v in c) / max(1, len(c))
        if e > best:
            best = e
    return best ** 0.5


snd_report = []
snd_hdr, snd_body = [], bytearray()
for name in SOUNDS:
    r, x = read_voc(_files[name.lower()])
    x = resample(x, r, SND_RATE)
    g = _grp[name.lower()]
    ld, pk = loudness(x), max(1, max(abs(v) for v in x))
    gain = min(SND_TARGET[g] / max(1.0, ld), 32000 / pk)
    x = [max(-32768, min(32767, int(v * gain))) for v in x]
    snd_report.append('%-13s %-6s loud %5d -> %5d  peak %5d -> %5d  x%.2f' % (name, g, ld, ld * gain, pk, pk * gain, gain))
    b, n = ima_encode(x)
    snd_hdr.append((len(snd_body), n))
    snd_body += b
    while len(snd_body) & 3:
        snd_body.append(0)
_h = 4 + 8 * len(SOUNDS)
sound_b = struct.pack('>I', len(SOUNDS)) + b''.join(struct.pack('>II', o + _h, n) for o, n in snd_hdr) + bytes(snd_body)
print('sounds: %d, %d KB (IMA ADPCM at %.0f Hz)' % (len(SOUNDS), len(sound_b) // 1024, SND_RATE))
open('sounds.txt', 'w').write(chr(10).join(snd_report) + chr(10))   # (level) what each sound was and became
_bt = tiles[3240]                      # (nuke) every other column; rows 200 -> 166 (nearest)
bonus_b = bytes(_bt.pix[(2 * x) * _bt.h + (y * _bt.h) // 166] for y in range(166) for x in range(160))
# (nuke) Duke's small font (STARTALPHANUM 2822 = '!'), for the bonus screen's
# numbers and words: ' ' .. 'Z', each 1 byte width, then 8 rows x 10 bytes (255: none)
font_b = bytearray()
for _c in range(32, 91):
    if _c == 32 or 2822 + _c - 33 not in tiles or tiles[2822 + _c - 33].w == 0:
        font_b += bytes([5]) + bytes([255]) * 80
        continue
    _t = tiles[2822 + _c - 33]
    font_b += bytes([min(10, _t.w)])
    for _y in range(8):
        font_b += bytes(_t.pix[_x * _t.h + _y] if _x < _t.w and _y < _t.h else 255 for _x in range(10))
font_b = bytes(font_b)
plat_b = struct.pack('>%di' % (len(plat) + 1), len(plat) // 2, *plat)

# (menu) the difficulty menu (menues.c case 110) as Duke draws it on 320 x 200:
# BETASCREEN (2493) behind (titlepal, full colour), MENUBAR (2457, shade 16) at 160,19,
# "SELECT SKILL" and the 4 skills (y 70 + 19k) in BIGALPHANUM (menutext:
# centred, y - 12, a space 5, each glyph its width on); then like the bonus
# screen: 160 x 166 (every other column, rows 200 -> 166), except that a
# glyph's pixel is the brighter of its pair (thin strokes stay); the
# picture averaged over the pixels each one covers (picked, it speckled).
# D_NUKEI: SPINNINGNUKEICON (2813-2819) both sides of each skill (probe: x 160
# -+ 110, y - 4; left frame t % 7, right 6 - (6 + t) % 7), cut out per row:
# 4 rows x 7 frames x 2 sides, each x, y, w, h (bytes), offset (long) from the
# item, then the pixels row by row (255: the menu picture shows through).
# Duke shows BETASCREEN in titlepal (LOOKUP.DAT: numl, numl x (index, 256),
# then waterpal, slimepal, titlepal), so the menu does too (D_TPAL): the bar,
# the words and the icons (game palette) matched to their nearest titlepal
# colour, the picture at full colour, the words with a black shadow.
_lk = open(os.path.join(SRC, 'LOOKUP.DAT'), 'rb').read()
_tp = _lk[1 + _lk[0] * 257 + 2 * 768:1 + _lk[0] * 257 + 3 * 768]
def _near(r, g, b):
    return min(range(255), key=lambda i: (_tp[3 * i] - r) ** 2 + (_tp[3 * i + 1] - g) ** 2 + (_tp[3 * i + 2] - b) ** 2)
_g2t = [_near(pal[3 * c], pal[3 * c + 1], pal[3 * c + 2]) for c in range(256)]
_black = _near(0, 0, 0)
def _lum(c):
    return _tp[3 * c] * 3 + _tp[3 * c + 1] * 6 + _tp[3 * c + 2]
def _sgn8(v):
    return v - 256 if v >= 128 else v
def _put(cv, mk, pic, x, y, sh, topleft):
    t = tiles[pic]
    if not topleft:
        x -= t.w // 2 + _sgn8((t.anm >> 8) & 255)
        y -= t.h // 2 + _sgn8((t.anm >> 16) & 255)
    for tx in range(t.w):
        for ty in range(t.h):
            c = t.pix[tx * t.h + ty]
            if c == 255 or not (0 <= x + tx < 320 and 0 <= y + ty < 200):
                continue
            cv[(y + ty) * 320 + x + tx] = _g2t[shades[sh * 256 + c]]
            if mk is not None:
                mk[(y + ty) * 320 + x + tx] = 1
def _glyph(ch):
    if '0' <= ch <= '9': return ord(ch) - 48 + 2940 - 10
    if 'A' <= ch <= 'Z': return ord(ch) - 65 + 2940
    return {'-': 2940 - 11, '.': 3002, "'": 3022}.get(ch)
def _menutext(cv, mk, y, txt):
    y -= 12
    centre = 0
    for ch in txt:
        g = _glyph(ch)
        centre += 5 if g is None else tiles[g].w - 1
    x = (320 - centre - 10) >> 1
    for ch in txt:
        g = _glyph(ch)
        if g is None:
            x += 5
            continue
        _put(cv, mk, g, x, y, 0, True)
        x += tiles[g].w
def _half(cv, mk, x, y):
    a, b = cv[y * 320 + 2 * x], cv[y * 320 + 2 * x + 1]
    ma, mb = mk[y * 320 + 2 * x], mk[y * 320 + 2 * x + 1]
    if ma and mb: return a if _lum(a) >= _lum(b) else b
    if mb: return b
    return a
# (mmain) the menus at their full 320 x 200, as the status bar (narrow pixels,
# PWIDTH 4: dsp_m.s keeps it so from the top of the screen): rows 0-165 go in
# FB0 (320 a row), 166-199 in the status bar's place. Three screens, each 64000
# bytes: D_MMAIN (menues.c case 0: INGAMEDUKETHREEDEE at 160,28, PLUTOPAKSPRITE+2
# at 260,36, NEW GAME / OPTIONS at y 67 + 16k), D_MENU (case 110: SELECT SKILL,
# the 4 skills at 70 + 19k) and D_MOPTS (OPTIONS on MENUBAR, the controls in
# gametext: STARTALPHANUM, top-left, a digit 8 wide, a space 5). The words with
# a black shadow down and right. D_NUKEI: SPINNINGNUKEICON's 7 frames, each
# (x, y offset from the point probe() puts it at, w, h, pixel offset) >hhHHI,
# then the pixels (255: the screen shows through); the 68000 puts them at
# 160 -+ 110, the item's y - 4 (left frame t % 7, right 6 - (6 + t) % 7).
_bt = tiles[2493]
_bg = bytearray(_bt.pix[x * _bt.h + y] for y in range(200) for x in range(320))   # titlepal, full colour
def _shadow(cv, mk):
    for y in range(199, 0, -1):
        for x in range(319, 0, -1):
            if not mk[y * 320 + x] and mk[(y - 1) * 320 + x - 1]:
                cv[y * 320 + x] = _black
def _gametext(cv, mk, x, y, txt):
    def adv(ch):
        return 8 if '0' <= ch <= '9' else tiles[ord(ch) - 33 + 2822].w
    def ok(ch):
        return ch != ' ' and (ord(ch) - 33 + 2822) in tiles
    if x == 160:
        x = 160 - (sum(adv(ch) if ok(ch) else 5 for ch in txt) >> 1)
    for ch in txt:
        if not ok(ch):
            x += 5
            continue
        _put(cv, mk, ord(ch) - 33 + 2822, x, y, 0, True)
        x += adv(ch)
def _screen(draw):
    cv, mk = bytearray(_bg), bytearray(320 * 200)
    draw(cv, mk)
    _shadow(cv, mk)
    return bytes(cv)
def _d_main(cv, mk):
    _put(cv, None, 2499, 160, 28, 0, False)
    if 2503 in tiles:
        _put(cv, None, 2503, 260, 36, 0, False)
    _menutext(cv, mk, 67, 'NEW GAME')
    _menutext(cv, mk, 67 + 16, 'OPTIONS')
SKILLS = ['PIECE OF CAKE', "LET'S ROCK", 'COME GET SOME', "DAMN I'M GOOD"]
def _d_skill(cv, mk):
    _put(cv, None, 2457, 160, 19, 16, False)
    _menutext(cv, mk, 24, 'SELECT SKILL')
    for k, n in enumerate(SKILLS):
        _menutext(cv, mk, 70 + 19 * k, n)
CONTROLS = [('D-PAD', 'WALK AND TURN'), ('A', 'JUMP'), ('B', 'FIRE'), ('C', 'OPEN / USE'),
            ('C + LEFT/RIGHT', 'STRAFE'), ('C + UP/DOWN', 'LOOK UP / DOWN'), ('HOLD 4 OR 6', 'STRAFE'),
            ('*', 'CROUCH'), ('OPTION', 'RUN ON / OFF'), ('1 2 3', 'KICK PISTOL SHOTGUN'), ('5', 'RPG'),
            ('C + TAP 4 / 6', 'CHAINGUN / PIPE BOMB'), ('C + 7', 'QUICK KICK'), ('8 / 9', 'USE / NEXT ITEM'),
            ('0', 'FRAME COUNTER'), ('#', 'LEVEL TIMER'), ('# + UP/DOWN', 'BRIGHTNESS')]
def _d_opts(cv, mk):
    _put(cv, None, 2457, 160, 19, 16, False)
    _menutext(cv, mk, 24, 'OPTIONS')
    for k, (key, what) in enumerate(CONTROLS):
        _gametext(cv, mk, 20, 33 + 9 * k, key)
        _gametext(cv, mk, 136, 33 + 9 * k, what)
    _gametext(cv, mk, 160, 189, 'PRESS A B OR C')
_dim = [_near(_tp[3 * c] * 0.3, _tp[3 * c + 1] * 0.3, _tp[3 * c + 2] * 0.3) for c in range(256)]
def _screen_dim(draw):                 # (OPTIONS) the picture at 30%: the words read (Duke's options dim the screen behind)
    global _bg
    keep = _bg
    _bg = bytearray(_dim[c] for c in keep)
    try:
        return _screen(draw)
    finally:
        _bg = keep
mmain_b = _screen(_d_main)
menu_b = _screen(_d_skill)
mopts_b = _screen_dim(_d_opts)
for _k, (_key, _what) in enumerate(CONTROLS):   # (the two columns must not meet)
    _w = sum(5 if ch == ' ' or (ord(ch) - 33 + 2822) not in tiles else (8 if '0' <= ch <= '9' else tiles[ord(ch) - 33 + 2822].w) for ch in _key)
    _w2 = sum(5 if ch == ' ' or (ord(ch) - 33 + 2822) not in tiles else (8 if '0' <= ch <= '9' else tiles[ord(ch) - 33 + 2822].w) for ch in _what)
    assert 20 + _w < 132 and 136 + _w2 <= 316, (_key, _w, _what, _w2)
assert tiles[BOTTOMSTATUSBAR].h == 34 and sw == 320
_ent, _pix = [], bytearray()
for _f in range(7):
    cv = bytearray([255]) * (320 * 200)
    _put(cv, None, 2813 + _f, 160, 100, 0, False)
    ys = [y for y in range(200) if any(cv[y * 320 + x] != 255 for x in range(320))]
    xs = [x for x in range(320) if any(cv[y * 320 + x] != 255 for y in ys)]
    x0, y0, w, h = xs[0], ys[0], xs[-1] - xs[0] + 1, ys[-1] - ys[0] + 1
    _ent.append((x0 - 160, y0 - 100, w, h, len(_pix)))
    for y in range(y0, y0 + h):
        _pix += cv[y * 320 + x0:y * 320 + x0 + w]
nukei_b = b''.join(struct.pack('>hhHHI', xo, yo, w, h, o + 7 * 12) for (xo, yo, w, h, o) in _ent) + bytes(_pix)
# (bridge) the blocking floor sprites (cstat 1 | 32): the bridge to the exit
# (247-250, picture 513 over the street, sector 154: its top at -37888, its
# underside at -35840) and three more. Build's getzrange: inside the sprite's
# rectangle, one above Duke is his ceiling, one below his floor; one-sided
# (cstat 64) only from its face (yflip, cstat 8: facing down). Each: sector,
# flags (1 one-sided, 2 facing down), z, the rectangle's centre x y, its axes'
# cos / sin of the angle (sintable, 16384 = 1), half extents u (xspan side,
# direction (-sin, cos)) and v (yspan side, (-cos, -sin)) plus Duke's 164.
def _fspr():
    out = []
    for sp in m['sprites']:
        if (sp['cstat'] & 49) != 33 or sp['picnum'] not in tiles:
            continue
        t = tiles[sp['picnum']]
        xo = ((t.anm >> 8) & 255) - (256 if (t.anm >> 8) & 128 else 0) + sp['xoffset']
        yo = ((t.anm >> 16) & 255) - (256 if (t.anm >> 16) & 128 else 0) + sp['yoffset']
        if sp['cstat'] & 4: xo = -xo
        if sp['cstat'] & 8: yo = -yo
        a = sp['ang'] & 2047
        c, sn = math.cos(a * math.pi / 1024), math.sin(a * math.pi / 1024)
        dax, day = (t.w / 2 + xo) * sp['xrepeat'], (t.h / 2 + yo) * sp['yrepeat']
        x1 = sp['x'] + (sn * dax + c * day) / 4
        y1 = sp['y'] + (sn * day - c * dax) / 4
        lu, lv = t.w * sp['xrepeat'] / 4, t.h * sp['yrepeat'] / 4
        cx = x1 + (-sn * lu - c * lv) / 2
        cy = y1 + (c * lu - sn * lv) / 2
        fl = (1 if sp['cstat'] & 64 else 0) | (2 if sp['cstat'] & 8 else 0)
        out.append(struct.pack('>hhiiihhiiI', sp['sectnum'], fl, sp['z'], int(round(cx)), int(round(cy)),
                               int(round(c * 16384)), int(round(sn * 16384)), int(lu / 2) + 164, int(lv / 2) + 164, 0))   # 32 bytes
    return struct.pack('>I', len(out)) + b''.join(out)
fspr_b = _fspr()
print('floor sprites that block: %d' % ((len(fspr_b) - 4) // 32))
# (menu) Grabbag (xm2jag.py, build.sh makes it from ../grabbag.xm)
song_b = open('song.bin', 'rb').read()
print('menu: screens 3 x %d, icons %d, song %d bytes' % (len(menu_b), len(nukei_b), len(song_b)))
mover_b = struct.pack('>%di' % len(mover), *mover)

# (texcache) The textures the GPU and the Blitter read most, copied into free DRAM
# at the level's start (duke.c tc_setup), with a copy of the tile table that
# points at them: the cartridge bus is slow (silicon: a 68000 copy from it runs
# at 181 KB/s, cobweb gamedrive.rs; jagemu charges DRAM speed). texhot.txt
# (tools/texstat.sh + texhot.py): each picture's pixels drawn over ref.c sweeps of
# the whole map and its bytes; taken by pixels a byte, each into the smallest
# free area it fits. The sky (half the pixels, 256 KB in one piece) waits for a
# 256 KB hole. The areas: DRAM no run writes (tools/dramuse.sh) and the screens'
# slack past 160 x 166 (the menus use it before; tc_setup runs after them).
# (skycache) $1C0000-$1FFFFF is the sky's (256 KB in one piece: 1024 columns of 256 rows);
# what was there moved (the stack to $1B0000, the knuckle frames to $1B2000 and
# $09B000, spr_done / sb_y1 to $08E000, the table's copy to $0C8000), and the
# pictures get the screens' slack
TC_TABLE = 0x0C8000                    # the tile table's copy: 4096 x 8 bytes, after the overlays
TC_SKY = 0x1C0000
TC_AREAS = [(0x107000, 0x110000), (0x117000, 0x120000), (0x127000, 0x130000)]
_tc_free = [list(a) for a in TC_AREAS]
_tc_recs, _tc_px, _tc_all, _tc_bytes = [], 0, 0, 0
_tc_done = {}
if os.path.exists('texhot.txt'):
    for _l in open('texhot.txt'):
        if _l.startswith('#'):
            continue
        _k, _n, _b = _l.split()
        _tc_all += int(_n)
        if _k == 'sky':                  # (skycache) its own place
            _tc_recs.append((-1, TC_SKY, 1024 * 256))
            _tc_px += int(_n)
            _tc_bytes += 1024 * 256
            continue
        _p = int(_k)
        _a, _lw, _lh = struct.unpack_from('>IBB', table, _p * 8)
        _sz = (1 << _lw) * (1 << _lh) * WALL_LEVELS
        if _a in _tc_done:                 # (shares a picture already placed)
            _tc_recs.append((_p, _tc_done[_a], 0))
            continue
        _fit = [r for r in _tc_free if r[1] - r[0] >= _sz]
        if not _fit:
            continue
        _r = min(_fit, key=lambda r: r[1] - r[0])
        _tc_done[_a] = _r[0]
        _tc_recs.append((_p, _r[0], _sz))
        _r[0] += _sz
        _tc_px += int(_n)
        _tc_bytes += _sz
    for _p in range(MAXPIC):               # other pictures that are the same texture
        _a = struct.unpack_from('>I', table, _p * 8)[0]
        if _a in _tc_done and all(r[0] != _p for r in _tc_recs):
            _tc_recs.append((_p, _tc_done[_a], 0))
tcache_b = struct.pack('>II', len(_tc_recs), TC_TABLE) + b''.join(struct.pack('>iII', p, a, n) for p, a, n in _tc_recs)
print('texcache: %d pictures, %d KB in DRAM, %.0f%% of the pixels drawn (the sky %s)' %
      (sum(1 for r in _tc_recs if r[2]), _tc_bytes // 1024, 100.0 * _tc_px / max(1, _tc_all), 'in' if any(r[0] < 0 for r in _tc_recs) else 'not'))

ITEMS = [
    rgb16(pal),        # 0 D_PAL     256 RGB16
    head,              # 1 D_HEAD    start x, y, z, ang, sector; counts
    bytes(sectb),      # 2 D_SECT    128 bytes a sector (see engine.h)
    bytes(wallb),      # 3 D_WALL    32 bytes a wall
    bytes(slopeb),     # 4 D_SLOPE   per wall: ceiling, floor slope offsets at its first point
    bytes(table),      # 5 D_TILES   4096 x (address, log2w, log2h, 0, 0)
    sky,               # 6 D_SKY     address, log2w, log2h, height, width
    sin_b,             # 7 D_SIN     Build's sintable (2048, 16384 = 1)
    bytes(store),      # 8 D_STORE   the pictures
    gun,               # 9 D_GUN     count, (w, h, xoff, yoff, offset) each, pixels
    spr_blob,          # 10 D_SPRITES count, 48 bytes each (engine.h SP_*)
    pics_b,            # 11 D_PICS   count, (address, log2h, levels, w, h, xoff, yoff) 12 bytes each
    tele_b,            # 12 D_TELE   count, (sect, 0, x, y, z, its partner's sect, 0, x, y, z) 32 bytes each
    se13_b,            # 13 D_SE13   count, (sect, hitag, owner, ang, z, the z it opens to, the ceiling's own z) 20 bytes each
    trig_b,            # 14 D_TRIG   count, (kind 1 touchplate / 2 activator / 3 SE31, sect, lotag (SE31: ang), hitag, z, z2) 16 bytes each
    sbar_b,            # 15 D_SBAR   w, h (shorts), its pixels row by row, then 11 glyphs ('0'-'9', '.') 8 x 10
    light_b,           # 16 D_LIGHT  switches: n, (base picnum, its D_PICS index) shorts; SE 12: n,
                       #             (sect, hitag, shade, t1, t2, state, nwalls, walls...) shorts
    swing_b,           # 17 D_SWING  longs: n, (sect, hitag, dir, autoclose, pivot x, y, nwalls,
                       #             (wall, dx, dy, ndrag, drag...) each, nrenorm, renorm...) each;
                       #             n, (ceiling door sect, SE 10 delay) each
    mover_b,           # 18 D_MOVER  longs: sliding doors (SE 15), then stretching sectors (SE 20)
    plat_b,            # 19 D_PLAT   longs: n, (sector, speed) each: the elevator platforms (lotag 16 / 17)
    bright_b,          # 20 D_BRIGHT 8 levels x 64 bytes: Build's britable (brightness 0, 2 .. 14) on 6-bit colour
    sound_b,           # 21 D_SOUND  (audio) n, (offset from the item, samples) each, then IMA ADPCM nibbles
    bonus_b,           # 22 D_BONUS  (nuke) BONUSSCREEN (3240, 320 x 200) as the 3D view: 160 x 166 bytes, row by row
    font_b,            # 23 D_FONT   (nuke) ' ' .. 'Z' of STARTALPHANUM: width, 8 x 10 bytes each
    song_b,            # 24 D_SONG   (menu) Grabbag: song.bin (xm2jag.py)
    menu_b,            # 25 D_MENU   (mmain) the skill menu: 320 x 200 bytes, row by row (166 rows FB0, 34 the status bar)
    nukei_b,           # 26 D_NUKEI  (mmain) the spinning nuke's 7 frames: (x, y offset, w, h, offset) >hhHHI, pixels
    rgb16(_tp),        # 27 D_TPAL   (menu) titlepal (LOOKUP.DAT), the menu's 256 RGB16
    fspr_b,            # 28 D_FSPR   (bridge) n, the blocking floor sprites: 32 bytes each (sect, flags, z, cx, cy, cos, sin, hu, hv)
    mmain_b,           # 29 D_MMAIN  (mmain) the main menu: NEW GAME, OPTIONS (320 x 200)
    mopts_b,           # 30 D_MOPTS  (mmain) OPTIONS: the controls (320 x 200)
    tcache_b,          # 31 D_TCACHE (texcache) n, the tile table's DRAM copy; n x (picture, DRAM address, bytes: 0 shares one)
]

hdr = 8 * len(ITEMS)
blob = bytearray()
tab = bytearray()
pos = hdr
fix = {}
for k, it in enumerate(ITEMS):
    pos = (pos + 7) & ~7
    tab += struct.pack('>II', pos, len(it))
    blob += b'\0' * (pos - hdr - len(blob)) + it
    fix[k] = pos
    pos += len(it)

# the store's place is only known now: move the tile addresses there
store_at = DATA_BASE + fix[8]
out = bytearray(tab + blob)
t0 = fix[5]
for p in range(MAXPIC):
    a = struct.unpack_from('>I', out, t0 + p * 8)[0]
    struct.pack_into('>I', out, t0 + p * 8, a - DATA_BASE + store_at)
a = struct.unpack_from('>I', out, fix[6])[0]
struct.pack_into('>I', out, fix[6], a - DATA_BASE + store_at)
for k in range(len(game_pics)):        # the game's pictures
    o = fix[11] + 4 + k * 12
    struct.pack_into('>I', out, o, struct.unpack_from('>I', out, o)[0] - DATA_BASE + store_at)
for k in range(len(spr_recs)):         # the sprites' pictures
    o = fix[10] + 4 + k * 48 + 16
    struct.pack_into('>I', out, o, struct.unpack_from('>I', out, o)[0] + store_at)

with open(OUT, 'wb') as f:
    f.write(out)
print('data.bin: %d bytes (%d tiles, %d sprites, store %d KB, %d sectors, %d walls)' %
      (len(out), len(used), len(spr_recs), len(store) // 1024, len(S), len(Wl)))
