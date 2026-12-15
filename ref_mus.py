#!/usr/bin/env python3
"""(menu) ref_mus.py: the menu's music as the 68000 (duke.c mus_tick) and
Jerry (dsp_m.s) make it, in the same integer steps, into a WAV.

    python3 -I ref_mus.py song.bin out.wav [seconds] [raw.bin]

raw.bin (optional): the 16-bit stereo samples as Jerry's ring holds them
(L << 16 | R, big-endian longs), for comparing with jagemu's capture."""
import struct, sys, wave

MIXSH = 5                        # dsp_m.s: the mix >> MIXSH, then saturated to 16 bits
CHUNK = 256                      # most samples a request (duke.c MUS_CHUNK)

b = open(sys.argv[1], 'rb').read()
H = struct.unpack_from('>4s15I', b, 0)
(_, RATE, speed, bpm, nins, nsmp, ntrig, o_ins, o_smp, o_trig, o_env, o_rows, o_rest, o_data, NV, _) = H
ins = [struct.unpack_from('>BBHHH', b, o_ins + 8 * i) for i in range(nins)]
smp = [struct.unpack_from('>IIIHH', b, o_smp + 16 * i) for i in range(nsmp)]
trg = [struct.unpack_from('>HHI', b, o_trig + 8 * i) for i in range(ntrig)]
secs = float(sys.argv[3]) if len(sys.argv) > 3 else 70
total = int(secs * RATE)

c_ins = [-1] * NV; c_vol = [0] * NV; c_pan = [128] * NV; c_env = [0] * NV; c_key = [0] * NV
c_fade = [32768] * NV; c_amp = [0] * NV
v_addr = [0] * NV; v_frac = [0] * NV; v_step = [0] * NV; v_end = [0] * NV; v_ll = [0] * NV
v_l = [0] * NV; v_r = [0] * NV
BASE = 0x1000000                 # any non-zero base: 0 is "off"
tick = 0; rp = o_rows; acc = 0
out = []

def row():
    global rp, speed, bpm
    if b[rp] == 0xFE:
        rp = o_rest
    while True:
        c = b[rp]; rp += 1
        if c == 0xFF:
            return
        fl = b[rp]; rp += 1
        if fl & 1:
            c_ins[c] = b[rp]; rp += 1
            c_env[c] = 0; c_key[c] = 1; c_fade[c] = 32768
        if fl & 2:
            t = (b[rp] << 8) | b[rp + 1]; rp += 2
            j, _, st = trg[t]
            if j == 0xFFFF:
                v_addr[c] = 0
            else:
                s0, s1, ll, amp, _ = smp[j]
                v_addr[c] = BASE + s0; v_frac[c] = 0; v_step[c] = st; v_end[c] = BASE + s1; v_ll[c] = ll
                c_amp[c] = amp
        if fl & 4:
            c_key[c] = 0
            if c_ins[c] >= 0 and not ins[c_ins[c]][0]:
                c_vol[c] = 0
        if fl & 8:
            c_vol[c] = b[rp]; rp += 1
        if fl & 16:
            c_pan[c] = b[rp]; rp += 1
        if fl & 32:
            speed = b[rp]; rp += 1
        if fl & 64:
            bpm = b[rp]; rp += 1

def do_tick():
    global tick, acc
    if tick == 0:
        row()
    for c in range(NV):
        i = c_ins[c]
        if i < 0:
            v_l[c] = v_r[c] = 0
            continue
        has, sus, elen, fade, eoff = ins[i]
        e = 64
        f = 32768
        if has:
            e = b[o_env + eoff + c_env[c]]
            if c_env[c] < elen - 1 and not (c_key[c] and c_env[c] == sus):
                c_env[c] += 1
            f = c_fade[c]
            if not c_key[c]:
                c_fade[c] = max(0, f - fade)
        fv = c_vol[c] * e
        fv = (fv * (f >> 7)) >> 8
        V = (fv * c_amp[c]) >> 8
        v_l[c] = (V * (256 - c_pan[c])) >> 8
        v_r[c] = (V * c_pan[c]) >> 8
    tick += 1
    if tick >= speed:
        tick = 0
    acc += (RATE * 640) // bpm
    n = acc >> 8
    acc &= 255
    return n

def sb(a):
    x = b[o_data + a - BASE]
    return x - 256 if x >= 128 else x

def mix(n):
    L = [0] * n; R = [0] * n
    for c in range(NV):
        a = v_addr[c]
        if not a:
            continue
        fr, st, en, ll, vl, vr = v_frac[c], v_step[c], v_end[c], v_ll[c], v_l[c], v_r[c]
        si, sf = st >> 16, st & 0xFFFF
        for k in range(n):
            s = sb(a)
            L[k] += s * vl; R[k] += s * vr
            fr += sf
            a += si + (fr >> 16)
            fr &= 0xFFFF
            if a >= en:
                if ll:
                    a -= ll
                else:
                    a = 0
                    break
        v_addr[c] = a; v_frac[c] = fr
    for k in range(n):
        l = max(-32768, min(32767, L[k] >> MIXSH)); r = max(-32768, min(32767, R[k] >> MIXSH))
        out.append((l, r))

peak = 0
while len(out) < total:
    n = do_tick()
    while n:
        m = min(n, CHUNK)
        mix(m)
        n -= m
out = out[:total]
clip = sum(1 for l, r in out if abs(l) >= 32767 or abs(r) >= 32767 or l == -32768 or r == -32768)
pk = max(max(abs(l), abs(r)) for l, r in out)
rms = (sum(l * l + r * r for l, r in out) / (2 * len(out))) ** 0.5
print('samples %d, peak %d, rms %.0f, clipped %d' % (len(out), pk, rms, clip))
w = wave.open(sys.argv[2], 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE)
w.writeframes(b''.join(struct.pack('<hh', l, r) for l, r in out)); w.close()
if len(sys.argv) > 4:
    open(sys.argv[4], 'wb').write(b''.join(struct.pack('>hh', l, r) for l, r in out))
