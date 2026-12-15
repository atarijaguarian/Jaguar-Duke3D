#!/bin/sh
# gcc68k.sh [-Dflags]: (gcc) duke.c -> duke.bin with GCC 15 for the 68000
# (Ubuntu's m68k cross compiler unpacked in ~/m68kgcc), jcc68k's runtime for
# the 32-bit multiply / divide (libgcc's calling convention), linked at $4000.
set -e
export LD_LIBRARY_PATH=$HOME/m68kgcc/root/usr/lib/x86_64-linux-gnu
G=$HOME/m68kgcc/root/usr/bin/m68k-linux-gnu
COBWEB=${COBWEB:-$HOME/cobweb-target/release}
CF="-mcpu=68000 -O2 -ffreestanding -fno-pic -fomit-frame-pointer -fno-strict-aliasing -fwrapv -fno-common -nostdlib -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast"
$G-gcc $CF -DGCC68K "$@" -Wa,--register-prefix-optional -c duke.c -o duke.o
$G-gcc -mcpu=68000 -c crt0.S -o crt0.o
$G-gcc -mcpu=68000 -c blobs.S -o blobs.o
"$COBWEB/jcc68k" --runtime -o jrt68k.s
"$COBWEB/jas" jrt68k.s --68000 --elf-obj -o jrt68k.o > /dev/null
$G-ld -T link.ld -o duke.elf crt0.o duke.o blobs.o jrt68k.o
$G-objcopy -O binary duke.elf duke.bin
end=$($G-nm duke.elf | awk '$3 == "_end" {print $1}')
if [ $((0x$end)) -gt $((0x20000)) ]; then echo "duke.elf ends at \$$end: past \$020000 (the plane buffers)" >&2; exit 1; fi
echo "gcc68k: duke.bin $(wc -c < duke.bin) bytes, statics to \$$end"
