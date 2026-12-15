# Reference: Budfolk's jaguar-tools and the Atari Jaguar Almanac (read 2026-12-12)

Sources: `../jaguar-tools` (package 20261213-0219: jagemu 598ae98, jagcc f05877e),
https://atari-jaguar.com/ai/index.html (knowledge base for AI agents, Markdown files under /ai/),
https://atari-jaguar.com/lab/index.html?preset=duke3d#lab (the bus lab, Duke profile).
The site and the tools are by Budfolk, the same person whose Jaguar Duke port we compare against.
Credit "Budfolk's Atari Jaguar Almanac" in the README if we use its numbers.

## The tools (`../jaguar-tools`, Windows exes, run from PowerShell)

| Tool | Use for us |
|---|---|
| `bin\jagrun.exe ROM --frames N --advise M` | Profiler built on silicon measurements: fps, time per unit, bus share, ranked hints with code addresses. Runs our `.j64` as is. |
| `bin\jagrun.exe ROM --audit --dev 20` | Silicon traps an emulator normally hides (RAM read before written, Jerry long store without a load, cartridge timing too fast, ...). |
| `bin\jagrun.exe ROM --agent` | JSON session: run, break, watch, regs, mem, `dis dsp ADDR N`, `hw blitter`, `timeline`, `blits`, `compare WHATIF`. |
| `--pad F:KEYS,...` | Scripted pad from field F (`200:a,206:none`). Our menu: A, A, A, A reaches the roof. |
| `--start gamedrive`, `--dirty-start SEED` | Start states like the GameDrive menu / random RAM. |
| `tools\b13scan.py FILE.s [--late]` | Finds hardware bug 13 (a register overwritten while its load/div is pending) in JRISC source. |
| `jagasm` / `jaglink` | rmac / rln compatible, byte for byte; `jagasm --opt DIR` reorders GPU/DSP blocks against stalls. |
| `jagcart --boot` | Signed boot block for GameDrive (we already boot, so not needed). |
| `jagcc` (jc language), `jagc` (C to 68000) | Their own languages; not needed for the port. |

### First results on our ROM (duke_slopepc2.j64)

- **Cartridge timing:** jagrun's menu line reads `ROM 1865>1865 3000 3000 3000 FFFF`: it models the
  GameDrive at 10 cycles and predicts that 5, 6 **and** 8 cycles all fail. The almanac agrees: "The GameDrive runs
  at the same timing" as shop cartridges (32 bit, 10 cycles). Our console showed the same 5-cycle failure.
- **Roof start, 600 fields:** 19.3 pictures/s (3.1 fields). Limit "the 68000 and the GPU": 68000 busy 86 %, waiting
  for the bus 42 % of the time; GPU busy 93 %, waiting 17 % on external loads. Hottest GPU wait: `loadb (r10),r11` /
  `storeb r11,(r8)` at $F03148-$F0314C (a pixel loop). DRAM page changes: 54 % of accesses.
- **Audit:** (1) the ROM speed test's own fast-timing blits at $820000 (expected: it is the probe);
  (2) the 68000 reads 48 times from DRAM never written (first PC $0109CE, address $17F250): clear it at boot;
  (3) Jerry long store without a following load, 2527 times, PC $F1B270, early in the run (boot/menu). On silicon
  that corrupts the low word in up to 93 % of stores.
- **b13scan:** 25 hits, all our deliberate `load` then `move rN,rN` read-waits (gpu_p 1, gpu_s 7, gpu_t 10,
  gpu_v 4, gpu_w 2, dsp 1). The almanac: wait by reading the register (`cmpq #0,rN`); `or rN,rN` is not safe,
  and `move rN,rN` writes the register, which is what bug 13 corrupts.
- jagrun draws a grey streaked band across the roof view in every build (skill, texcache, slopepc2), where
  cobweb's jagemu and the console draw the sky and the walls. That is a difference in jagrun's model or in when
  it takes the shot, not something the caches broke.

## Almanac facts that touch this port

- **Cartridge texel (blitter) at 10 cycles: 13.3 cycles; from DRAM: 11.24.** Only 18 % apart. Caching textures in
  DRAM helps the blitter a little, not 2.8 times. The bigger reason to move data is the next rule.
- **"During play only the blitter reads the cartridge."** On Budfolk's consoles, the 68000 or Tom reading the
  cartridge while the blitter textures from it hung the console after 1-3 minutes; Jerry reading it gave wrong data
  and crashes (SM64 port). **Our port does all three:** GPU `loadb` texels for floors / sloped planes from the
  cartridge, the 68000 reads map and sound data there, and `dsp.s` (line 262, the voice decoder) reads voice bytes straight
  from the cartridge. Worth remembering if the console ever hangs after minutes of play.
- Jerry: a long store to DRAM or Tom's RAM needs a load right after it. Space Jerry's DRAM accesses >= 60 cycles.
- Bug 13: after a `div` the danger lasts ~15 instructions, after a DRAM load 1-2 % were still wrong at 40.
- A running 68000 adds ~10 cycles to each of Tom's DRAM loads: let it STOP while Tom draws.
- Write B_COUNT before every blit; set every blitter register yourself (the GameDrive menu leaves values).
- `and`/`or`/`xor` change carry; `sat8` ignores bits 16-23.
- Frame time snaps to whole fields; NTSC field 443,625 cycles; Tom `div` used at once: 19 cycles.

## The bus lab, Duke preset

A one-scanline model of the bus arbiter. The Duke 3D profile (Budfolk's port): **18.9 fps measured, limit the
68000**; 160 columns, quiet scenes; 16.5 in combat; 14.2 / 12.6 at 320 columns. Demand per line: Jerry 5 %, Tom 20 %,
blitter 24 %, 68000 32 %, blitter from cartridge 0 %. Result: bus 83 % in use, a master waiting 39 % of the line,
12 % overhead (176 ticks of page breaks, 33 of 68000 tax on Tom); the 68000 slips 59 %. Its advice: keep data
read together in one DRAM page, put the 68000 in STOP while Tom reads DRAM. Other profiles: SM64 19.1 (blitter
texture reads), Doom 16.0 (Tom), GTA III 15.5 (Tom), Ridge Racer 34 (Jerry).

## Files worth reading next (all Markdown, https://atari-jaguar.com/ai/...)

`start.md` (rules, costs), `measured-silicon.md` (cycle tables), `errata.md` section 9 (GPU/DSP checklist),
`optimization-ledger.md` (what won and lost on silicon), `engine-architecture.md`, `measured-port.md`,
`silicon-traps.md`, `guide-rom.md` (the cartridge), `llms-full.txt` (everything, 532 KB).

## Cinema profile with jagrun (2026-12-12)

No-menu ROMs started in the cinema (`tools/cinroms.sh`, `tools/cinsym.sh`: shots/cin_*.j64, cin_door.sym), 400-field
`--advise` windows:

| Start | fps (jagrun) | Limit |
|---|---|---|
| roof (default start) | 18.8 | 68000 (waits for the bus 41 %) |
| cinema aisle (22272, 47232, sect 91, ang 512) | 13.2 | GPU 93 % busy; sloped-floor piece loop `loadb`/`storeb` hottest |
| cinema seats (same, ang 1536) | 12.3 | 68000 waits for the bus 51 %; blitter 27 % of the bus, 64 % page changes from W's blits |
| hall (24500, 47000, sect 214) | 21.2 | 68000 |
| back-alley door (26600, 45560, sect 94, ang 1024), walking, 6 windows | 10.0-20.0 | 68000 every window |

68000 profile at the door (`profile 25 68k`): `main` 52 % (75 % of it waiting for the bus), its hottest loop
$0104CA-$010528 (a walk over the thing list: `move.l (A3)+`, a type table at $1CB20, `btst`, a jump table);
`sb_unbound` 8 %, `seenine_tic` 7 %, `read_pad` 5 %, `quiet` 5 %, `play` 3 %.

**Caveats:** jagrun draws our walls and floors as flat grey (every build since at least skill), so its model of our
texture reads is not the console's and its drawing costs for this port are suspect. Neither emulator reproduces
the console's under-2 fps: cobweb jagemu ~17 fps, jagrun 10-13 fps in the cinema. The crawl is either an event
(enemies waking, shooting, sounds) or something only silicon does (e.g. the GPU reading the cartridge while the
blitter textures from it, which stalled and hung Budfolk's consoles).

## Why jagrun draws our walls grey (traced 2026-12-13)

- Not the textures: in jagrun's memory the cartridge textures, the DRAM caches (sky at $1C0000) and the boot header
  are byte-identical to data.bin. Not the caches either: `skill` (no caches) shows it too.
- **jagrun `--super` (no pipeline timing) draws the one-frame roof view byte-exact with ref.c; the default
  cycle-exact mode differs in 9,597 bytes (columns 67-138).** So the difference is timing-dependent: in exact mode
  our GPU code computes other results.
- Traced (tools/onejr.sh, onecmp.py, cmdcmp.py, wccmp.py; agent `break gpu`, `regs gpu`, `mem`): T's SEG records
  differ in SG_TN, SG_DTN, SG_ZA (all from r9 = zas). T loads `xas << 16 | zas` from V's wall cache ($07BF68 for
  wall 1531) at gpu_t.s:764 and gets `FFFEFFFE` (exact) against `FFFE0004` (super): the low half is a copy of the
  high half, and memory holds that value at that moment. V's state already differs at its first wall in exact
  mode (U_SECT, U_VX1 garbage-looking in both; W's area $F03A00 differs in what look like timer values).
- Not the `move rN,rN` wait idiom: `../dukeport_b13fix` replaces all 53 with `cmpq #0,rN` (the Almanac's safe wait;
  tools/b13fix.py checks flags) and jagrun's frame is unchanged (9,597 bytes). b13fix builds and matches ref.c in
  cobweb jagemu; its regression and the console are not run.
- Open: whether this is a gap in jagrun's exact model or a real race that silicon hits only sometimes (the
  console draws walls right; the back-alley door's horizontal lines could be such a race). The next step would be
  single-stepping V from its entry (overlays share addresses: filter stops by r15 = VV $F03A80).
- Agent sessions fed from PowerShell: the first line gets a BOM and is rejected; send a `# x` line first.
