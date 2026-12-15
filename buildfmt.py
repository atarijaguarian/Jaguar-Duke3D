"""buildfmt.py - readers for Build engine files (MAP v7, ART, PALETTE.DAT).

Layouts as in the Build engine (engine.c loadboard / loadpics / loadpalette):
  MAP v7: version, posx, posy, posz (int32), ang, cursectnum (int16),
          numsectors + 40-byte sectors, numwalls + 32-byte walls,
          numsprites + 44-byte sprites.
  ART:    version, numtiles, localtilestart, localtileend (int32),
          tilesizx[], tilesizy[] (int16), picanm[] (int32), then each tile's
          pixels column by column (x outer, y inner).
  PALETTE.DAT: 768 bytes RGB (6-bit), numpalookups (int16), the shade
          tables (numpalookups x 256), then the 64K translucency table.
"""
import os
import struct

SECTOR_FMT = '<hhiihhhhbBBBhhbBBBBBhhh'
SECTOR_KEYS = ('wallptr wallnum ceilingz floorz ceilingstat floorstat '
               'ceilingpicnum ceilingheinum ceilingshade ceilingpal ceilingxpanning ceilingypanning '
               'floorpicnum floorheinum floorshade floorpal floorxpanning floorypanning '
               'visibility filler lotag hitag extra').split()
WALL_FMT = '<iihhhhhhbBBBBBhhh'
WALL_KEYS = ('x y point2 nextwall nextsector cstat picnum overpicnum shade pal '
             'xrepeat yrepeat xpanning ypanning lotag hitag extra').split()
SPRITE_FMT = '<iiihhbBBBBBbbhhhhhhhhhh'
SPRITE_KEYS = ('x y z cstat picnum shade pal clipdist filler xrepeat yrepeat xoffset yoffset '
               'sectnum statnum ang owner xvel yvel zvel lotag hitag extra').split()

assert struct.calcsize(SECTOR_FMT) == 40
assert struct.calcsize(WALL_FMT) == 32
assert struct.calcsize(SPRITE_FMT) == 44


def _records(data, off, fmt, keys):
    n = struct.unpack_from('<H', data, off)[0]
    off += 2
    size = struct.calcsize(fmt)
    out = []
    for i in range(n):
        out.append(dict(zip(keys, struct.unpack_from(fmt, data, off))))
        off += size
    return out, off


def load_map(path):
    data = open(path, 'rb').read()
    version, x, y, z, ang, sect = struct.unpack_from('<iiiihh', data, 0)
    assert version == 7, version
    sectors, off = _records(data, 20, SECTOR_FMT, SECTOR_KEYS)
    walls, off = _records(data, off, WALL_FMT, WALL_KEYS)
    sprites, off = _records(data, off, SPRITE_FMT, SPRITE_KEYS)
    return dict(start=(x, y, z, ang, sect), sectors=sectors, walls=walls, sprites=sprites)


class Tile:
    __slots__ = ('num', 'w', 'h', 'anm', 'pix')

    def __init__(self, num, w, h, anm, pix):
        self.num, self.w, self.h, self.anm, self.pix = num, w, h, anm, pix

    def at(self, x, y):
        return self.pix[x * self.h + y]


def load_art(folder):
    """All tiles from TILES000.ART ... : {picnum: Tile}."""
    tiles = {}
    k = 0
    while True:
        path = os.path.join(folder, 'TILES%03d.ART' % k)
        if not os.path.exists(path):
            break
        data = open(path, 'rb').read()
        ver, ntiles, start, end = struct.unpack_from('<iiii', data, 0)
        n = end - start + 1
        off = 16
        sx = struct.unpack_from('<%dh' % n, data, off); off += 2 * n
        sy = struct.unpack_from('<%dh' % n, data, off); off += 2 * n
        anm = struct.unpack_from('<%di' % n, data, off); off += 4 * n
        for i in range(n):
            size = sx[i] * sy[i]
            if sx[i] > 0 and sy[i] > 0:
                tiles[start + i] = Tile(start + i, sx[i], sy[i], anm[i], data[off:off + size])
            else:
                tiles[start + i] = Tile(start + i, 0, 0, anm[i], b'')
            off += max(size, 0)
        k += 1
    return tiles


def load_palette(folder):
    data = open(os.path.join(folder, 'PALETTE.DAT'), 'rb').read()
    pal = data[:768]
    n = struct.unpack_from('<h', data, 768)[0]
    shades = data[770:770 + n * 256]
    return pal, n, shades
