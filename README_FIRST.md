# Duke Nukem 3D, E1L1 (Hollywood Holocaust), on the Atari Jaguar: read this first

A homebrew port of Duke Nukem 3D's first level to the Atari Jaguar, running on a real console from a GameDrive
cartridge. This folder is the source of the newest build that works on that console (`dukeport_nojs` in the
development tree), shared to ask for help from people who know the Jaguar.

**No game data is included.** Duke Nukem 3D's maps, art, sounds and music belong to their owners; you need your own
copy of the game (see "Layout" below). Built ROMs and screenshots are left out for the same reason.

## What it is

- **68000** (`duke.c`, GCC 15): input, Duke's movement and physics, doors, lifts, switches, enemies, weapons,
  pickups, menus, the status bar; game logic in 26 Hz tics.
- **GPU (Tom)**: the renderer, a resident core (`gpu_core.s`) that loads five overlays per frame into its 4 KB:
  V visibility (`gpu_v.s`), T wall and plane records (`gpu_t.s`), W walls and sky as Blitter columns (`gpu_w.s`),
  P floors and ceilings (`gpu_p.s`), S sprites (`gpu_s.s`).
- **DSP (Jerry)**: sound effects and music (`dsp.s`, `dsp_m.s`), and V run a frame ahead (`dsp_v.s`, generated from
  `gpu_v.s` by `mkdspv.py`).
- **Screen**: 160 x 166, 8-bit, each pixel two clocks wide, plus a 34-row status bar.
- **`ref.c`**: a C reference renderer that mirrors the GPU's arithmetic exactly. Every renderer change is checked
  against it byte for byte (`tools/cmp_at.sh`).

On the console it plays from the rooftop to the street and into the theatre, at roughly 8-11 fps on the roof.

## Layout and tools

The scripts expect this folder to sit next to the game data and the tool chains:

```
some folder/
  duke3d_jaguar_share/   this folder
  Duke assets/           the files of DUKE3D.GRP (E1L1.MAP, TILES*.ART, PALETTE.DAT, LOOKUP.DAT,
                         TABLES.DAT, DEFS.CON, GAME.CON, *.VOC, ...)
  grabbag.xm             the menu music as an XM module (song.bin is made from it once)
  jaguar-tools/          optional: Budfolk's jagrun (only for tools/g*.ps1)
```

- **Cobweb SDK** tools (`jas`, `jrom`, `jagemu`) in `$HOME/cobweb-target/release`, or set `COBWEB`.
- **m68k GCC** under `$HOME/m68kgcc` (see `gcc68k.sh`), and Python 3. Everything runs in Linux / WSL.

Build: `bash build.sh` writes `duke.j64`. Check the renderer: `bash tools/cmp_at.sh -24012 14788 0 274`
(the rooftop start) must report 0 differing bytes.

## The documents

- `README.md`: the full history, one section per build, each saying what changed and what the console showed.
- `CLAUDE.md`: the working brief. The port was developed with an AI coding assistant (Claude Code); this file
  is its handover notes. "The user" in it is the project's owner, who tests every build on a real Jaguar.
- `OPTIMIZE.md`: speed notes. `REFERENCE_almanac.md`: notes from Budfolk's Atari Jaguar Almanac
  (https://atari-jaguar.com/ai/) and his tools, with results on this code.

## Where help is wanted

1. **The theatre crawls on the console (under 3 fps)**, while both emulators (Cobweb's jagemu and Budfolk's
   jagrun) run the same spots at 17-28 fps. The cause is unknown. The on-screen stage timer (`#` alone) shows the
   GPU's time per overlay (V T W P S) and its idle wait for the 68000.
2. **Jerry's long stores to DRAM.** In jagrun's cycle-exact mode, `dsp_v.s`'s stores lose their low word (it takes
   the high word's value), which garbles the walls. Adding a store to Jerry's own RAM straight after each one, the
   remedy the Almanac gives, fixed it in jagrun but **broke the real console** (walls smeared into stripes). This
   build has no such guard and runs fine. Why the guard broke it is not known.
3. **Cartridge reads during play.** The Almanac says only the Blitter should read the cartridge while a game runs.
   Here the GPU reads floor texels from it, the 68000 reads map and sound data, and the DSP reads voice samples.
4. **A door glitch**: the swinging double door off the back alley shows horizontal lines and can be seen through.
5. **Speed**: the 68000 waits for the bus 40-57 % of the time (jagrun `--advise`).

## Credits

- Budfolk's Atari Jaguar Almanac (https://atari-jaguar.com/), whose measured hardware notes and tools shaped
  much of this work, and whose own Jaguar Duke port set the target.
- The Cobweb SDK; the Jaguar Doom source (the Blitter column recipe); Chocolate Duke3D (the game code reference).
- Duke Nukem 3D by 3D Realms. This project is a fan port and includes none of the game's data.

No license has been chosen for this code yet.
