#!/bin/sh
# Build the Duke Nukem 3D (E1L1) Jaguar port (run inside WSL):  bash build.sh
# Converts the map and pictures into data.bin, assembles the GPU core and its
# three overlays and the DSP screen keeper, compiles the 68000 side, and
# packages duke.j64 for the GameDrive: the 1 MB program image, then data.bin
# at $820000 ((cart): it was $900000; the program image uses ~70 KB of its 1 MB).
set -e
COBWEB=${COBWEB:-$HOME/cobweb-target/release}
cd "$(dirname "$0")"
ASSETS="../Duke assets"

budget() {   # file, max bytes
    size=$(wc -c < "$1")
    if [ "$size" -gt "$2" ]; then echo "$1 is $size bytes: over its $2-byte slot" >&2; exit 1; fi
    echo "$1: $size / $2 bytes"
}

# (menu) Grabbag for the difficulty menu: song.bin from ../grabbag.xm (once:
# xm2jag.py takes ~12 s; delete song.bin to make it again)
[ -f song.bin ] || python3 -I xm2jag.py ../grabbag.xm song.bin
python3 -I assets.py "$ASSETS" data.bin
"$COBWEB/jas" gpu_core.s --gpu --org 0xF03000 -o gpu_core.bin --map gpu_core.map
budget gpu_core.bin 240                       # $F03000 .. CORE_VARS ($F030F0)
awk '$2 == "next_phase" { print $2 "\tequ\t$" $1 }' gpu_core.map > gpu_core.inc
"$COBWEB/jas" gpu_v.s --gpu --org 0xF03100 -o gpu_v.bin --map gpu_v.map
budget gpu_v.bin 2432                         # OVL .. VV ($F03A80)
"$COBWEB/jas" gpu_t.s --gpu --org 0xF03100 -o gpu_t.bin --map gpu_t.map
budget gpu_t.bin 3584                         # OVL .. TV ($F03F00)
"$COBWEB/jas" gpu_w.s --gpu --org 0xF03100 -o gpu_w.bin --map gpu_w.map
budget gpu_w.bin 2304                         # OVL .. WSEG ($F03A00)
"$COBWEB/jas" gpu_p.s --gpu --org 0xF03100 -o gpu_p.bin --map gpu_p.map
budget gpu_p.bin 2784                         # OVL .. SPANS ($F03BE0)
"$COBWEB/jas" gpu_s.s --gpu --org 0xF03100 -o gpu_s.bin --map gpu_s.map
budget gpu_s.bin 2944                         # OVL .. DV ($F03C80)
"$COBWEB/jas" dsp.s --dsp --org 0xF1B000 -o dsp.bin --map dsp.map
budget dsp.bin 1792                           # $F1B000 .. dsp_v ($F1B700)
# (jsplit) overlay V as Jerry's program, a frame ahead (mkdspv.py), and the
# GPU's stand-in for V on the frames Jerry did (gpu_nv.s)
"$COBWEB/jas" dsp_m.s --dsp --org 0xF1B000 -o dsp_m.bin --map dsp_m.map
budget dsp_m.bin 2048                         # (menu) duke.c copies 2 KB from $DF2000 to $F1B000
python3 -I mkdspv.py gpu_v.s dsp_v.s
"$COBWEB/jas" dsp_v.s --dsp --org 0xF1B700 -o dsp_v.bin --map dsp_v.map
budget dsp_v.bin 2304                         # $F1B700 .. VOPEN ($F1C000)
"$COBWEB/jas" gpu_nv.s --gpu --org 0xF03100 -o gpu_nv.bin --map gpu_nv.map
# (gcc) the 68000 code by GCC (gcc68k.sh); JCC=1 for the old jcc68k build
# (menu) a test build (any flags) skips the difficulty menu (-DWITHMENU keeps it)
if [ -n "$JCC" ]; then "$COBWEB/jcc68k" duke.c "$@" ${1:+-DNOMENU} --prog --bin -o duke.bin; else sh gcc68k.sh "$@" ${1:+-DNOMENU}; fi
size68=$(wc -c < duke.bin)
# program + data from $4000 must end below the plane buffers ($020000)
if [ $((0x4000 + size68)) -gt $((0x20000)) ]; then
    echo "duke.bin is $size68 bytes: it would reach the plane buffers" >&2; exit 1
fi
"$COBWEB/jrom" duke.bin -o prog.j64
if [ "$(wc -c < prog.j64)" -ne 1048576 ]; then
    echo "prog.j64 is not 1 MB" >&2; exit 1
fi
# (cart) the program image's first 128 KB (the header, the boot stub and the
# 68000 program, which must end below $020000 anyway), then data.bin at $820000
if [ -n "$(tail -c +131073 prog.j64 | tr -d '\000' | head -c 1)" ]; then
    echo "prog.j64 uses more than its first 128 KB" >&2; exit 1
fi
head -c 131072 prog.j64 > duke.j64
cat data.bin >> duke.j64
rm -f prog.j64
total=$(wc -c < duke.j64)
pad=$(( (1048576 - total % 1048576) % 1048576 ))
head -c "$pad" /dev/zero >> duke.j64
total=$(wc -c < duke.j64)
if [ "$total" -gt 6291456 ]; then echo "duke.j64 is $total bytes: over 6 MB" >&2; exit 1; fi
# (jsplit) the DSP programs in the cartridge's last 64 KB: dsp.bin at $DF0000,
# dsp_v.bin at $DF1000 (duke.c CART_DSP, CART_DSPV)
if [ $((131072 + $(wc -c < data.bin))) -gt $((0x5F0000)) ]; then echo "data.bin reaches \$DF0000" >&2; exit 1; fi
if [ "$total" -ne 6291456 ]; then echo "duke.j64 is not 6 MB: no room at \$DF0000" >&2; exit 1; fi
dd if=dsp.bin of=duke.j64 bs=4096 seek=$((0x5F0000 / 4096)) conv=notrunc status=none
dd if=dsp_v.bin of=duke.j64 bs=4096 seek=$((0x5F1000 / 4096)) conv=notrunc status=none
dd if=dsp_m.bin of=duke.j64 bs=4096 seek=$((0x5F2000 / 4096)) conv=notrunc status=none   # (menu) $DF2000
echo "built duke.j64 ($((total / 1048576)) MB)"
# (romname) a normal build (no test flags) also as duke_<change>.j64, named
# for this folder, for the GameDrive's SD card
if [ $# -eq 0 ]; then
    name="duke_$(basename "$(pwd)" | sed 's/^dukeport_//').j64"
    cp duke.j64 "$name"
    echo "copied to $name"
fi
