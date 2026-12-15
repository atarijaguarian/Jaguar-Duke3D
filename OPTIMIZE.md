# Duke E1L1 Jaguar: ranked frame-rate options (from poly_engine, Doom, JagRacer, Tunnel B1)

The poly_engine source was fetched from GitHub with curl. I read `draw2_txt.inc`, `draw2_phr.inc` and `draw2.inc`; copies are in the scratchpad `pe/` folder. No project files were changed.

## The key number

One field is about 443k GPU cycles. On the roof, W takes 3.2 fields for about 500 blits, which is **about 2,800 GPU cycles per wall blit**. poly_engine's `hline` (draw2_txt.inc) sets up a whole textured span in **about 70 instructions with one `div`**. JagRacer sets up a span in about 40 instructions. We already overlap GPU set-up with the Blitter: jr4's `w_blitcol` computes everything, then waits, then stores, which is the same as poly_engine's `.waitblit`/`.direct` and its CMD store in the `jump (LR2)` delay slot. W's Blitter waits are only about 5%. So **more overlap won't help**. What will help is less GPU work per primitive, and fewer primitives (column×visit pairs, sprite pixels) on the roof.

The roof-vs-street gap per stage (V T W P S idle, in fields):
- roof: 1.6, 0.9, 3.2, 1.6, **1.7**, 0.2
- street: 0.8, 0.4, 1.6, 0.9, **0.1**, **0.8**

S accounts for 1.6 fields of the gap. Everything else is about 2× because the roof has more visits. The street is partly limited by the 68000: idle is 0.8 fields out of 4.6.

## Ranked changes

### 1. S: draw sprites with the Blitter, and tighten the GPU loops first (roof −0.8 to −1.2 fields, about +10–15% roof fps)
- **Files:** `gpu_s.s` (`s_pix`, `sh_row`); `ref.c` is unchanged if the output is exact.
- **What's slow now:** `s_pix` costs about 19 instructions per pixel. That includes 3 branches with `nop`s, a per-pixel clamp to h−1, a per-pixel flip test (`btst #3`), a `movei #PITCH` inside the loop, and a GPU `loadb` from the cartridge. The hole fill (`sh_row`) is a per-pixel DRAM load and store.
- **Step A (exact, low risk):**
  - Hoist the flip out of the loop: base = column + h−1, then `loadb (base − tv)`.
  - Work out once the row where v reaches h−1, so the clamp runs only in a tail loop.
  - Keep PITCH in a register and fill the delay slots.
  - That brings the loop to about 8 instructions.
- **Step B:** one Blitter column per run of rows, reusing W's proven `w_blitcol` (A1 = cartridge column, A1_STEP/FSTEP = vstep, a negative step for flipped sprites), with **DCOMPEN** and PATD = $FFFFFFFF to skip colour 255.
  - DCOMPEN for transparency comes from JagRacer (type 4/5 records, "+DCOMPEN, colour 0").
  - Doom's `r_phase8.gas` issues one blit per post.
  - Blit only the rows before the clamp row; the GPU draws the clamped tail.
- **Risks:**
  - DCOMPEN in 8bpp pixel mode has never run on our silicon. JagRacer and Doom both blit 16bpp. Test it with a self-test ROM first.
  - The 8-bit palette means we can't use Doom/poly_engine's SRCSHADE/IINC lighting.
- **Measure first:** run `PHASE=5 OVL=s phaseprof.py` on the roof to split S into hole fill, column set-up (`s_col` divides, `s_find`) and pixels.
- If set-up dominates instead, add a whole-sprite occlusion test: skip a sprite whose nearest Z is behind the first CHAIN wall in every column it covers. This is exact.

### 2. P: compute per-plane values once, and one reciprocal per span (P 1.6 → about 1.0, −0.4 to −0.6 roof)
- **Files:** `gpu_p.s` (`p_span`, `p_blit`), plus `ref.c` for the reciprocal part.
- **What's slow now:** `p_span` recomputes many per-plane constants for every span: `20<<shift`, log2h/log2w, wmask, hmask, the A1 flags `$30018|…` stored to `(r15+8)`, and the phrase-offset split of the picture base. It also makes 3 divides per span (dist, |du|, |dv|), calls `p_mul` twice through `jump`, and makes 1–4 more divides in `pb_loop` for the wrap cut.
- **The poly_engine pattern:**
  - `triangle:` computes `texture.a` and `luminance.a` once per primitive.
  - `Drawfaces` writes A1_FLAGS/A2_FLAGS once per frame.
  - `hline` makes one `div` (`reci = 1<<15 / width`) followed by `imult` only.
- **Step A (exact):** move every per-plane invariant into `p_plane`/`p_copy`, kept in PV slots or alternate-bank registers (JagRacer keeps its constants in the alternate bank and reads them with one-cycle `movefa`). Write A1_FLAGS only when the plane changes.
- **Step B (ref.c change):**
  - dist = (|H|·FY)·recip[dy] from a 166-entry table (Doom's yslope).
  - du = dist·(RU·k[shift]) with RU·k precomputed per plane, so no divide per span.
  - A sloped plane's per-pixel `div r21,r1` in `ps_pix` stays as it is (see item 7).

### 3. Jump refills and delay slots in V, T, P, S (−0.3 to −0.5 roof, exact)
- **Files:** `gpu_v.s` (71 nop), `gpu_t.s` (87), `gpu_p.s` (66), `gpu_s.s` (87).
- **Why:** jump refills are 16% of all GPU cycles. jr6 applied this treatment to W only and got −8%.
- **How:**
  - Fill delay slots.
  - Make the common path fall through.
  - Hoist `movei #label` out of loops, or use `jr`.
  - Keep base pointers in r14/r15 for `store (rN+n)`, as JagRacer does for the Blitter.
  - Keep constants in the alternate bank.
- **Risks:** jas hazards (`fix.sh` handles them); none for ref.c.

### 4. W: T hands W the wall-edge rows, and W steps them by adds (W −0.3 to −0.5 roof)
- **Files:** `gpu_t.s`, `gpu_w.s` and `ref.c`, changed in step.
- **Background:** jr7 showed stepped rows are exact but lose, because W's per-segment set-up (about 11 divides) cost what it saved. Its own note: "T should hand W each edge's rows at the wall's true ends".
- **The pattern:** poly_engine's `.loop_top`/`.loop_btm` walks edges with `add dx01,x0`, and Doom's walls add `topstep`. T already projects the wall ends, so it can write ya/yb and a 16.16 step into the SEG record. W then does `acc += step` per column and drops `w_row`'s 2–4 divides (about 16% of W before jr7).
- **Costs:** more SEG longs. Note that `w_scopy` grows; it was 4%.
- **Risks:** off-screen and near-plane edges still need the divide path. jr7's tools (`refab.sh`, `refsweep.sh`) already exist.

### 5. Street: remove the 0.8-field GPU idle (street −0.6 to −0.8 fields, about +15–18% street fps)
- **File:** `duke.c`.
- **Why:** the street's GPU waits for the 68000.
- **How:** profile with `idlediag.sh` and `prof68k.sh` on the street.
  - Look at what still runs between G_DONE and G_GO, and in `game_tic` (pickups, cars, things).
  - Move the hand-over work after G_GO (JagRacer's two lists; stage 1 already did this for the sprite list).
  - A per-sector "things here" list would stop the street's game logic from scanning all 139 things.
- **Note:** nothing changes in ref.c. This does nothing for the roof (idle is 0.2 there).

### 6. Fewer and cheaper visits (roof-specific, −0.2 to −0.6, measure first)
- **Why it's the roof's real multiplier:** V, T and W all cost per visit and per column×visit.
- **Per-visit loops in W:** each visit runs `w_vclr` (two DRAM stores plus a CLIP load/store per column) and `w_commit` (another pass over the previous window).
- **Per-blit divides in W:** `wb_loop` does a `div` per blit just to find where v wraps. Test `v + rows·vstep < h<<16` with one `mult` first; most columns don't wrap. This is exact.
- **Lazy plane buffer:** replace the plane-buffer clears with a visit stamp that P checks, so W stops writing PLANEBUF in DRAM.
- **Measure first:** add counters in `ref.c` (visits, column×visits, closed columns) for the roof vs the street.
- **If many visits turn out vertically closed** (`w_col`'s "closed" exit), cull them in T. T has the sector heights: a portal whose opening projects outside its parent's open rows across its window needs no visit. That changes the visit list, so ref.c changes too.

### 7. V+T on Jerry, a frame ahead (theoretically −2.5 roof / −1.2 street; very high effort and risk)
- **Why:** this is the biggest raw gain, already in the CLAUDE.md plan, and it removes the duplicated sector walk.
- **The problems:**
  - Jerry's external accesses are slow, and SECT/WALL (about 100 KB) won't fit its 8 KB.
  - Its bus traffic slows the GPU and Blitter.
  - V's VOPEN/VBEST live in GPU RAM.
  - A realistic Jerry V+T might take 4–6 fields, which is close to the GPU's remaining 6.5, so the gain could be small.
- **Do it after 1–5.** A cheaper first step is merging V and T on the GPU so walls are read and transformed once. The catch is that the bins are 1782 + 2800 bytes against about 2.3 KB of overlay space, so it would have to be split differently.

### 8. Sloped floors with the Blitter (small on average, a big help in the vent-box views)
- **Why:** the Blitter is affine only. poly_engine/JagRacer have no perspective; Tunnel B1's notes list the affine warp as a known flaw.
- **How:** draw a sloped column in runs of 8–16 rows. Each run is one Blitter column with A1 XADDINC and both x and y fractional increments (the texture is column-major, so a screen column walks diagonally in the texture). That needs one divide per run instead of one per pixel.
- **Costs:** the picture changes, so ref.c must mirror the subdivision. It only pays where slopes are visible.

## Cartridge textures, ROM speed and phrase mode: not where the time goes

- **Tunnel B1 (`tb1jag_pix`, `tb1jag_dramtex_pix`):** the speckled texels on hardware were not caused by cartridge reads or ROM timing. `A2F_SCREEN` was $4220 = **XADDPHR**: phrase mode on the destination against an XADDINC source. jagemu hid it. After the fix (TB1PIX), cartridge textures render cleanly on silicon, and that became the main line. DRAM textures gave about +10% in jagemu, but only for Tunnel B1's Blitter-bound D stage (Blitter 19% of its GPU time).
- **Our case:** jr5 found silicon matches jagemu ("no hidden cartridge slowdown"), and W's Blitter waits are only about 5%. So copying textures to DRAM (impossible anyway: 5 MB versus 2 MB of DRAM), or a faster MEMCON1 ROMSPEED, would gain little.
- **ROMSPEED risk:** a faster setting risks the GameDrive misreading on Blitter reads; Budfolk's self-test picks 10/5/2 clocks. Leave it alone unless a profile shows Blitter waits growing after items 1–4.
- **The one exception:** GPU per-pixel cartridge `loadb` in `s_pix` and `ps_pix`. Item 1 removes the sprite case.
- **Phrase mode** (`draw2_phr.inc`) only works for flat or Gouraud fills: PATDSEL, B_GOURD, four intensities stored per phrase. Never use it for textured blits (the Tunnel B1 lesson). The only possible use here is constant-colour fills, and we have almost none.

## Other poly_engine details worth copying

- **One-poll fast path:** `load (blitter+$38)` once, `jr nz,.direct`, and a spin loop that bumps a counter (`dump0.a`) only when it really waits. That's cheaper than our BLIT_GUARD decrement on every spin, and it's a free wait meter.
- **`normi` before `div`** gives a full-precision reciprocal (`normi dy02,tmp1; sh; div`), then `imult` and `sha` by the same shift. That's how one reciprocal serves x, u and v together (items 2 and 4).
- **No mid-frame Blitter flag changes:** A1/A2 flags and A2_BASE are written once per frame; per span it writes only PIXEL, FPIXEL, BASE, INC, FINC, COUNT and CMD.

## Suggested order

1. Items 3 and 1 Step A: exact and cheap.
2. Item 1 Step B, after a DCOMPEN 8bpp hardware self-test.
3. Item 2.
4. Item 5 for the street.
5. Item 4.
6. Item 6, after the ref.c counters.

Items 7 and 8 are last. Each change goes in its own folder, with cmpset at 0 differing bytes and fpsab against jr6.
