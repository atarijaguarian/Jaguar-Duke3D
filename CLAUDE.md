# Duke Nukem 3D E1L1 on the Atari Jaguar — handoff

Start here. **Newest game build: `dukeport_nojs`** (chain since the console-tested gcc: ... -> basin -> jsplit -> dbldoor -> suffer -> fall -> level -> dvoice -> jswitch -> anim -> nuke -> pack -> dline -> menu -> bridge -> fist -> mbox -> dram -> malign -> mfull -> mmain -> nbsize -> snd -> skill -> romspeed -> texcache -> skycache -> romstep -> slopepc2 -> jstore -> jsafe -> nojs, the full list in dukeport_fall's CLAUDE.md; side ROMs: jerryv (Jerry test), slopepc (sloped floors in pieces, off fall); each folder's last CLAUDE.md section says what it adds). This folder (`dukeport_mirror/`; dukeport_mirror = dukeport_enemy + mirrors drawn as dark glass; dukeport_enemy = dukeport_deco + troopers and pig cops standing (Let's Rock), 5 views by angle; bullets stop at them; dukeport_deco = dukeport_spr4 + every map decoration (things in DRAM at $090000, MAXTH 512); dukeport_spr4 = dukeport_reload + sprites keep 4 shade copies too (ref.c follows); dukeport_reload = dukeport_weap + the pistol reloads every 12 shots (FIRSTGUN+4 .. +8); dukeport_weap = dukeport_ctrl + kick, pistol, shotgun, chaingun, RPG, pipe bombs; keypad 1-6, 7 quick kick; their pickups; dukeport_ctrl = dukeport_hud + Budfolk's controls (A jump, B fire, C use / strafe / look, * crouch, Option run, 0 fps, # timer, Pause); dukeport_hud = dukeport_lv4 + health, armor, ammo on the status bar (DIGITALNUM, Duke's places); dukeport_lv4 = dukeport_fan + walls and floors keep 4 shade copies, not 8 (frees ~1.8 MB of cartridge; ref.c follows); dukeport_fan = dukeport_bdoor + the roof vent fan spins (FANSPRITE frames 407-410); dukeport_bdoor = dukeport_tcache + swinging doors drawn as wall sprites once turned (the stall doors vanished); dukeport_tcache = dukeport_sfind + T takes each wall's set-up from V's cache (exact, T -13%); dukeport_sfind = dukeport_wcache + S's chain walk loads each entry one ahead (exact, S -8%); dukeport_wcache = dukeport_ppipe + V's per-wall set-up cached per frame in DRAM (exact, V -20%); dukeport_ppipe = dukeport_wedge + sloped floors: the per-pixel divide pipelined a pixel ahead (exact, P -4%); dukeport_wedge = dukeport_sblit + W's column loop kept in registers, sky fast path (exact, W -9%, +3% fps); dukeport_sblit = dukeport_wfast + sprite columns by the Blitter (DCOMPEN; the console self-test in ../dukeport_blittest passed); dukeport_wfast = dukeport_slopefast + fewer branches/jumps in W; dukeport_slopefast = dukeport_pfast + a leaner exact sloped-floor loop; dukeport_pfast = dukeport_sfast + floor span set-up once per plane; dukeport_sfast = dukeport_fy160 + a faster exact sprite pixel loop; dukeport_fy160 = dukeport_doors + Build's vertical scale FY 160; dukeport_doors = jr6 + every door and switch: sliding doors,
stage curtains, activators, locks, the access card; see README.md's first section) builds on **stage 6 of the JagRacer-style
rebuild**: `dukeport_jr3` (hand-over pipelined, the 68000 diet, the on-screen
stage timer on keypad 1) + a cheaper W (walls). Read
`README.md` for the full history; this file is the working brief.
Folders 2026-11-14: `dukeport/` (reference, never edit), `dukeport_fence`
(last build confirmed on hardware), `dukeport_swing` (newest feature build,
untested on hardware), `dukeport_jr` (= swing + tools, the rebuild's base),
this folder. The other 20 are in `../Archival/dukeport_old/` (the untested
light→swing chain, for a bisect). `dukeport_slope` was locked by another
program and still sits in the SDK folder.

## JagRacer-style rebuild (2026-11-14)

Rules from `../jagracer_analysis/JAGRACER_GPU.md`: the GPU only sets up blits
(~40 instructions each) and the Blitter is never idle; the 68000 builds the
next frame's list while the GPU draws this one (two lists, two flags); tables
replace divides; the 68000 does little.

### What measuring showed (silicon mode, swing, start of the game)
- Whole frame ~14 fields in jagemu (the console showed 5.8-8.6 fps on
  `dukeport_fence`, so jagemu is pessimistic, most likely on the 68000).
- GPU drawing 9.7 fields (V 888, T 494, W 1827, P 829, S ~1240 half-lines),
  **GPU idle 4.1-4.5 fields a frame**: 2.0 fields in the hand-over between
  G_DONE and G_GO (things_to_gpu 1.29, the fps digits 0.57, the rest 0.2),
  2.1-2.4 fields because the 68000's game logic was still running.
- The 68000 per frame: ~6.6 `game_tic`s at ~1.25 fields each (its things
  loop: pickup_tic 65 calls ~0.6, car_tic ~0.5 while the ship flies, boom
  ~0.2, seenine ~0.1), `play()` steps 0.2. ~2000 68000 cycles a thing a tic.
  Tics per frame grow with the frame time: slow frames feed themselves.
- W: only ~20 Blitter-wait spins a blit (~500 blits a frame): W is limited
  by its own work, not the Blitter. Whole-GPU cycle split: divides 4%, jump
  refills 16%, external memory 19%, load stalls 13%, contention 7%. Inside
  W, the top item is `w_scopy` (the SEG copy from DRAM) at 10%. So "tables
  instead of divides" alone would barely help; fewer jumps and less DRAM
  traffic would.

### Stage 1 (this folder): the hand-over, done
`duke.c` only (renderer untouched): the next frame's sprite list is built
into a second buffer (`SPRITES2` $1B1000, `spr_k` picks) while the GPU still
draws — once the GPU's phase (CORE_VARS $F030F4, read as `GPU_PHASE`) has
reached W, when this frame's visits (VQUEUE/VNV) are final — and the fps
digits are drawn after G_GO. The hand-over is now the camera block and the
sector commits. Same sprites as before, same order.
Results: `cmpset.sh` 7 views 0 differing bytes; `vent.sh` and `play3.sh`
(silicon + strict + stale DRAM) run, no strict fault; **`tools/fpsab.sh
dukeport_swing`: 3.33 → 3.83 fps (+15%)** over fields 200-560. Not yet run
on hardware.

### Stage 2 (this folder): the 68000 diet, done
`duke.c` only, game behaviour unchanged. A per-function 68000 profile
(`prof68k.sh` + `func68k.py`) of jr1 showed: `inside()` 20.7%, `pickup_tic`
14.7%, `game_tic`'s own loop + switch 13.3%, things_to_gpu 7.7%, sbar_fps
4.0%, waiting (quiet + pad polls) ~16%. jcc68k's code is weak (loop
variables on the stack, every array address rebuilt, link + movem on every
call: ~19 cycles an instruction under contention). Three exact changes:
- `inside()`: a bounding box per sector (`inside_setup`, after
  `swing_setup`) answers "no" first. Exact: outside the box the crossing
  test flips cnt's sign an even number of times or never. Sectors with a
  swinging door's moving walls get an unbounded box. `tools/insidetest.c`
  (host: `gcc -O2 -o ~/insidetest tools/insidetest.c && ~/insidetest
  data.bin`) checks 16.9 million points over all 317 sectors: all agree.
- `game_tic`: `next_ticker()` finds the next thing that tics with a
  hand-written scan (move.l / btst / dbne) instead of the C loop + switch
  over all 139 things; same order, kinds read as the loop reaches them, so
  things spawned mid-tic behave as before.
- pickups: checked only when Duke's x, y or z changed since the last check
  (`pk_x/pk_y/pk_z`, `pk_ok` reset in things_setup). Nothing in game_tic
  moves Duke, pickups don't move, and only his position decides them.
Results: cmpset 0 differing; vent.sh same end (sector 274), play3.sh 99
frames vs jr1's 62 in the same script, taps.sh fires all 4 rockets; no strict
fault. **`fpsab.sh dukeport_jr1 dukeport_swing`: 6.00 fps vs 3.83 (jr1) vs
3.33 (swing), 10.0 fields a frame ≈ the GPU's 9.7**: in jagemu the GPU is now
the limit and the 68000 waits ~38% of its time. Not yet run on hardware.

### Stage 3 (this folder): the on-screen stage timer, done
Hardware 2026-11-14 with jr2: rooftop ~5 fps steady (the ~1 fps slump at
the ship crash is gone), street standing still ~12 fps. jagemu predicted 6
on the roof, so silicon is slower than jagemu there: the timer shows where.
**Keypad 1 (or 7) toggles it.** Six numbers over WEAPONS/AMMO/INV, in fields
(1/60 s), averaged over half a second, left to right: **V T W P S idle** —
the GPU's time in each overlay, and its idle gap between frames (waiting for
the 68000). From PTIME2 ($18BF00, gpu_core.s's stamps), per frame after G_GO
(`timer_frame`), drawn with the fps (`timer_show`). VC's wrap is measured
(`vc_max`, the highest VC seen in the wait loops), not assumed 525. The
strip is cleared once when shown (each digit paints its own cell: no blink)
and copied back from the bar's picture when hidden. Keypad 1 is bit 27 of
column $81FD by Atari's JAGUAR.INC; jagemu puts it at bit 25 (7 by the INC
table), so both bits toggle. `-DTIMER_ON` starts with it showing.
Checked: jagemu's numbers match ptime's (1.7 0.9 3.5 1.6 1.7-2.1, idle 0.2
once the ship is gone, 6.5 during the crash); keypad toggles on and off;
`regress.sh` clean. Tools: `timershot.sh` (timer build screenshot + the true
PTIME2 values), `keyprobe.sh keys...` (what pad_raw sees for jagemu input
names), `k1probe.sh` (toggle on/off screenshots), `regress.sh` (cmpset +
checkall + normal build).

### Stage 4 (this folder): a cheaper W, done
`gpu_w.s` only; output byte-identical (no `ref.c` change). A per-label W
profile (`PHASE=3 OVL=w python3 tools/phaseprof.py 3000 100`) was flat: the
SEG copy `w_scopy` 10%, `w_row` + `w_clamp` ~25%, the Blitter wait and
register writes ~8%, the rest spread thin. Three changes:
- `w_seg`: the 29-long record copied with 8 DRAM loads in flight before
  their stores (3 rounds of 8, then 5; the loop back is `jump ne,(r11)`, too
  long for jr). A DRAM load is ~16 cycles to use; one at a time it waited on
  each. w_scopy 10% → 4%.
- `w_row` ends in the clamp (`w_rc`) that every caller called next, and is
  called through r24 (was unused; now `movei #w_row,r24` at w_start): one
  call instead of two per row, no movei for the target.
- `w_blitcol` (JagRacer's way): all register values computed before the
  Blitter wait, then only stores, through r14 = A1_BASE indexed in longs
  (`BX_*` equates), r14 put back to WSEG on the way out; the status poll
  reads (r14+BX_BCMD) into r30 (free there: every caller sets r30 before
  its next jump). Small (~1%): the counter had already shown W wasn't
  waiting on the Blitter.
Results (start view, silicon): **W 1827 → 1640 half-lines (−10%)**, frame
9.7 fields; cmpset 7/7 frames and plane buffers byte-exact after each
change; checkall (vent same end, play3, taps all 4 rockets) no strict fault;
**fpsab: 6.17 fps vs jr3's 6.00**. Not yet run on hardware.
What's left at W's top is real work: w_row's multiply/divide (~16%), the
sprite-clip and chain stores (w_zq 5%), the Blitter really busy (wb_wait
4%). More would need different maths (rows stepped by adds along a wall,
1/Z by table): a stage of its own with `ref.c` changed in step.

### Next stages (each a new folder copied from the one before)
5. Read the console's timer (keypad 1) on the rooftop and the street first:
   it says which stage is biggest on silicon (jagemu: V 1.7 T 0.9 W 3.1 P 1.6
   S 2.4). If W/P/S are near jagemu's and the frame is still slow, the
   difference is cartridge reads (ROMSPEED next); if one stage is far bigger
   than jagemu says, that stage next.
6. P floor rows by a distance table (Doom's yslope); S sprites as merged
   blits; 6. V+T pipelined a frame ahead; 7. cartridge ROMSPEED.

### Tools added in this stage
- `fpsab.sh [other folders]` — frames per field, this build vs others (A/B).
- `gpustall.sh` — the GPU's whole-run cycle split (stalls, memory, refills).
- `phaseprof.py [samples] [step]` (env PHASE=3 OVL=w) — sampling profiler:
  cycle split per overlay phase and hot labels in one overlay.
- `idlediag.sh` — GPU idle per frame and the 68000's pieces. It needs
  temporary code in `duke.c` (never ship it): `DG_NOW()` = K_FIELDS * 525 +
  VC, `DG_T(i)` adds the time since the last mark to long i at $18BF40;
  longs 0-3 = GPU idle (G_GO - PTIME2[5]), logic still running, G_DONE→G_GO,
  frame count (summed after G_GO); 4-12 the loop's pieces; 15 dt; 16 tics;
  17-22 game_tic's parts; 24-29 per kind of thing.
- `waitdiag.sh` — W's Blitter-wait spins; needs a temporary counter after
  `wb_waited` in `gpu_w.s` (sums BLIT_GUARD - r13 and a count at $18BF40).
- `repoint.sh` — run after copying the folder: points tools/ at it.
- (stage 2) `prof68k.sh [frames]` → shots/p68.json; `func68k.py [n]` — the
  68000's time per function (cut at link/rts; recognise them by their first
  instructions); `dis68k.sh addr n`, `dishot.sh addr...`, `findasm.py
  words...` (the function holding an instruction), `funcstarts.py lo hi`;
  `checkall.sh` — vent + play3 + taps in one go; `insidetest.c`.

## Where things stand (2026-11-14)

Only E1L1 (Hollywood Holocaust) is ported, built with the Cobweb SDK
(`../cobweb-main`, tools in WSL). Sound, music, menus, network and demos are
stubbed. The game boots on the rooftop and you can play down to the street:
the ship flies off, canisters explode, the vent fan breaks, you drop to the
street, climb the crate route to the RPG, and a rocket opens the theatre.

**Hardware status (the user's console, GameDrive cartridge):**
- `../dukeport_fence` ran (2026-11-13): 320-wide status bar clean; 5.8-8.6
  fps. Seen: theatre entrance/booth near-black, one roof fence panel missing.
- Not yet tested on hardware, in order (each a copy of the one before):
  `../dukeport_light` (sector visibility 240 wraps to 0), `../dukeport_corner`
  (fence sprite 573), `../dukeport_blitfloor` (floor spans by the Blitter),
  `../dukeport_bright` (lights on at load, Duke's sprite shades),
  `../dukeport_floorfade` (floors fade at 4/5 of walls), `../dukeport_switch`
  (light switches on C), this folder (swinging doors, SE 10 auto-close). If one fails on the console, bisect along that chain.
- Earlier fixes all confirmed on hardware: the vent-box freeze (skyreg),
  slopes, fences (chain clipping).

## Speed: the user's target, ~15 fps (Budfolk's port)

The user's plan (2026-11-13): the 68000 runs Duke's game code; Tom draws
walls, floors and sprites (and later runs part of the enemy AI and mixes the
sound); Jerry's DSP prepares every wall for the next frame (and plays the
sound); the Blitter reads every texture pixel straight from the cartridge.
Where the time goes now (jagemu, start view, fields of 16.7 ms): V 1.7,
T 0.9, W 3.6, P 1.9, S 2.4 = ~10.5. In order of payoff:
1. Floors by the Blitter: DONE (dukeport_blitfloor, P -16%). P is now bound
   by its per-row setup (3 divides a span): a per-row distance table
   (Doom's yslope) and cheaper du/dv are next.
2. W: stop the per-column busy-wait (queue the next column's registers while
   the Blitter runs; Doom keeps the GPU computing between blits).
3. Sprites by the Blitter (columns, DCOMPEN for see-through 255).
4. V + T merged, then moved to Jerry for the NEXT frame (pipelined): Jerry's
   bus to DRAM is slow (16-bit), so it should read only the sector/wall data
   it needs and write compact SEG records; the GPU then starts at W.
5. Cartridge timing: MEMCON1 ROMSPEED (Budfolk's boot self-test picks it).

## 160 or 320 columns, toggled with * + # (the user's idea)

Feasible, after the speed work. COLS = 160 is built into every overlay and
table: per-column GPU RAM arrays (W_CLIP, W_KEYS: 1280 bytes now, 2560 at
320, more than W's spare RAM), PB_SIZE, HOLES, CHAIN, SPANS, sprite and wall
projection (x 80), the screen pitch and VMODE (PWIDTH 8 vs 4 for the view;
the bar is already 320 with its own split). It needs COLS from the camera
block at run time, the per-column arrays moved to DRAM (or a second set of
overlays assembled for 320), and both ref.c variants kept byte-exact. 320
costs about twice V/W/P/S: at today's speed ~3-4 fps, so it only makes sense
once 160 is near 15.

## DOS Duke for cross-reference

Real DOS Duke 3D 1.3D is in `../duke3d-dos`. Headless in WSL:
`../tools/dosctl.sh` (Xvfb + xdotool + DOSBox 0.74: start/key/hold/wait/
shot/stop) and `../tools/dosview.sh x y ang [sect|-] [out.png]` (E1L1 with
the player start moved: the camera z matches `cmp_at.sh` exactly; ~30 s).
Windowed: `../run_dos_duke.bat`. FY is 160 since dukeport_fy160 (Build's own;
was 192, 1.2x taller than DOS).

## Next tasks, in order

1. **Hardware test** of the chain above (this folder has all of it).
2. **Doors**: ceiling (20) and swinging (23 + SE 11) doors work, SE 10
   auto-close too. Left: sliding doors (25 + SE 15, 4 sectors), the theatre
   entrance's stretch doors (27 + SE 20, 6, opened by activators of channel
   135 -- the slot switch, sprite 338).
3. **Speed** (see above), one change a folder, each byte-exact against ref.c.
4. Leftovers: the vent fan should spin (FANSPRITE 407, 3 frames); vertical
   scale (FY) vs DOS: ask how it looks on the TV. jcc68k traps to remember:
   no comma-declarations with side effects, no break in braced inner loops,
   statics not zeroed at boot.

## The user's ground rules

- **Every change goes in a NEW folder** (copy the latest, name it for the
  change). Never edit `../dukeport` (the reference template) or old folders.
- One change at a time, so a hardware failure points at one thing.
- The user tests on real hardware; the emulator is not proof (it doesn't
  model PWIDTH, and its Blitter/timing differ from silicon).

## Building and testing (WSL Ubuntu)

Run from PowerShell with full paths; Git Bash mangles WSL paths.

```
wsl -d Ubuntu --cd '/path/to/Jaguar SDK/dukeport_jr4' -- bash build.sh
```
`build.sh` runs `assets.py` (data.bin, ~5 MB of the 5 MB cartridge data
budget), assembles the GPU core and 5 overlays and the DSP, compiles the
68000 C (jcc68k), and writes `duke.j64` (6 MB). Test options:
`-DSTART_X= -DSTART_Y= -DSTART_SECT= -DSTART_ANG= -DSTART_RPG -DONEFRAME`.

`tools/` (edit the folder name inside when you copy the project):
- `cmp.sh [ang]` / `cmp_at.sh x y ang [sect]` — one-frame build; GPU frame
  vs `ref.c` (the C reference renderer mirroring the GPU), byte for byte,
  and W's plane buffers (P's input, rows below the view included).
  **Every renderer change must keep these at 0 differing bytes.**
  `cmpset.sh` runs 7 rooftop views (start, fence, vent box both sides...).
- `vent.sh` — the hardware freeze's walk (into and over the vent box),
  silicon + strict; `taps.sh [dir]` — fire-button taps with the RPG.
- `play3.sh` — silicon + strict + stale-DRAM run, looking around and
  walking; prints frames drawn; `shots/look*.png`.
- `ptime.sh` — per-stage GPU time (V T W P S, in half-lines; 525 = 1 field).
- `film.sh "flags" "ctl cmds;..."` — scripted jagemu session; `peek
  0x17F0E0 --len 20` gives Duke's x, y, z, sector, weapon/ammo.
- `fix.sh gpu_x` — assemble an overlay, auto-fixing jas hazard errors.
- jagemu: `ctl input up,b` (input REPLACES held buttons — list them all);
  `jagemu run duke.j64 --pc-histogram --core gpu|68k` profiles;
  `JAGEMU_BLIT_SETTLE=1` makes Blitter status polls behave like silicon.
- `ref.c` env: REFSWEEP (many views: overflows, undrawn pixels), REFHOLE
  (magenta = undrawn), REFCOL=x (per-column trace), REFCMDS (dump T records).

## How it works (short)

- 68000 (`duke.c`): input, physics (Duke's jump/step rules), doors, game
  logic in 26 Hz tics (things: ship, canisters, fan, rockets, pickups,
  lifts, SE 13 explosive sectors, SE 7 transporter), builds the sprite
  list, commits sector heights between frames. jcc68k never inlines: keep
  hot helpers as macros.
- GPU (`gpu_core.s` + overlays loaded per frame): V visibility (per-column
  nearest wall, visit queue), T wall/plane records, W walls and sky
  (Blitter columns), P floor spans, S sprites (+ fills undrawn holes first).
- DSP (`dsp.s`) keeps the screen: copies the object list each field (the
  68000's video interrupt never fires on this console).
- Screen: 160 x 166 8-bit 3D view + 34-row status bar, VMODE PWIDTH 8
  (each pixel two wide). Textures in the cartridge, 8 pre-shaded copies per
  column; items/explosions full-bright (1 copy) to save space.
- The emulator was patched this session: `cobweb-main/sim/crates/jag-core/
  src/tom/blit.rs` now models UPDA1F (Blitter fractional outer step);
  rebuild with `CARGO_TARGET_DIR=$HOME/cobweb-target cargo build --release
  -p jagemu` in `cobweb-main/sim`.

## Reference material in the SDK folder

- `../jaguar-doom-master` — Jaguar Doom source (Blitter columns r_phase6,
  spans r_phase7, sprites r_phase8).
- `../chocolate duke3d` — Duke's game code (actors.c, sector.c, player.c);
  `../Duke assets` has GAME.CON/DEFS.CON and the GRP contents.
- `../tr1jag` — a Jaguar Tomb Raider port (notes on Blitter/68000 costs).
- Budfolk's video (frames in the old session scratchpad; key facts are in
  the user's memory file): Blitter texture-maps walls/floors/sprites from
  the cartridge, enemies run on the GPU, status bar, ROM timing self-test.

## jr5 (copy of jr4): NTSC/PAL detection fix (HW-confirmed 2026-11-14)
- `CONFIG` was defined as $F00036 (HVS, a write-only video register); silicon read bit 4 as 0 = "PAL". Now $F14002
  (JOYBUTS, bit 4 set = NTSC), per JAGUAR.INC. jagemu unaffected: cmpset 7/7 clean, 9.73 fields, 6.17 fps.
- The code never writes VP/HP: the BIOS sets the real video standard, so the console was ALWAYS 60 Hz NTSC.
  The bug only made field_hz 50 (fps display read 5/6 of the truth; game_tic ran 20% fast) and used PAL
  window centring (VDB/HDB). The timer's field counts were right all along.
- HW timer, jr5 (60 Hz): roof 1.6 0.9 3.2 1.6 1.7 0.2 = 6.6 fps; street 0.8 0.4 1.6 0.9 0.1 0.8 = 13.5 fps and
  0.7 0.3 1.7 1.0 0.1 0.7 = 13.1 fps. jagemu's roof prediction 1.7 0.9 3.1 1.6 2.4: **silicon matches jagemu**
  (no hidden cartridge slowdown). GPU-bound; W is the biggest stage (~35%).
- The same wrong define is in dukeport (reference), other dukeport_*, blamport, cube, cyberattack, risport*, risjuke.
- Next: walls (W).

## jr6 (copy of jr5): a leaner W, output byte-identical
`gpu_w.s` only, no `ref.c` change. Five exact changes, each checked with cmpquick (7/7 views byte-exact):
- `w_row`: Z loaded in a delay slot, the off-screen test falls through on the common path, the clamp's
  return jumps merged; the off-screen row is now -1 / 1024 by n's sign (was -1000 / 1000: both clamp
  to U0 / D0 the same way). Below the eye, the clamp's loads run while the divide does. 1640 → 1513.
- Column set-up: t's divide issued in the branch delay slots, the column's slopes (DZ, DU, DHC) loaded
  while it runs; t kept in r6 over w_row (no reload); yc kept in r9; the sprites' word uses the CLIP
  word's top half saved at w_col (`V_UD`, WV slot 20) instead of rebuilding it.
- Delay slots filled: the sky/plane section (w_chd..w_c9), w_cnext stores V_X for the next column,
  `cmp r1,r0` for w_part / w_sky in the callers' slots, w_part's first load and w_sky's in theirs.
Results (start view): **W 1640 → 1506 half-lines (−8%)**; fpsab **6.50 fps vs jr5's 6.17** (9.23 fields
a frame); regress: vent same end (274), play3, taps all 4 rockets, no strict fault. Not yet run on hardware.
What's left in W is its divides (t, the rows: 3-5 a column, each ~16 cycles waited on), the Blitter's
busy time (wb_wait ~5%), and the per-visit/record copies (w_vclr, w_scopy ~9%). More needs different
maths (rows stepped along the wall, 1/Z per column from a table), with ref.c changed in step.

## doors (copy of jr6, 2026-11-19): every door and switch in E1L1
duke.c + assets.py only, renderer untouched (cmpset 7/7 byte-exact, regress clean, fps 6.55 vs jr6's 6.60
over 1200 fields). Sliding doors (25 + SE 15), the stage curtains (27 + SE 20), Duke's activators and
ACTIVATORLOCKED, every switch sprite (access switch needs the card), swinging doors at Duke's speed (64 a
tic). Rule learned: a sector's extra is 256 at load unless a GPSPEED sets it. Details: README.md's first
section. The "flat" swinging doors are the framing (FY 192 + 166 rows crop the panels' edges), not the
geometry: FY = 160 would match DOS -- ask the user before changing it.

**Speed plan from 42Bastian's poly_engine + our measurements: `OPTIMIZE.md`** (ranked). Short version:
we already overlap set-up with the Blitter as poly_engine does; the cost is GPU work per item. First:
S's pixel loop (exact clean-up, then Blitter columns with DCOMPEN after a hardware self-test), P's per-plane
constants hoisted + one reciprocal per span, jump refills in V/T/P/S (jr6 only did W), T handing W each
edge's rows (jr7's lesson). Not worth it: textures in DRAM, ROMSPEED, phrase mode.

## fy160 (copy of doors, 2026-11-19): FY 192 -> 160
Build's vertical scale; matches DOS's proportions and Budfolk's video (flatter floors, doors' edges on
screen). Every FY-derived constant in P, W, S, ref.c, duke.c changed in step (see README.md's first
section); byte-exact, REFSWEEP clean, fpsab 6.75 vs 6.55. Budfolk's counter on hardware: roof ~16-23 fps,
street ~15-17 (ours 6.6 / 13.5): the roof is where we lose.

## sfast (copy of fy160, 2026-11-20): sprite pixel loop, exact
gpu_s.s only: clamp and flip hoisted out of the per-pixel loop (one divide a column finds the clamp row;
a tail loop draws the clamped texel), ~19 -> 10 instructions a pixel. Byte-exact, REFSWEEP clean, regress
clean. Start view S 1091 -> ~880 half-lines, fpsab 6.95 vs 6.75. W (1510) is now the biggest stage there.

## pfast (copy of sfast, 2026-11-20): floor span set-up per plane, exact
gpu_p.s only: per-plane constants in PV slots 10-22, p_mul inlined. Byte-exact, REFSWEEP clean, regress
clean. P 803 -> 783, fpsab 7.00 vs 6.95. phaseprof: on the start view the sloped-floor pixel loop (ps_pix:
a divide a pixel) is ~36% of P, span set-up only ~15% -- the sloped loop is the next floor target.

## slopefast (copy of pfast, 2026-11-20): sloped-floor pixel loop, exact
gpu_p.s only: the Z-clamped rows (e16 <= E0, PV_E0) are a run at one end of the column, one texel, filled;
shade clamp by sat8. ~45 -> 31 instructions a pixel. Byte-exact, REFSWEEP clean, regress clean. P 783 -> 741.
ps_pix still ~31% of P: the per-pixel divide. Fewer divides need ref.c to mirror the interpolation.

## wfast (copy of slopefast, 2026-11-20): W branches and jumps, exact
gpu_w.s only: sat8/sat16 clamps, w_row inlined for the ceiling/floor rows, w_part falls into w_blitcol.
Byte-exact, REFSWEEP clean, regress clean. W 1510 -> 1449, fpsab 7.10 vs 7.00. What's left in W is spread
thin (jump refills, DRAM stores); bigger gains need structure (OPTIMIZE.md item 4).

## sblit (copy of wfast, 2026-11-21): sprite columns by the Blitter, exact
gpu_s.s: runs of 4+ rows before the clamp are one DCOMPEN column blit (flipped: x = ((h-1+off)<<16)+65535-v,
step -vstep); the GPU draws short runs and the clamped tail after waiting for the Blitter. Byte-exact, REFSWEEP
clean, regress clean. S ~900 -> ~510, fpsab 7.65 vs 7.10. Console 2026-11-21: runs fine, roof crossed 8 fps.

## wedge (copy of sblit, 2026-11-22): W's column loop in registers, exact
gpu_w.s only. Roof start view: 1177 column-visits, 1017 portals, only 180 wall parts: W is portal bookkeeping.
Column values in registers (spilled to WV only around w_part/w_sky), rows inline, sky columns with no sky rows
skip the call, w_seg copies 21 of 29 longs. Parts left in DRAM broke frames 2+ (vent box undrawn): keep the
column loop's reads in GPU RAM. W 1449 -> 1313, fpsab 7.90 vs 7.65. Console 2026-11-22: runs fine, faster; user notices input lag.
Next for W would mean fewer column-visits (OPTIMIZE.md item 6) or non-exact row stepping (needs ref.c).

## tcache (copy of sfind, 2026-11-22)
T takes each wall's set-up from V's cache (exact, T -13%). Byte-exact, regress clean. Console 2026-11-22: runs very well.

## enemy (copy of deco, 2026-11-22)
troopers and pig cops standing (Let's Rock), 5 views by angle; bullets stop at them. Not yet run on the console.

## mirror (copy of enemy, 2026-11-22)
MIRROR (560) tile replaced by generated dark glass in assets.py (no reflection). Not yet run on the console.

## bright (copy of elev, 2026-11-22)
See README. Not yet run on the console.

## dith (copy of shells, 2026-11-22)
shade dither: walls, sprites and sloped planes add a column's offset (bit-reversed x & 7), flat planes a row's, before the level's >> 3, so the 4 shade levels blend in the distance (ref.c follows; byte-exact). Not yet run on the console.

## audio (copy of dith, 2026-11-22)
Sound effects: see README. 32X port study: ../32X/JAGUAR_NOTES.md. Not yet run on the console.

## look (copy of sect, 2026-11-23)
Duke's palette back (brightness level 0; # + up/down still brightens), no shade dither (gpu_w/s/p.s, ref.c from shells), the reload's arm runs off the right and bottom edges as in Duke (the gun may pass the view's edge: the OP clips). Not yet run on the console.

## hand (copy of look, 2026-11-23)
See README. Console 2026-11-23 (look): fps stable on the roof, never below 2. Not yet run on the console.

## gcc (2026-11-23)
See README. Not yet run on the console.
Console 2026-11-23: the gcc build runs well on the user's Jaguar.

## elev2 (copy of gcc, 2026-11-23)
The arcade lift works from outside. C (or keypad 8) on a lift now works for the lift Duke faces, not only the one he stands on (use_plat: door_ahead(17), then door_ahead(16)). Tested: lift 55 (to the arcade) came down from -23552 to 8192 when used from the corridor. Not yet run on the console.

## spclip (copy of elev2, 2026-11-23)
Sprites clipped by a wall a hair behind them. S's wall-depth test (s_find) gets +8 of slack (the depth is stored >> 13), so a switch or sprite flat on a wall is not hidden by that wall; ref.c follows. A safeguard for the theatre's light switches: they render in jagemu (close-up of switch 363), so if any still look missing on the console, note where. Not yet run on the console.

## aim (copy of spclip, 2026-11-23)
Crosshair in the middle, the gun moved right. The hand-held frames sit at Duke's own x (assets.py ox = L // 2; it was 13 columns further left), and Duke's CROSSHAIR (tile 2523) is a fourth OP object centred on column 80, row 83 (VIEW_MID): where bullets go. Object list: view, bar, gun, crosshair, STOP (20 longs). Not yet run on the console.

## wlist (copy of aim, 2026-11-23)
The status bar's weapon list. Duke's weapon_amounts (game.c): rows "2: 48/200" in THREEBYFIVE at Duke's places (96/135/166, rows 182/188/194), the weapon in hand bright (shade 0), held ones shade 12, missing ones shade 21, the slot digit in palette 7. assets.py appends the font (6 shade/palette sets) to the D_SBAR item; duke.c wl_update redraws the block when a weapon or count changes. Shrinker, devastator, tripbomb, freezer show 0/max, dark (not in E1L1). Not yet run on the console.

## inv (copy of wlist, 2026-11-23)
The inventory: pick up, show, use items. First aid, steroids, holoduke, jetpack and night vision (HEATSENSOR, now a pickup) go into the inventory (USER.CON amounts; picked up only if not full) and show in the INV box as Duke draws it: icon, %, ON/OFF (10 patches pre-composed by assets.py), the percentage in THREEBYFIVE. Keypad 8 uses the item shown (with none it opens as before), 9 shows the next. First aid heals to 100 and keeps the rest; steroids double the speed until they wear off (400 tics); jetpack: A up, * down, held 32 over the floor, drains 1 a tic; night vision and holoduke switch on/off and drain (night vision gets a green palette in dukeport_ai; holoduke has no enemies to fool yet). Tested in jagemu: jetpack picked up, 8 lifts Duke, ON 96% drains, off drops him. Not yet run on the console.

## ai (copy of inv, 2026-11-23)
Enemy AI, first step: they fight back. Troopers, crouching troopers and pig cops wake when Duke's view reaches their sector and he is within 6144, turn to face him (8 directions), and shoot when they can see him (a 64-unit ray through the sectors): the trooper's laser 7, the pig cop's shotgun 8-17; nearer hits more often, crouching less. They show their shooting frames (ATROOPSHOOT, ATROOPDUCKSHOOT, APIGSHOOT; 4 shade copies), take Duke's bullets (kick 10, pistol 6-10, shotgun pellet 10, chaingun 9) and blasts (140), have TROOPSTRENGTH 30 / PIGCOPSTRENGTH 100, and die through their dying frames (full-bright) to a body. Duke's armor takes 20-49 %; hits flash the view red; at 0 health the view sinks and A or B (after 2 s) starts him again at the roof with the pistol (world kept). They do not walk yet (no walking frames in the cartridge: 112 KB left). The art is 26 D_PICS entries after the switches (en_pics = count - 26). Tested in jagemu: a trooper 1500 away took Duke from 100 to 16 in 8 s (accuracy lowered after that), eight pistol shots killed it. Not yet run on the console.

## walk (copy of ai, 2026-11-23)
Enemies walk. Awake troopers and pig cops walk towards Duke (seekplayer: 54 units a tic, TROOPWALKVELS / PIGWALKVELS 72 through movesprite) with their 4 walking frames (frame 0 the standing picture, 1-3 new: 30 D_PICS entries, en_pics + 26), stop about 770 from him, and now and then (or when near) stop to shoot. A step is taken only into a sector whose floor is at most 24 up or 32 down with 48 of room and with a point 128 further on in a sector (off walls); blocked, they slide along one axis or take a short random detour. Moving between sectors relinks them in the sector thing lists (th_relink). A crouching trooper stays down until its first shot, then gets up. To make room, every enemy picture (standing, shooting, dying, dead, walking) is stored at half width (every other column; D_PICS lv bit 7, set_pic halves SP_W; their size in the world is unchanged): on the 160-column screen that hardly shows. Cartridge: 35 KB left. Tools: `tools/*.sh` here point at this folder (since dukeport_fix68 the copies' cmp_at.sh pointed at dukeport_audio). Tested in jagemu: a trooper 4500 away woke, walked up and shot Duke from 100 to 51. Not yet run on the console.

## sdoor (copy of walk, 2026-11-23)
Sliding doors drawn. E1L1's sliding doors (sector lotag 25 + SE 15: the access-card door, sectors 219/220, and the one at 15424, 60352-61504, sectors 215/216) were invisible: each door face is a one-sided wall lying exactly on the door sector's own doorway, and V threw out every wall at a depth <= the portal it is seen through. V now keeps a wall level with its portal (gpu_v.s: the `jump eq` after `cmp r9,r7` is gone; ref.c `<` for `<=`). Checked: 0 differing bytes on the 11 usual views plus the two doors (17500 55500 512 295, 15200 60600 0 168); a closed door also stops the view behind it (those views went from ~12 to ~20-23 fps in jagemu). Not yet run on the console.

## sdclip (copy of sdoor, 2026-11-23)
Shut doors block Duke; C opens the door he faces. Three collision/use fixes, all for the doors the user could walk through. (1) clip_move: a wall stops Duke only if he was on its front before the move -- the bathroom stall doors (sectors 79/80) and the pair at x 25728 (53/54) are slabs notched into the room's loop, whose far edge is a wall of the room facing away, and pushing "out" along it carried Duke through the shut door. (2) door_face_near: crossing into a sliding door's sector (lotag 25) is refused while one of its one-sided door faces is within RADIUS (he stood half inside the face). (3) door_scan measures to the door wall itself, not its endless line: the two stall doors share a line and C opened the neighbour's. Tested in jagemu: every shut door stops him; opened with C, the stall doors, 53/54 and 86/87 let him through. regress clean. Not yet run on the console.

## break (copy of sdclip, 2026-11-23)
Urinals, toilets, the hydrant and GLASS walls break. Duke's checkhitsprite: a shot (or blast) turns STALL into STALLBROKE, TOILET into TOILETBROKE (both no longer solid), HYDRENT into BROKEFIREHYDRENT (no water spray yet), with GLASS.VOC (SND_GLASS 27). The broken pictures are the last 3 D_PICS entries (br_pics), stored half width (HALF) to fit. They sit low, so a shot passing up to 48 over one hits it (Duke aims down at them). checkhitwall's GLASS (masked walls with overpicnum 503, never drawn by us) now breaks when a shot crosses it: cstat 0 both sides, no longer solid -- the glass in front of the nuke button (walls 516/519) can be shot out (tested: before, Duke stopped at x 21724; after, he reaches 21852). Cartridge: 5 KB left. Not yet run on the console.

## fly (copy of break, 2026-11-23)
Enemies in the air: the pig cop falls, jetpack troopers fly. Duke's enemies fall to their floor: assets.py puts an enemy above a flat floor on it (pig cop 143 was placed 52 up in sector 227 and could not step down). LIZTROOPJETPACK (1725; sprites 220, 474 at Let's Rock) were drawn as frozen decorations: now enemies of type 3 (AITROOPJETPACK): they fly at Duke (TROOPJETPACKVELS 64 -> 48 a tic, en_fly: any sector that holds them, floor to ceiling - 8), rise or sink 2 a tic towards Duke's eye height (en_hover), shoot as troopers, and drop to the floor to die as troopers. Their picture is ATROOPJETPACK's front view only (1720, full-bright, half width: one D_PICS entry, jt_pics; enemy_view shows it from every side) -- the cartridge had no room for 5 views. The lotag-3 jetpack troopers (skill 3) are no longer drawn as decorations. Tested in jagemu: one woke, flew 650 towards Duke, came down to his eye height and shot him. Not yet run on the console.

## card (copy of fly, 2026-11-23)
The access card goes in: Duke's hand, the switch sound, door sounds. C on the access switch with the card starts player.c's access_incs: the gun drops and Duke's hand holding the card (HANDHOLDINGACCESS 2568 in palette 21, gun frame GF_CARD 31) rises and falls by Duke's access_y over 20 tics; at tic 12 the switch works (sw_flip: the switch picture, its lights and activators -- the door's ACTIVATORLOCKED unlocks, as in Duke; C then opens the door) with SWITCH_ON, and the card is used up. Without the card nothing happens (no switch sound). Duke's two pushing frames (HANDHOLDINGLASER + 1, + 2) did not fit (8 KB left after this one, cropped to the rows that can show). Doors now sound however they are worked (operate_sector): sliding doors and the curtains DOOR_OPERATE3 (edoor10, their MUSICANDSFX), ceiling doors slidoor. Tested in jagemu (TEST_CARD build at the switch, 17300 55700 ang 902): the hand rises with the card, the lock clears. Not yet run on the console.

## cart (copy of card, 2026-11-23)
Data.bin at $820000: ~900 KB more cartridge. The cartridge's first megabyte was the program slot, but the program image (header, boot stub, the 68000 program, which must end below $020000 anyway) uses ~70 KB of it. build.sh now keeps the image's first 128 KB (it stops if anything lies beyond) and puts data.bin at $820000 (assets.py DATA_BASE, engine.h DATA_BASE; was $900000). The data budget is 6,160,384 bytes instead of 5,242,880: 925 KB free. The cart header is jrom's signed universal header, so the rest of the first megabyte is ours. Checked: data.bin sits byte for byte at file offset $20000; it boots and plays in jagemu; all views 0 differing bytes. Not yet run on the console.

## toilet (copy of cart, 2026-11-23)
The trooper on the toilet gets up. LIZTROOPONTOILET (1741, sprite 512 in the stall, sector 311) was a picture. Now an enemy of type 4: it keeps its sitting picture (enemy_view leaves it), bullets stop at it, and once Duke is within 2048 (the stall door hides it) or his view reaches its sector within 6144, or a shot hits it, 24 tics later (GAME.CON: "ifcount 24 { sound FLUSH_TOILET operate ai AITROOPSEEKPLAYER cactor LIZTROOP }") it flushes (flush.voc, SND_FLUSH 28), opens the nearest shut swinging door (its stall's) and is a standing trooper on the floor. Tested in jagemu: the stall door swung open, it came out and shot Duke. Not yet run on the console.

## grate (copy of toilet, 2026-11-23)
The bathroom vent breaks. GRATE1 (595: the vent above the bathroom, sprite 306) is a breakable too (checkhitsprite: BGRATE1 596, VENT_BUST); BR_N 4. Tested: a shot from sector 267 broke it. Not yet run on the console.

## se32 (copy of grate, 2026-11-23)
SE 32: the projector booth's secret wall. SE 32 (a "true drop ceiling"): game.c spawn puts the sector's ceiling down at the effector's z unless its angle is 1536; an activator of its sector raises it back at the sector's GPSPEED. We had none, so sector 158 (between the booth's room 177 and the secret 157) stood open. assets.py now shuts those ceilings in the map data (frame 1 stays as ref.c sees it) and adds D_TRIG kind 5 (sector, ang, speed, shut z, open z); duke.c runs them as lifts of the ceiling (lift_ceil, lift_spd), with DOOR_OPERATE's sound. E1L1 has three: 158 (touchplate 235 in sector 90), 132 (touchplate 217 in 67), 243 (switches 307). Tested: shut at the start, the touchplate raised 158's ceiling from -43008 to -67584. Not yet run on the console.

## sfx (copy of se32, 2026-11-23)
More of Duke's own sounds. 14 more of USER.CON's sounds (43 in all, 263 KB): the troopers fire PRED_ATTACK (gblasr01) instead of the pistol's sound; troopers and pig cops have their own sight (PRED_RECOG / PIG_RECOG, on waking), pain (now and then when hit) and death sounds; Duke grunts when hurt (one of DUKE_LONGTERM_PAIN5-8, at most every 12 tics), DUKE_DEAD when killed; the jetpack's on and off sounds. en_say: louder nearer. Not yet run on the console.

## jet5 (copy of sfx, 2026-11-23)
The jetpack trooper shaded, with its 5 views. Now that there is room: ATROOPJETPACK's 5 views (1720-1724) at the 4 shade levels, half width as the other enemies (JT_N 5; enemy_view picks the view again). Not yet run on the console.

## card3 (copy of jet5, 2026-11-23)
Duke's two card-pushing frames. The access card's animation has all three of Duke's frames again: the hand with the card (tics 1-10), then HANDHOLDINGLASER + 1 (11-15) and + 2 (16-20), each cropped to the rows that can show. Found doing it: the weapons' second DRAM area ($080000) really ends at $090000 (the things' records, TH_RAM, since deco), not $0A0000 as assets.py checked: these frames ran into the thing records (garbage on screen). The card's frames now go to $1A0000 (the old GUN_RAM, 32 KB, unused since weap), and assets.py checks both areas. Earlier folders were within the real limit (61 KB of 64). Not yet run on the console.

## mix (copy of card3, 2026-11-23)
Duke's voice keeps its own mixer voice. The user heard Duke's pain grunts under the troopers' lasers. The DSP gave each new sound the next of its 4 voices in turn, so in a fight the lasers took the voice of Duke's grunt. dsp.s: a request with bit 31 set (duke.c snd_duke) always plays in voice 0; every other sound takes voices 1-3 in turn. Duke's voice: hurt (now full volume), killed, the jump's grunt. The troopers' laser is played at 3/4 of its distance volume. Not yet run on the console.

## twake (copy of mix, 2026-11-23)
The toilet trooper waits for its door. As the user expected (and Duke's actors only wake when the player can see them): the trooper on the toilet stays sitting until its stall door (the swinging door nearest it) turns -- the stall doors are half height, so Duke's view reached the stall over them and our sight ray (64-unit steps) skipped the 32-thick door -- or until it is shot. Tested: still sitting after 10 s with the door shut, up after Duke opened it. Not yet run on the console.

## crawl (copy of twake, 2026-11-23)
Crouching fits through vents. passable() asked for the standing height (38) even crouching, so the bathroom's vent (sector 266, 32 high) could not be entered. Crouching it needs 28 (CROUCH_H 22 + 6), and under a low ceiling Duke stays down as before. Tested: crouching, Duke went from sector 267 through the vent to sector 96 (before: stopped at the opening). Not yet run on the console.

## spray (copy of crawl, 2026-11-23)
Water sprays from broken toilets, urinals, the hydrant. GAME.CON TOILETWATER: a broken toilet, urinal or hydrant spawns a spray (K_SPRAY) at its foot cycling the 4 frames 921-924 a tic, 34 x 34 from a toilet, else 24 x 32, in the broken thing's light (D_PICS: the last 4, sp_pics). No gurgle sound or drinking yet. Tested: shooting the hydrant leaves a blue jet. Not yet run on the console.

## drink (copy of spray, 2026-11-24)
Drink from the water: +1 health, gurgle. Console report on spray (2026-11-24): the hydrant busts and sprays; theatre fine; mixing barely better. GAME.CON TOILETWATER: with Duke alive within RETRIEVEDISTANCE (844), facing the spray, use (C or keypad 8) held, under 100 health and 32 tics since the last sip at that spray: +1 health and DUKE_DRINKING (drink18.voc, Duke's voice). Within 8192 the spray plays WATER_GURGLE (h2ogrgl2.voc, 3 s) again every 78 tics, louder nearer. th_st of a spray: frame bits 0-1, tics since a sip 2-7, gurgle tics left 8-15. Sounds 43, 44 (45 in all, 284 KB). Tested in jagemu: 50 health, shot the hydrant, held C 5 s: 54. Not yet run on the console.

## shade8 (copy of drink, 2026-11-24)
Shade copies at rows 0 8 16 24 (darks lighter). The user found the street's secret corridor (sector 200) dark with its far ceiling cut off black. Against DOS Duke at the same spots: near walls match, but the far ceiling (sector 241, shade 20, visibility 48) and the corridor's end went black where DOS is dim grey. The 4 shade copies were Duke's shade rows 0 9 18 27 while every stage picks copy L = shade >> 3, so shades 24-31 drew at 27 (up to 3 darker than Duke) and 16-17 at 18. assets.py rows4 is now 0 8 16 24: a surface draws at its own shade or up to 7 brighter, never darker; the darkest copy is shade 24 (dark grey, not near black). Data only (the GPU and ref.c pick copies as before); all views 0 differing bytes. Still 4 steps: the hard edges where the copy changes (the theatre's split) remain; dithering or 8 copies would smooth them. Not yet run on the console.

## lift (copy of shade8, 2026-11-24)
Enemies ride lifts and the arcade elevator. The user saw the pig cop on the arcade elevator (sector 55, sprite 493) stay up when the lift went down. plat_tic moved only the floor; lifts_tic moved sprites but not an enemy's th_z (set_pic's source), so it snapped back. ride(sect, d): every thing in the sector moves with the floor, enemies (and dying ones, sprays) their th_z too. Tested (scratch hook starting lift 55): the pig's th_z followed the floor -23552 -> 8192. Not yet run on the console.

## duck (copy of lift, 2026-11-24)
The other voices duck under Duke's. Console: Duke's grunts still under the lasers (the laser sample's RMS is 14k, his pain sounds 8-12k). dsp.s: while voice 0 (Duke's) plays, voices 1-3 play at half (each voice's 8th long, 0/1, is a right shift after its volume, set each sample from voice 0's samples left). The troopers' laser at 5/8 of its distance volume (was 3/4). Tested: Duke's jump grunt set the flag on voices 1-3, cleared when it ended. Not yet run on the console.

## amb (copy of duck, 2026-11-24)
Ambient sounds (MUSICANDSFX). E1L1's MUSICANDSFX sprites that actors.c plays as ambience: WIND_AMBIENCE (sprites 19, 35 -- the roof --, 440), FIRE_CRACKLE (69, 608-610), GENERIC_AMBIENCE11 (441, the projector booth) loop while Duke is within their hitag; WAR_AMBIENCE1 (626) now and then (40-80 s) in sector 258. duke.c amb_tab / amb_tic: the nearest for its range, louder nearer, restarted when it ends (snd_tics from D_SOUND). dsp.s: a 5th voice (4) only for ambience (request bit 30, snd_amb), so it never takes a gun's voice; QTAIL/QNEXT moved to $F1CF00. The water's gurgle uses it too. Sounds 45-48 (49 in all, 365 KB). Not done: the doors' own MUSICANDSFX sounds (DOOR_OPERATE2-4), the roof's WAR_AMBIENCE2 (Duke skips it: sector lotag 10189). Tested: the roof's wind plays in voice 4 and restarts. Not yet run on the console.

## glass (copy of amb, 2026-11-24)
Glass panes drawn; they shatter. Masked walls draw nothing here (a portal). assets.py makes each GLASS (503) and MASKWALL2 (913) masked wall a two-sided wall sprite over its opening (a tile across, floor to ceiling of the opening, the brighter side's shade): the nuke button's pane (wall 516), the theatre entrance (47), the screen (680), a fence (326). Opaque (Duke draws GLASS translucent; we have no translucency). glass_hit removes the pane's sprite and throws 8 GLASSPIECES (1031-1033, full-bright, D_PICS last: gl_pics) that fly and fall as casings (K_SHELL, 30 tics). Tested in jagemu at the nuke button: the pane shows over the button; one shot: glass sound, pane gone, pieces fall. Not done: W_FORCEFIELD (663) walls, palette 2 (red) of the button room. Not yet run on the console.

## chain (copy of glass, 2026-11-24)
Canisters go off one after another. The user: the roof's canisters all blew at once. actors.c SEENINE: only a canister not yet armed (shade not -32) looks for hits; the one hit gets lotag 0, its hitag group is armed, each counting its own lotag down 3 a tic, and blasts no longer reach armed ones. Ours let a blast zero an armed canister's fuse (hit_thing). Now hit_thing ignores armed canisters. Tested (scratch hook hitting a hitag-253 roof canister at tic 50): explosions at tics 51 52 59 60 76 76 93 93 100 (before: 51-61). Not yet run on the console.

## halffade (copy of chain, 2026-11-24)
TEST: half the distance fade. As nofade but each sector's fade factor halved (rounded down): far surfaces darken half as fast; room light and switches as Duke. Sibling of nofade; data only. Run on the console: Console (2026-11-25): the user's pick over nofade -- the theatre darkens when the projector starts, the bathroom lights switch on and off, the lobby works, and the crate-jump secret room on the streets is a little brighter. Build on this folder.

## knuckle (copy of halffade, 2026-11-26)
Duke cracks his knuckles. player.c animateknuckles: as the level starts (and after a respawn, and after 777 tics, 30 s, with no input) Duke cracks his knuckles: knuckle_incs 1-21, frames CRACKKNUCKLES 2324-2327 by knuckle_frames, drawn at Duke's (160, 180) mirrored (myospal orientation 4); knuckle.voc at 10, plus WAITIN03/COMEON02 in Duke's voice after the first 8.5 s; B stops it. The opening pistol reload waits for it. The 4 frames (50 KB) live at KN_RAM $1C0000 (free DRAM below the stack); the hand shows nothing while the level loads (it showed the pistol). Sounds 49-51. Seen in jagemu: knuckles, then the reload. Not yet run on the console.

## shipsnd (copy of knuckle, 2026-11-26)
The burning ship is heard. actors.c DUKECAR: spritesound(WAR_AMBIENCE2) at its tic 4 (WARAMB21.VOC, sound 52; USER.CON flag 16: heard anywhere), in the ambience voice (the roof's wind waits until it ends), and sound(RPG_EXPLODE) at full volume when it crashes (tic 208, ~8 s). Checked in jagemu's sound queue: 52 at the start, the wind back after it, the explosion at ~field 650. Not yet run on the console.

## hinge (copy of shipsnd, 2026-11-26)
Swinging doors hinge and turn as Duke's. Two fixes from the user's console photos (2026-11-26): (1) an opened door showed its handle at the hinge: the panel sprite (bdoor) took the room wall's texture (the door wall's nextwall, which runs b -> a) along the door wall's own axis a -> b, so it was mirrored; assets.py now reverses the axis when the room wall's picture is used (jagemu: a door turned 8 shows its handle where the shut door does). (2) swing_tic turned the doors against t[3] (from the swing build's belief that sector extra was -1); actors.c case 11 turns them by (extra >> 3) x t[3] and premap.c sets every extra to 256 first, so they now turn with t[3]: the stall doors open outward as the user said, checked in DOS Duke (tools/dosstall.sh: shots/dos_st0/1.png, the left stall door swings out towards Duke, hinged at its west end) and in jagemu (shots/st_open.png). Every swinging door (lobby too) now turns the other way from before. -DSWING_TEST turns them the opening way. build.sh writes duke_hinge.j64. Tools: tools/doorshot.sh x y sect ang out [flags], tools/sinkcmp.sh (ours beside DOS), tools/dosstall.sh. The sinks: jagemu draws the washroom counter as DOS does (basins on the counter top, faucets 574 at the back; ours a little darker and 1.2x taller) -- the console photo's black faucet blobs are not seen in jagemu. Not yet run on the console.

## basin (copy of hinge, 2026-11-26)
Floors and ceilings textured the way Build maps them. The user's console photo of the washroom counter (sector 141, floor 575, stat 28: swap, x-flip, smooth; x-panning 56): a basin cut in half at the counter's end; DOS (tools/dosshot.sh, shots/sink3_d.png) shows plain counter there and the basins between the faucets. Build's florscan/ceilscan (engine.c) start a plane that is not wall-relative (stat bit 64 clear) at u = posx, v = -posy: world y runs the texture's v backwards. assets.py plane_frame gave v = +y, so every such floor and ceiling was mirrored in y against Duke (invisible on textures that repeat, and panning then shifts the wrong way: on a swapped plane like the counter the 56 panning moved the basins ~224 units towards the end). plane_frame now uses V = (0, -1) before the swap and flips; wall-relative planes were already right (checked against the engine.c formulas). Data only: the GPU and ref.c read the same frame, so cmpset stays exact. build.sh writes duke_basin.j64. Not yet run on the console.

## jsplit (copy of basin, 2026-11-26)
Jerry works out the next frame's visibility while Tom draws (Budfolk's split). The structural change, in its own ROM at the user's request. The console Jerry test (jerryv: GPU V 0.9 | DSP V 1.0 | DSP V while the GPU draws 1.0 | GPU frame 4.9 | with the DSP 4.9 | 0 mismatches) said it pays. How: once the GPU is past T (phase >= 3: RUNS and WCACHE free) and things_to_gpu has read VQUEUE, duke.c js_kick writes the next frame's camera (x, y, cos, sin, sector, nsect, frame + 1 = the WCACHE stamp T looks for) into JV_CAM ($1BC900) and a new stamp into the DSP's VREQ ($F1CF10). Jerry runs overlay V (dsp_v.s at $F1B700, made from gpu_v.s by mkdspv.py: VOPEN/VBEST/VV in DSP RAM, CAM -> JV_CAM, VNV -> JV_VNV $1BCA0C, the SPANST spacing stores -> JV_PAD $1BC800 (P uses SPANST meanwhile), the end -> V_BACK $F1B060, which stores the stamp in JS_DONE $1BCA08). Before G_GO, js_settle waits for the stamp (8 fields at most: then Jerry is restarted with dsp_boot); if px, py, pang, psect are still those sent, VNV gets Jerry's count and OVTAB[0] points at gpu_nv.s (a 3-instruction stand-in that goes straight to T; the core is unchanged), else the GPU runs V itself. Counters for tests at $17F0C0: frames Jerry did, camera changed, timeouts. dsp.s: the main loop is now V on request in register bank 1 (REGPAGE); the screen's keeper moved into the I2S interrupt (bank 0 r0-r14, after the sample is written): PWIDTH 4 at SPLIT_HL (waiting inside the interrupt when within 4 half-lines; interrupts come every ~2.9 half-lines), and at the top of each field PWIDTH 8, the object list, the CLUT, FIELDS + 1. dsp.bin and dsp_v.bin live in the cartridge's last 64 KB ($DF0000, $DF1000; the 68000 program had no room, as in jerryv). Geometry: Jerry's V reads walls and sectors before the 68000's commits for that frame, so a moving door or lift shows in visibility one frame late. jagemu (start, 539 fields): 84 frames vs basin's 68 (+24%), Jerry 85 of 85, no timeouts, sound intact. The stage timer's V now reads ~0 (the stand-in). tools/jstest.sh [fields] prints the counters. build.sh writes duke_jsplit.j64. Not yet run on the console.

## dbldoor (copy of jsplit, 2026-11-26)
The other half of each double door no longer mirrored. The user's console report on jsplit (2026-11-26): it runs fine, a little faster; the stall doors are right now but the other swinging doors still show their handles backwards once open. Cause: the open-door panel (bdoor) takes the room wall's picture, and Build's x-flip on that wall (wall cstat 8) was ignored. Each double door has it on one face (the panel uses the door sector's longest wall: doors 145, 54, 98 and the single door 143 got a flipped face, so those panels were mirrored; the stall doors' faces have none, which is why hinge fixed them). assets.py reverses the panel's axis once more when that wall has cstat 8. jagemu: each door shut vs turned 8 (tools/panelcheck.sh, tools/pair.sh: shots/cmp_*.png) now shows the same picture. Opened in DOS and ours side by side (tools/doorset.sh, shots/dX1.png vs jX_b.png): the doors swing the same way. build.sh writes duke_dbldoor.j64. Not yet run on the console.

## suffer (copy of dbldoor, 2026-11-26)
Troopers can go down suffering (ATROOPSUFFERING). GAME.CON checktroophit: a trooper killed by a bullet (not a blast), 32 times in 256 (SUF_ODDS; -DSUF_ODDS=256 always, for tests), lies on its back writhing (LIZTROOP + 59, 60, a frame every 5 tics) with LIZARD_BEG (chokn12.voc, sound 53) for 14 frames, or until shot again (PRED_DYING); then ATROOPSUFFERDEAD (58) and dead (54). New kind K_ESUF (bullets still hit it, Duke walks over it, it rides lifts); its 3 pictures are the very last D_PICS (duke.c sf_pics; gl_pics is now sf_pics - GL_N). Left out: BLOODPOOL, PLAYDEAD (a 1-in-4 fake that gets up), stopsound. $17F0CC counts troopers that went down suffering (tests). tools/suftest.sh: the toilet trooper, shots/suf_grid.png. build.sh writes duke_suffer.j64. Not yet run on the console.

## fall (copy of suffer, 2026-11-26)
Fall damage (player.c falling_counter). player.c: while Duke falls faster than 2400 a tic, falling_counter counts tics; at 38 DUKE_SCREAM (DSCREM04.voc, 55); landing (not in a lotag 1 water sector) over 62 kills, over 9 costs counter - (0..3) health with DUKE_LAND_HURT (pain39.voc, 54) and the red flash; armor doesn't help (player.c takes it from extra). Here 2400 a tic is 1040 a field (FALL_MAX 6144 / 2662); fall_f counts fields, tics = fall_f * 26 / fall_hz; the jetpack resets it. $17F0D4 = health | fall_f << 16 (tests). jagemu: walking off the exit bridge (sector 138) to the floor of 154: 21+ fields, 100 -> 85 health. tools/falltest.sh x y sect ang walkfields. build.sh writes duke_fall.j64. Not yet run on the console.

## level (copy of fall, 2026-11-27)
The sounds evened out, Duke's voice on top. The user's call (2026-11-27): even out the sounds; Duke's voice on top, never overpowered. assets.py: each sound to its group's loudness (the loudest 46 ms RMS; the gain also keeps peaks under 32000): Duke's voice 17000, weapons 10000, enemies and the world 8000, ambience 5000 (SND_GROUP / SND_TARGET; sounds.txt lists each sound's loudness and peak before and after). duke.c: Duke's lines that went to the effects voices now use his (voice 0, snd_duke): "Those alien bastards" (SND_PAY) and the weapon-pickup lines (cool01, getsom1a, groovy02, HAIL01). dsp.s (duck): while voice 0 plays, voices 1-4 at a quarter (was half). jagemu recordings (tools/audcap.sh, tools/fightcap.sh: shots/fight_before/after.wav, start_before/after.wav; before = dukeport_fall): the toilet-trooper fight peaked at 32767 (clipped), now 17631; the level start's opening is quieter (the burning ship and war ambience cut most), the wind ~65% louder. build.sh writes duke_level.j64. Not yet run on the console.

## dvoice (copy of level, 2026-11-28)
Duke's lines can't be cut short. The user's console report on level (2026-11-28): Duke's opening line didn't play out. level put SND_PAY on Duke's voice (voice 0), where any later Duke sound replaced it (a jump's grunt). snd_duke is now a function with ranks: 3 dying and the fall scream, 2 his lines (SND_PAY, the 4 pickup lines, the 2 knuckle lines), 1 grunts / pain / drinking; a lower rank is dropped while a higher one still plays (its length from D_SOUND's sample count, 60 fields a second). jagemu (tools/v0.sh: DSP voice 0's pointer after A at the start): level switched to the grunt, dvoice keeps the line. Not yet run on the console.

## jswitch (copy of dvoice, 2026-11-28)
A live switch for the Jerry split (# + 0). The user saw the bathroom glitch on entry and the exit ramp missing on the console (a jsplit-based ROM); jagemu shows both right with the split and without (tools/spotcmp.sh, shots/grid_*.png in dukeport_level). To tell on the console whether Jerry's V is at fault there: hold # and press 0 -- the split goes off (the GPU does V every frame; SND_SWITCH), again -- on (SND_GETITEM). 0 alone still toggles the frame counter. jagemu (tools/swtest.sh): off, Jerry's count stays while frames go on; on, it resumes. Not yet run on the console.

## anim (copy of jswitch, 2026-11-28)
Fires burn and atomic health spins. GAME.CON FIRE / FIRE2 (5 in the map: the dumpster's two in sector 184, one behind the stage curtain, two more): FIRE_FRAMES 2270-2283, a frame every 2 tics, each fire its own phase, full-bright; firestate hurts Duke within 844 when its sector was on view last frame (ifcansee), 32 in 256 a tic, -1. ATOMICHEALTH's picanm 100-115, every 2 tics. 30 pictures at the very end of D_PICS (duke.c an_pics, AN_N). tools/firecap.sh x y sect ang (shots/fire_strip.png: the dumpster from 10200 57000 185 1024). Not yet run on the console.

## nuke (copy of anim, 2026-11-28)
The nuke button ends the level, with a bonus screen. sector.c NUKEBUTTON / actors.c / player.c fist_incs: C facing the button (within 1280) -> lit at 8 tics (NUKEBUTTON + 1), 16 (+2) and Duke's FIST (gun frame 38, at KN_RAM after the knuckles; it moves as animatefist, no zoom), pushed in at fist 26 (+3), at 28 PIPEBOMB_EXPLODE and a white flash (set_palette 64), past 42 the level ends: BONUSSCREEN (3240 as a 160 x 166 picture, D_BONUS item 22) with COMPLETED, TIME m:ss, KILLS k/total, SECRETS s/total in Duke's small font (STARTALPHANUM ' '..'Z', D_FONT item 23), no crosshair; after 2 s A B C or Pause starts the game again through the cartridge's boot stub ($802000). Kills: every enemy death (en_hurt); total: K_ENEMY things + the toilet trooper as placed for the current skill (31). Secrets: sectors lotag 32767 (8); entering one counts it and clears its lotag (player.c), with the pickup flash. The button's 3 frames full-bright, the very last D_PICS (nb_pics). To fit the program image: sec_seen to DRAM $097000, th_lot / th_shot to $097800 / $098000 (cleared by things_setup). Cartridge: ~47 KB left. Difficulty stays as it was (the user: other skills later). tools/nuketest.sh (shots/nk_grid.png, nk_bonus.png). Not yet run on the console.

## pack (copy of nuke, 2026-11-28)
Sprite pictures without padding. Room for the user's Grabbag .mod (intro and difficulty screens, 2026-11-28). The sprite pictures were stored with each column padded to a power-of-two height (pack_tile: H = 1 << log2h), and the sprite stage never reads past row h - 1 (it clamps v there): ~660 KB of padding (sprites 4-shade 2368 KB stored / 1787 KB used, full-bright 309 / 226). assets.py pack_tile (masked): columns at their real height; the picture's 'lh' byte (SP_LH, D_PICS) is now a shift: 0 for 4 shade copies, 2 for full-bright. gpu_s.s: column = picture + ((u << 2 | level) >> SP_LH) * h (a MULT for the shift; u << 2 | 3 < 1300, h < 256: 16-bit operands); ref.c draw_sprite the same; duke.c set_pic / nuke_pic store the byte as it is. data.bin 6.05 -> 5.37 MB: ~710 KB of cartridge free. Checks: cmpset exact; one-frame builds of nuke and pack at the start, the bathroom, the dumpster fire and the street give byte-identical frames (tools/samepix.sh); speed the same (192 frames in 1200 fields at the start, tools/fps3.sh). Next: the .mod (u235se in ../u235se plays MODs on Jerry; for the menus Jerry isn't doing V) once the user puts the file in the SDK folder. build.sh writes duke_pack.j64. Not yet run on the console.

## dline (copy of pack, 2026-11-28)
Duke's opening line plays out. The user's console report (2026-11-28): the start line still cut after "Damn...". tools/v0start.sh (Duke's voice, DSP voice 0, every 10 fields from boot, silicon): at +140 voice 0 held knuckle.voc. dsp.s set QNEXT (the round robin of the effects' voices 1-3) to 0 at its start, so the first ordinary sound after a boot -- the knuckle crack, ~0.5 s in -- took voice 0, Duke's. QNEXT starts at 1 now; the line plays to its end (4.27 s). Not yet run on the console.

## menu (copy of dline, 2026-11-28)
The difficulty menu, with Grabbag. Before the level: SELECT SKILL as Duke draws it (menues.c case 110) on BETASCREEN in titlepal (LOOKUP.DAT; the bar, words and icons matched to titlepal, the picture box-averaged to 160 x 166: picked columns speckled), PIECE OF CAKE / LET'S ROCK / COME GET SOME / DAMN I'M GOOD, spinning nuke icons both sides (D_MENU 25, D_NUKEI 26, D_TPAL 27). Up / down, A B C or Pause picks (a held button counts once let go: the bonus screen's restart). The choice is kept in skill (1-4); the game is still LET'S ROCK's (the user: other skills later). Music: ../grabbag.xm (FT2, 17 channels, 800 KB) -> song.bin (xm2jag.py, 164 KB: the samples it plays, cut at their loops, resampled to the rate they're played at (16 kHz at most), 8-bit with an amplitude each; the cells resolved into events; envelopes a value a tick; D_SONG 24). Jerry runs dsp_m.s ($DF2000, 832 bytes): the I2S interrupt (15.98 kHz, SCLK 25) plays a ring (DRAM $098000, 2048 longs) and keeps the screen (dsp.s's keeper); the main loop mixes up to 256 samples of the 17 voices on the 68000's request. duke.c mus_* plays the song tick by tick (envelopes, fades, panning; the channels in DRAM $09A000: the statics were full); dsp_boot() after the menu puts the game's Jerry back. ref_mus.py renders the same integer steps (shots/ref_mus.wav, to listen to); tools/ringcmp.sh: Jerry's ring equals it sample for sample (4 s, 20 s, 62 s, after the loop). A test build (any flags) skips the menu (build.sh adds -DNOMENU; -DWITHMENU keeps it); tools/menutest.sh, menupng.py, mb.sh. Cartridge: data.bin 5.57 MB (~520 KB left). Not yet run on the console.

## bridge (copy of menu, 2026-11-28)
The bridge to the exit is solid. The user's console photo: no bridge from the corridor to the red room, only the jetpack across. It is four floor sprites (247-250, picture 513, 1024 x 3072 over the street, sector 154: top at -37888, underside at -35840); the port drops floor sprites. Now Duke's floor and ceiling (getzrange's rule) take the blocking ones (D_FSPR 28, 7 in E1L1): in one's rectangle + 164, below his eye it is his floor, above his ceiling; one-sided only from its face. Still not drawn (the GPU has no floor sprites yet: the next change). tools/bridgewalk.sh. Not yet run on the console.

## fist (copy of bridge, 2026-11-28)
The nuke button's fist stays down. The user: the fist flew up and floated in the air. nuke placed it 22 rows above Duke's animatefist (194 + sin((6 + fisti) << 7) >> 9: it took 194 as the place at fisti 0) and kept rows of the picture down to Duke's row 240, while the tile's bottom rows are empty and Duke grows the fist 0.6x - 1.4x (fistzoom) so its wrist leaves his screen. Now Duke's place, the picture down to its last drawn row, and show() keeps that row at or below the status bar (the hand rule of the other hand-held frames). tools/fisttest.sh (shots/fist_strip.png, a frame every 6 fields). Not yet run on the console.

## mbox (copy of fist, 2026-11-28)
The menu no longer starves Jerry. The user's console report on fist (2026-11-28): the menu showed, a garbage column rose at the bottom, then black. Jerry keeps the screen (the display list each field); the 68000 waited for each block of music by polling dsp_m.s's MREQ in Jerry's own RAM, every access holding him up (jagemu doesn't model it; the game's Jerry split waits on DRAM). Now dsp_m.s also writes WRITTEN to DRAM ($097004, WRITTEN_D) and the 68000 waits on that with quiet() between polls; the menu loop rests off the bus each pass; no answer in ~12000 waits restarts Jerry and the music. jagemu: menu, music (ringcmp exact) and game as before. Not yet run on the console.

## dram (copy of mbox, 2026-11-28)
The 68000 never writes into Jerry's RAM while he runs. The user's console report on mbox (2026-11-28): still black after the menu. What else the menu does that the game never did: the 68000 wrote the voice table and the request count into Jerry's RAM ~4700 times a second while he ran (the game's sound queue is in DRAM; its one write there, the Jerry split's stamp, only has to change). Garbled, a request count runs Jerry's clearing and mixing far past his RAM, through memory and the screen: the rising garbage, then black. Now all shared state is in DRAM: REQ ($097008, samples asked for so far), MNV_D ($09700C), the voices VTD ($097100, 8 longs each); Jerry copies them in per request, mixes at most 256 samples and 32 voices whatever he reads, writes the addresses and fractions back, then DONE. jagemu: menu, music (ringcmp exact), game as before. Side test ROM dukeport_nomus (off mbox): the same menu with the game's own Jerry and no music. Not yet run on the console.

## malign (copy of dram, 2026-11-29)
The menu music no longer crashes the 68000. The user's console report on mbbox (2026-11-29): the same garbage over the status bar's rows (a new pattern), then black, and no black box: the 68000 itself had died. jagemu performs a 68000 word read at an odd address (an address error on the chip) and only counts it: m68k_unaligned 25, all at PC $A2F2 (tools/pcwhere.sh), mus_row's trigger number t = (p[0] << 8) | p[1], which GCC merged into one word read (movew) while p, in song.bin's row bytes, is often odd. On the console the first one took the address error, the 68000 ran wild (the garbage) and the screen went. Every music build since menu did it; mnoreq (no mus_pump) didn't. Now the two bytes are read through a volatile pointer. tools/unal.sh: menu + 1500 fields of the game, the count after each (0 and 0). Check it after any new 68000 code. Not yet run on the console.

## mfull (copy of malign, 2026-11-29)
The menu picture fills the screen. The user's console report on malign (2026-11-29): it works, the menu music plays and the game starts. The user asked for the title picture stretched to fill the screen vertically: it was squeezed from Duke's 200 rows into the 3D view's 166 and the status bar's 34 rows were blank. Now the view holds the picture's rows 0-165 as Duke draws them (2 columns averaged into one, no squash; the words and nuke icons at Duke's own places) and its rows 166-199 go in the status bar at their full 320 columns (D_MENUB 29, copied into SBAR_RAM by menu_skill; sbar_setup puts the bar back for the game). tools/menuview.py makes a jagemu frame look as the console shows it (shots/menu_console.png). Not yet run on the console.

## mmain (copy of mfull, 2026-11-29)
The menus at 320 wide, with a main menu and OPTIONS. The user (2026-11-29): the title picture should be drawn like the status bar (320 columns), not 160 stretched; and a menu to start the game (difficulty) or OPTIONS, which only shows the controls. Now three 320 x 200 screens (assets.py, each 64000 bytes in titlepal: rows 0-165 into FB0 at 320 a row, 166-199 into the status bar's place): D_MMAIN 29 (menues.c case 0: INGAMEDUKETHREEDEE at 160,28, PLUTOPAKSPRITE+2, NEW GAME / OPTIONS at y 67 + 16k), D_MENU 25 (case 110, the skills) and D_MOPTS 30 (OPTIONS on MENUBAR, the controls in gametext over the picture at 30%). menu_show(): the view object 320 wide (40 phrases) at BASE_X, the bar right under it; dsp_m.s's VMODE_VIEW is PWIDTH 4 too, so the whole menu is narrow pixels. D_NUKEI: SPINNINGNUKEICON's 7 frames at full size, put at probe()'s 160 -+ 110, y - 4. Up / down, A C or Pause picks, B back, any button leaves OPTIONS. mus_pump mixes at most 2 blocks a call and gathers buttons while it waits (mus_pads): in jagemu after a long run Jerry only just kept up, the ring never filled and the menu stopped answering. spr_done moved to DRAM $1E0000 (the program image was 0x50 bytes over $020000; tools/bigstat.sh lists the largest statics). tools/menutest.sh walks every page into the game. Not yet run on the console.

## nbsize (copy of mmain, 2026-11-29)
The nuke button's pictures drawn at their own sizes. The user's console video on mfull (2026-11-29): the button turned to vertical-line garbage as the fist went in (also in jagemu: tools/fisttest.sh). NUKEBUTTON is 113 x 93, + 1 119 x 97, + 2 and + 3 142 x 110; nuke_pic changed the picture but kept 113 x 93, so S read each column at the wrong length. Now nuke_pic sets the size, the wall sprite's width (tilesizx * xrepeat / 4) and left end (its x offset), and its top and bottom from the bottom it was placed at (nb_z) less its y offset, as Build sizes a wall sprite by its picture. shots/fist_strip.png: AUTO DESTRUCT lit, then pushed in. Not yet run on the console.


## snd (copy of nbsize, 2026-11-29)
The opening reload heard, no jump grunt, Duke's "hm" at a wall. The user (2026-11-29): the pistol reload at the start is no longer heard though his line plays; no grunt on a jump (Duke has none); his grunt when use finds nothing on a wall. The reload (clip out / in, after the knuckles) is queued (tools/startsnd.sh lists the requests) but since dline his start line plays to its end, and every other voice is a quarter loud under his. Now his own weapon sounds (snd(): ids 0-9 but the explosion: fire, kick, clip out / in, cock, select) carry bit 29 (SND_OWN); dsp.s gives that voice's volume bit 13 and skips the duck for it. The jump no longer grunts. Use with nothing to use (switch, swing door, sector, lift, door, nuke) and a wall within 512 ahead at eye height (sector.c checksectors' hits()) and no fountain in front: DUKE_SEARCH (PAIN87, 56), 1 in 16 DUKE_SEARCH2 (WHRSIT05, 57), in Duke's voice. tools/searchtest.sh (START=..., WALK=n), tools/peekvar.sh (a static's value by name). The console's weapon glitches (a grey column for the pistol once, lines on the shotgun reload) were not reproduced: not addressed. Not yet run on the console.

## skill (copy of snd, 2026-11-29)
The four skills play as Duke's. The user (2026-11-29): difficulty next. Duke's skill rules for E1L1 (game.c spawn, sector.c, GAME.CON): an enemy whose map lotag is above the skill isn't there (E1L1: lotag 1 at all skills, 2 from LET'S ROCK, 3 from COME GET SOME); from COME GET SOME an enemy's hit does 1.5x (checkhitsprite); DAMN I'M GOOD (respawn_monsters) stands a dead trooper or pig cop up again after RESPAWNACTORTIME (768 tics) at full strength, unless blown up; its bonus screen shows kills / N/A. assets.py now keeps every trooper and pig cop (lotag <= 4: 363 sprites, 22 more), the lowest skill in the record's lotag bits 12-14 over its angle; things_setup hides the ones above skill (K_NONE, cstat 4); en_fire x 1.5 at 3+; en_hurt marks a kill of 140+ (a blast) as blown up; en_die_tic leaves the others K_EDEAD (17) at skill 4, en_dead_tic stands them up (TRANSPORTERSTAR left out: not in the cartridge). Left out: PIECE OF CAKE's every-other-tic movement and the wider search angles below COME GET SOME (small AI details). ref.c leaves the same enemies out (REFSKILL, 2 as the test builds); a test build takes -DSKILL=n. Enemies placed: 18 / 31 / 53 / 53 (tools/skillcount.sh, as the map's lotags give); tools/respawn.sh (skill 4: the toilet fight's two dead troopers get up; skill 3: they don't). play3 175 frames (snd 184): the GPU's stage times and the 68000's total cycles are unchanged (tools/ptime.sh, tools/profcmp.sh), the count moves a few frames with the layout of code and data. Not yet run on the console.

## romspeed (copy of skill, 2026-11-29)
Budfolk's cartridge speed test at boot. From the GALERIE analysis (../20261203-atari-jaguar-galerie-musikvideo/analysis/FINDINGS.md, his boot at cart $802088, read in boot.dis): before anything reads the cartridge, rom_speed() takes MEMCON1's ROM timing as the console left it and tries the faster ROMSPEED (bits 3-4 set), then, if that passed, bit 7 too: each by his test, the Blitter copying 16 KB of the cartridge from $820000 (256 runs of 64 bytes, $3E00 apart, 0-3 pixels off the phrase; his A1/A2 flags $15820, B_CMD $01800801) at the old timing to $040000 and at the new one to $044000, three times; any long that differs keeps the slower. Our walls and sprites are read from the cartridge by the Blitter, so a faster timing that reads right speeds the frame. Every Blitter wait has a limit; the test's copies are cleared out of the plane buffers after. The menus show ROM before>after and the two tests' differing longs (FFFF: not tried); jagemu doesn't model MEMCON1 (ROM 0000>0098 0000 0000). The boot takes ~0.4 s longer. bx_text takes a row width (bx_w) for the 320-wide menus. sb_y1 moved to DRAM $1E0800 (the program image was 0xE0 over). tools/dramuse.sh: which DRAM a run writes (filled with $A5 first): ~690 KB of $020000-$1FFFFF untouched in the menu and 30 s on the roof. Not yet run on the console.

## texcache (copy of romspeed, 2026-11-29)
The most-drawn wall and floor textures read from DRAM. The user picked a texture cache for the free DRAM (tools/dramuse.sh: ~690 KB never written on the roof). Every wall, floor and sky texel was read from the cartridge, whose bus is slow on the console (cobweb gamedrive.rs: a 68000 copy from it runs at 181 KB/s on silicon; jagemu charges DRAM speed, so it can't show the gain). ref.c's sweep with REFTEX counts the pixels drawn from each picture (tools/texstat.sh: centres 12000 apart over the whole map; tools/texhot.py -> texhot.txt). The sky is half of them (8.4 of 16.2 G) but 256 KB in one piece: no free hole that big yet (the next change). assets.py packs the rest by pixels a byte into the free areas (best fit): $1F8000, $1E1000, after the knuckle and fist frames, $1B2000, $1AB000, $0C8000, $09B000, $08E000 and the three screens' slack past 160 x 166; D_TCACHE 31: the tile table's copy at $1F0000 (above the stack's start) and (picture, DRAM address, bytes) records. 25 pictures, 383 KB: 43% of all pixels drawn (~90% of all but the sky). tc_setup (after the menus, which use the screens' slack) copies the table and the pictures by the Blitter (rom_speed's set-up, 32 KB a run) and points the copy's entries at them; the camera's C_TILES is the copy. The same bytes: frames exact (cmpset 7/7). tools/tccheck.sh: every copy equals the cartridge at the start and after 30 s of play. Not yet run on the console.

## skycache (copy of texcache, 2026-11-29)
The sky read from DRAM too. The sky is half of all pixels drawn (texstat: 8.4 of 16.2 G) and needs 256 KB in one piece (1024 columns of 256 rows). $1C0000-$1FFFFF is made free for it: the stack starts at $1B0000 (crt0.S; it grows into $1AB000-$1AFFFF, free past the status bar; SPRITES starts at $1B0000 itself), knuckle frames 34-36 at $1B2000 (to $1BB240, below JV_CAM), 37 and the fist at $09B000 (KN_RAM2, to $09F310), spr_done and sb_y1 at $08E000 (after the pistol's reload frames), the tile table's copy at $0C8000 (after the overlays). D_TCACHE's record -1 is the sky: tc_setup copies D_SKY there and the camera's C_SKYADDR points at it. The other pictures get the three screens' slack (12 pictures): 359 KB in DRAM, 78% of all pixels drawn (43% in texcache). tools/tccheck.sh (sky too): every copy equals the cartridge at the start and after 30 s of play; cmpset 7/7; tools/knuckshot.sh: the knuckle crack from its new place. Built after the user freed disk space (drive C was full: the first build's ROM copy was cut off and deleted; the November folders' data.bin, duke.j64, prog.j64 and shots/ were deleted at the user's request). Not yet run on the console.

## romstep (copy of skycache, 2026-11-29)
The cartridge speed test tries 6 and 8 cycles too. The user's console report on romspeed (2026-12-04): ROM 1865>1865 3000 FFFF: the GameDrive boots at ROMSPEED 0 (10 cycles a read) and at 5 (Budfolk's only try) every long of the test differed; skycache felt faster on the roof (hard to tell). ROMSPEED's other settings: 01 8 cycles, 10 6 cycles. rom_speed now tries 5, then 6, then 8 (only ones faster than the console's own) and keeps the first that reads right; bit 7 only at 5, as his. The menus show ROM before>after, then the differing longs at 5, 6, 8 cycles and bit 7 (FFFF: not tried). jagemu: 0000>0098 0000 FFFF FFFF 0000. The theatre (the user: under 2 fps entering from the back alley, the doors there glitch in lines and can be seen through) looked into here, not changed: the projector is sector 90 at (22016, 49152); its aisles and seats are sloped (sectors 91, 92: P draws a sloped plane pixel by pixel, a divide each: one aisle view, P 1421 half-lines, 2.7 fields; tools/theaterprobe.sh, slopes.py, projector.py); the back-alley doors are the swinging pair, sectors 53 and 54 at (25744, 45300-45830), drawn as wall sprites once turned (tools/thdoors.py). Not yet run on the console.

## slopepc2 (copy of romstep, 2026-11-29)
Sloped floors and ceilings in 8-row pieces. The user: the theatre crawls (under 2 fps). P drew a sloped plane pixel by pixel, a divide each (the old slopepc side ROM, which did pieces, is gone). Now gpu_p.s, while more than 8 rows of a column's unclamped run are left: Z at the piece's first row and 8 rows on (one divide), u and v at both, stepped (u8 - u0) >> 3 a row, the level the first row's; the last 8 rows or fewer as before (exact, a divide a row), so the clamped ends are unchanged. r16 and r27 are kept in PV 27-28 through a sloped plane (ps_done puts them back), Z8 in PV 29; U0 and V0 reloaded after the pieces. ref.c slope_col the same (SLOPE_Z, SLOPE_PIX): cmpset 7/7 and the sloped views exact (tools/slopeprobe.sh: the cinema aisle, its seats, the roof vent box, sector 169). Stage times (tools/ptime.sh): roof start 2925 -> 2877 half-lines, vent box 2255 -> 2229, the cinema aisle 2150 -> 1942 (P 1421 -> 1212). Only 15% of P there: the aisle view has ~5,700 floor pixels and ~20,000 wall pixels, so P mostly waits on the Blitter's walls. The console's real cost: tools/areatex.sh (pixels by picture around a point, DRAM or cartridge): the roof 7% from the cartridge, the cinema (24000, 47000) 45% (742, 783, 346, 342, 814, 757: out of the cache since skycache). Next: a cache that follows Duke (the cinema's pictures into the sky's block while he is there). play3 170 (layout). Not yet run on the console.

## jstore (copy of slopepc2, 2026-11-29)
Jerry's DRAM stores guarded (V a frame ahead). Found with Budfolk's jagrun (../jaguar-tools): in its cycle-exact mode our frames came out wrong (walls grey or black, 9,597 bytes off ref.c on the roof), in --super exact. Traced stage by stage (tools/gstage.ps1, gstcmp.py, gchk.ps1, gdiff2.py, a memory watch): V runs on Jerry a frame ahead (dsp_v.s from mkdspv.py), and Jerry's long stores to DRAM with no load or store to its own RAM straight after lose the low word (it takes the high word's value; the Almanac measured up to 93 % of longs on a quiet bus). The wall cache's xas << 16 | zas became FFFEFFFE, RUNS lost wall $516's run of columns 67-138. mkdspv.py now puts `store r15,(r15+JV_GUARD)` (VV's long 31, Jerry's RAM) after each of V's 27 non-indexed stores; the 2 in jump delay slots move in front of the jump. jagrun exact now equals ref.c byte for byte; cobweb cmpset 7/7, regression and menu test clean. jagrun with the game's own frame counter (--frame-done 17F028): roof 11.0 fps (the HUD reads 11.2), cinema aisle 18.5, seats 26.4, back-alley door 28.4. Untested on the console: if the console loses these stores too, lost wall runs (see-through walls, lines) and garbled visits (much more work) would follow; the theatre's symptoms may be this. Not done: dsp.s's own long stores (the sound code, jagrun audit at $F1B270) and dsp_m.s. Side folder ../dukeport_b13fix (move rN,rN -> cmpq, Almanac's safe wait) changed nothing in jagrun; not in the chain. Not yet run on the console.

## jsafe (copy of jstore, 2026-11-29)
The cartridge speed test only reports; the boot timing stays. Console report on jstore (2026-12-13): it crashed on the roof: a lot of garbage on screen, Duke's hands speckled, frozen soon after; Grabbag on the title screen glitches badly when the selection moves a lot. Since skycache (the last ROM run on the console) three changes are stacked: romstep (the speed test may take 8 or 6 cycles), slopepc2, jstore. Cartridge reads too fast fit all of it (the hands, textures and the music are read from the cartridge; the menu runs after the test). jsafe: rom_speed still tests and shows ROM before>after (what it WOULD take) and the bad longs, then puts the console's boot timing back. jstore's guard store ($F1C77C, VV's last long) is used by nothing else; the menu's music player (dsp_m.s) is a separate program, untouched by jstore. Not yet run on the console.

## nojs (copy of jsafe, 2026-11-29)
Bisect: jsafe without jstore's Jerry store guard. Console report on jsafe (2026-12-14, video): still broken on the roof: walls as smeared vertical stripes and flat colour slabs, the sky streaked, 15-21 fps on the counter (faster than right, as if drawing the wrong walls). jsafe keeps the boot cartridge timing, so romstep's speed test is not the cause. Left: slopepc2 or jstore. nojs = jsafe with slopepc2's mkdspv.py (no guards); noslope (its sibling) = jsafe with romstep's gpu_p.s and ref.c (no sloped-floor pieces). Both cmpset clean and the menu test clean in cobweb jagemu. Not yet run on the console.

**Console result (2026-12-15): the bisect is settled.** nojs runs fine on the roof (it drops under 3 fps in the
theatre, as before); noslope is broken like jsafe. So jstore's Jerry store guard (`store r15,(r15+JV_GUARD)` after
each of dsp_v.s's DRAM stores) breaks the console, though both emulators were exact with it, and jagrun's exact
mode only matched ref.c with it. Why is not known: the Almanac says a load or store to Jerry's own RAM straight
after the DRAM store protects it. jagrun's model of Jerry's long-store fault does not match this console for this
code. **nojs is the base to build on** (= skycache + the speed test report-only + slopepc2's sloped-floor pieces).
Next for the theatre: the stage timer (# alone) on the console where it crawls: V T W P S and the GPU's idle gap.
