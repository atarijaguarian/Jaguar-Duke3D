#!/usr/bin/env python3
"""(menu) xm2jag.py: Grabbag (FastTracker 2 XM) -> song.bin for the menu's
player (duke.c mus_*, dsp_m.s).

    python3 -I xm2jag.py ../grabbag.xm song.bin

The XM is turned into something the 68000 can play without any XM logic of
its own beyond envelopes and fades:
  * every cell is resolved as FT2 would (instrument -> its sample's default
    volume and panning, the volume column, 8xx panning, Fxx speed / BPM) into
    a byte stream of events, the order list unrolled (one row after another);
  * every note an instrument plays becomes a "trigger": the sample (from the
    instrument's keymap) and its step (16.16) at the mixer's rate RATE, from
    FT2's linear frequency table and the sample's relative note / finetune;
  * samples: only the ones the song plays, cut at their loop's end, resampled
    (windowed sinc) down to the highest rate the song plays them at, capped
    at RATE (no step above 1.0: nothing skipped, nothing aliased), 8-bit,
    each scaled to full range with its own amplitude (amp) for the 68000;
  * volume envelopes as one value (0-64) per tick, with the sustain tick.

song.bin (big-endian, offsets from its start):
  header 16 longs: magic 'GBXM', RATE, speed, bpm, n_ins, n_smp, n_trig,
     o_ins, o_smp, o_trig, o_env, o_rows, o_restart, o_data, voices, 0
  ins  8 bytes:  has_env, sustain tick (255: none), env length (word),
                 fadeout (word), env offset from o_env (word)
  smp  16 bytes: start, end (from o_data), loop length (0: one-shot), amp (word), 0
  trig 8 bytes:  sample (word; $FFFF: silence), 0 (word), step 16.16 (long)
  rows: per row, events then $FF; $FE after the last row (back to o_restart).
     event: channel, flags, then the fields the flags name, in this order:
       1 INS  instrument (byte): its envelope restarts, key on, full fade
       2 TRIG trigger (word, big-endian)
       4 OFF  key off (no field)
       8 VOL  0-64 (byte)
      16 PAN  0-255 (byte)
      32 SPD  ticks a row (byte)
      64 BPM  (byte)
"""
import math
import struct
import sys

RATE = 15981                     # dsp_m.s: SCLK 25, 26.59 MHz / 26 / 64
TAPS = 16                        # each side of the resampling filter


def u16(d, o): return struct.unpack_from('<H', d, o)[0]
def u32(d, o): return struct.unpack_from('<I', d, o)[0]


def parse(path):
    d = open(path, 'rb').read()
    assert d[:17] == b'Extended Module: '
    hs = u32(d, 60)
    songlen, restart, nch, npat, nins, flags, speed, bpm = struct.unpack_from('<8H', d, 64)
    assert flags & 1, 'linear frequencies only'
    order = list(d[80:80 + songlen])
    o = 60 + hs
    pats = []
    for p in range(npat):
        phl = u32(d, o)
        rows = u16(d, o + 5)
        psz = u16(d, o + 7)
        q = o + phl
        e = q + psz
        o = e
        cells = []
        while q < e:
            b = d[q]
            q += 1
            if b & 0x80:
                f = [0] * 5
                for k in range(5):
                    if b >> k & 1:
                        f[k] = d[q]
                        q += 1
            else:
                f = [b] + list(d[q:q + 4])
                q += 4
            cells.append(f)
        if psz == 0:
            cells = [[0] * 5 for _ in range(rows * nch)]
        pats.append([cells[r * nch:(r + 1) * nch] for r in range(rows)])
    inst = []
    for i in range(nins):
        isz = u32(d, o)
        ns = u16(d, o + 27)
        ins = {'samples': [], 'keymap': [0] * 96, 'env': None}
        so = o + isz
        if ns:
            h = d[o + 29:o + isz]
            shs = u32(h, 0)
            ins['keymap'] = list(h[4:100])
            vp = struct.unpack_from('<24H', h, 100)
            nv = h[196]
            vs, vls, vle = h[198], h[199], h[200]
            vt = h[204]
            ins['fade'] = u16(h, 210)
            if vt & 1 and nv:
                ins['env'] = ([(vp[2 * k], vp[2 * k + 1]) for k in range(nv)], vs if vt & 2 else None,
                              (vls, vle) if vt & 4 else None)
            hdrs = []
            for s in range(ns):
                ln, ls, ll, vol, ft, typ, pan, rel = struct.unpack_from('<IIIBbBBb', d, so)
                hdrs.append(dict(len=ln, ls=ls, ll=ll, vol=vol, ft=ft, typ=typ, pan=pan, rel=rel))
                so += shs
            for h_ in hdrs:
                raw = d[so:so + h_['len']]
                so += h_['len']
                if h_['typ'] & 16:
                    n = len(raw) // 2
                    v, acc = [], 0
                    for k in range(n):
                        acc = (acc + struct.unpack_from('<h', raw, 2 * k)[0]) & 0xFFFF
                        v.append(acc - 65536 if acc >= 32768 else acc)
                    h_['ls'] //= 2
                    h_['ll'] //= 2
                else:
                    v, acc = [], 0
                    for b in raw:
                        acc = (acc + b) & 255
                        v.append(((acc - 256) if acc >= 128 else acc) * 256)
                h_['data'] = v
                assert h_['typ'] & 3 in (0, 1), 'ping-pong loops not handled'
                if not (h_['typ'] & 3) or h_['ll'] == 0:
                    h_['ll'] = 0
                ins['samples'].append(h_)
        else:
            ins['fade'] = 0
        o = so
        inst.append(ins)
    return dict(order=order, restart=restart, nch=nch, pats=pats, inst=inst, speed=speed, bpm=bpm)


def freq(note, s):
    """FT2 linear: note 1..96 (C-4 = 49 plays a sample with rel 0, ft 0 at 8363 Hz)"""
    real = (note - 1) + s['rel']
    period = 10 * 12 * 16 * 4 - real * 16 * 4 - s['ft'] // 2
    return 8363.0 * 2 ** ((6 * 12 * 16 * 4 - period) / (12 * 16 * 4))


def resample(v, ratio, loop):
    """v at a new rate (ratio = new / old < 1): windowed sinc, cutoff at the new
    Nyquist; a looped sample is read periodically past its end."""
    n = len(v)
    m = max(1, int(round(n * ratio)))
    fc = 0.95 * ratio            # cycles per input sample
    width = TAPS / ratio
    ls, ll = loop

    def at(k):
        if k < 0:
            return 0
        if k >= n:
            if ll:
                return v[ls + (k - ls) % ll]
            return 0
        return v[k]
    out = []
    for j in range(m):
        x = j / ratio
        k0 = int(math.floor(x - width)) + 1
        k1 = int(math.floor(x + width))
        acc = 0.0
        for k in range(k0, k1 + 1):
            t = x - k
            w = 0.42 + 0.5 * math.cos(math.pi * t / width) + 0.08 * math.cos(2 * math.pi * t / width)
            sc = 2 * fc if t == 0 else math.sin(2 * math.pi * fc * t) / (math.pi * t)
            acc += at(k) * sc * w
        out.append(acc)
    return out


def main():
    src, dst = sys.argv[1], sys.argv[2]
    x = parse(src)
    nch = x['nch']
    inst = x['inst']

    # pass 1: the cells as FT2 reads them -> events; the triggers used
    trig_ids = {}
    events = []                  # per row: list of (ch, flags, fields)
    restart_row = 0
    cur_ins = [0] * nch
    cur_smp = [None] * nch
    rowno = 0
    for oi, p in enumerate(x['order']):
        if oi == x['restart']:
            restart_row = rowno
        for row in x['pats'][p]:
            ev = []
            for c in range(nch):
                n, i, v, fx, fp = row[c]
                fl, fields = 0, {}
                if i and inst[i - 1]['samples']:
                    cur_ins[c] = i
                    fl |= 1
                    fields['ins'] = i - 1
                    if 1 <= n <= 96:
                        k = inst[i - 1]['keymap'][n - 1]
                        cur_smp[c] = (i - 1, k)
                    if cur_smp[c] is not None and cur_smp[c][0] == i - 1:
                        s = inst[i - 1]['samples'][cur_smp[c][1]]
                        fl |= 8 | 16
                        fields['vol'] = s['vol']
                        fields['pan'] = s['pan']
                if 1 <= n <= 96 and cur_ins[c]:
                    key = (cur_ins[c] - 1, n)
                    cur_smp[c] = (cur_ins[c] - 1, inst[cur_ins[c] - 1]['keymap'][n - 1])
                    if key not in trig_ids:
                        trig_ids[key] = len(trig_ids)
                    fl |= 2
                    fields['trig'] = trig_ids[key]
                if n == 97:
                    fl |= 4
                if 0x10 <= v <= 0x50:
                    fl |= 8
                    fields['vol'] = v - 0x10
                if fx == 8:
                    fl |= 16
                    fields['pan'] = fp
                if fx == 15 and fp:
                    if fp < 32:
                        fl |= 32
                        fields['spd'] = fp
                    else:
                        fl |= 64
                        fields['bpm'] = fp
                if fl:
                    ev.append((c, fl, fields))
            events.append(ev)
            rowno += 1

    # the samples the triggers play, and the highest rate each is played at
    smp_ids, smp_fmax = {}, {}
    for (i, n) in trig_ids:
        k = inst[i]['keymap'][n - 1]
        s = inst[i]['samples'][k]
        if not s['len']:
            continue
        smp_fmax[(i, k)] = max(smp_fmax.get((i, k), 0), freq(n, s))
    # identical sample data (the converter duplicated some) shared
    data_key = {}
    smp_list = []                # (data, loopstart, looplen, ratio, amp)
    for key in sorted(smp_fmax):
        s = inst[key[0]]['samples'][key[1]]
        v = s['data']
        if s['ll']:
            v = v[:s['ls'] + s['ll']]
        dk = (tuple(v), s['ls'], s['ll'])
        if dk in data_key:
            j = data_key[dk]
            smp_ids[key] = j
            smp_fmax_j = max(smp_list[j][5], smp_fmax[key])
            smp_list[j] = smp_list[j][:5] + (smp_fmax_j,)
            continue
        data_key[dk] = len(smp_list)
        smp_ids[key] = len(smp_list)
        smp_list.append((v, s['ls'], s['ll'], 0, 0, smp_fmax[key]))
    out_smp = []                 # (bytes, loopstart, looplen, ratio, amp)
    tot_in = tot_out = 0
    for (v, ls, ll, _, _, fmax) in smp_list:
        ratio = min(1.0, RATE / fmax)
        if ll:
            nll = max(1, int(round(ll * ratio)))
            ratio = nll / ll if ratio < 1.0 else 1.0
        if ratio < 0.999:
            w = resample(v, ratio, (ls, ll))
            nls = int(round(ls * ratio))
            nll = len(w) - nls if ll else 0
        else:
            ratio = 1.0
            w = [float(a) for a in v]
            nls, nll = ls, ll
        peak = max(1.0, max(abs(a) for a in w))
        b = bytes((int(round(a * 127 / peak)) & 255) for a in w)
        amp = min(256, int(round(peak / 32768 * 256)))
        out_smp.append((b, nls, nll, ratio, max(1, amp)))
        tot_in += len(v) * 2
        tot_out += len(b)

    # triggers
    trig = [None] * len(trig_ids)
    for (i, n), t in trig_ids.items():
        k = inst[i]['keymap'][n - 1]
        s = inst[i]['samples'][k]
        if not s['len']:
            trig[t] = (0xFFFF, 0)
            continue
        j = smp_ids[(i, k)]
        step = freq(n, s) * out_smp[j][3] / RATE
        trig[t] = (j, int(round(step * 65536)))

    # envelopes, one value a tick
    env_b = bytearray()
    ins_b = bytearray()
    for ins in inst:
        e = ins['env']
        if e:
            pts, sus, _ = e
            last = pts[-1][0]
            vals = []
            for t in range(last + 1):
                for a, b2 in zip(pts, pts[1:]):
                    if a[0] <= t <= b2[0]:
                        y = a[1] if b2[0] == a[0] else a[1] + (b2[1] - a[1]) * (t - a[0]) // (b2[0] - a[0])
                        break
                else:
                    y = pts[-1][1]
                vals.append(max(0, min(64, y)))
            st = pts[sus][0] if sus is not None else 255
            assert st < 255
            ins_b += struct.pack('>BBHHH', 1, st, len(vals), ins['fade'], len(env_b))
            env_b += bytes(vals)
        else:
            ins_b += struct.pack('>BBHHH', 0, 255, 0, ins['fade'], 0)
    if len(env_b) & 1:
        env_b += b'\0'

    # rows
    rows_b = bytearray()
    restart_off = 0
    for r, ev in enumerate(events):
        if r == restart_row:
            restart_off = len(rows_b)
        for (c, fl, f) in ev:
            rows_b += bytes([c, fl])
            if fl & 1: rows_b.append(f['ins'])
            if fl & 2: rows_b += struct.pack('>H', f['trig'])
            if fl & 8: rows_b.append(f['vol'])
            if fl & 16: rows_b.append(f['pan'])
            if fl & 32: rows_b.append(f['spd'])
            if fl & 64: rows_b.append(f['bpm'])
        rows_b.append(0xFF)
    rows_b.append(0xFE)
    while len(rows_b) & 3:
        rows_b.append(0)

    smp_b = bytearray()
    data_b = bytearray()
    for (b, ls, ll, ratio, amp) in out_smp:
        start = len(data_b)
        data_b += b
        smp_b += struct.pack('>IIIHH', start, len(data_b), ll, amp, 0)
        while len(data_b) & 3:
            data_b.append(0)
    trig_b = b''.join(struct.pack('>HHI', j, 0, st) for j, st in trig)

    o_ins = 64
    o_smp = o_ins + len(ins_b)
    o_trig = o_smp + len(smp_b)
    o_env = o_trig + len(trig_b)
    o_rows = o_env + len(env_b)
    o_data = o_rows + len(rows_b)
    nvoice = 1 + max(c for ev in events for (c, fl, f) in ev)     # the channels that have events
    hdr = struct.pack('>4s15I', b'GBXM', RATE, x['speed'], x['bpm'], len(inst), len(out_smp), len(trig),
                      o_ins, o_smp, o_trig, o_env, o_rows, o_rows + restart_off, o_data, nvoice, 0)
    out = hdr + bytes(ins_b) + bytes(smp_b) + trig_b + bytes(env_b) + bytes(rows_b) + bytes(data_b)
    open(dst, 'wb').write(out)
    print('song.bin: %d bytes (rows %d, samples %d of %d from the XM\'s %d bytes), %d triggers, %d samples, rate %d'
          % (len(out), len(rows_b), len(data_b), tot_in, sum(len(s['data']) * 2 for i in inst for s in i['samples']),
             len(trig), len(out_smp), RATE))


if __name__ == '__main__':
    main()
