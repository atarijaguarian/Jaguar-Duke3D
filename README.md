# Duke Nukem 3D — E1L1 on the Atari Jaguar (step 1)

Personal port of the first map (Hollywood Holocaust), built with Cobweb from
the ungrouped assets in `../Duke assets`. It boots straight onto the rooftop
start. No sound, menus, network, demos, sprites or monsters yet.

| File | What |
|---|---|
| `duke.j64` | **cartridge image for the GameDrive** (6 MB: program, then data at `$900000`) |
| `build.sh` | rebuild everything (in WSL: `bash build.sh`; `-DONEFRAME` draws one frame and stops) |
| `assets.py`, `buildfmt.py` | E1L1.MAP, the ART tiles, palette and sine table into `data.bin` |
| `engine.h` | memory layout and record formats shared by all parts |
| `duke.c` | 68000: boot, joypad, movement/collision/gravity, doors, pistol, camera block |
| `gpu_core.s` | GPU resident part: runs the four overlays per frame |
| `gpu_v.s` | overlay V: visibility: per column, the nearest wall past the portal; sector visits for exactly the columns a portal owns |
| `gpu_t.s` | overlay T: the SEG and PLANE records for V's runs (view space, near clip, projection, heights, textures) |
| `gpu_w.s` | overlay W: walls and sky, column by column, per-column clipping |
| `gpu_p.s` | overlay P: floors and ceilings as perspective spans |
| `gpu_s.s` | overlay S: sprites (face and wall-aligned), far to near, clipped per column to their sector's visit |
| `dsp.s` | DSP: keeps the screen (object list, CLUT) every field (from the BLAM! port) |
| `ref.c` | host reference renderer: same records and fixed-point maths; `gcc -O2 -o ref ref.c && ./ref data.bin out.png` |
| `fixhaz.py` | inserts the `move rN,rN` settles jas asks for |

## Controls

D-pad up/down move (always at Duke's sprint speed for now), left/right turn. **A** fire, **B** jump, **C** open doors
(ceiling doors, lotag 20). Keypad 4/6 strafe, 2/8 look down/up, 5 look ahead.

## How it draws

320x200, 8 bits, rendered as 160 double-width columns. Textures are stored
in the cartridge with 8 pre-shaded copies of each column (Build shade tables
0, 4, ... 28), so the pixel loops do no palette lookups. Visits go breadth
first through portals with a window of columns each; within a visit the
nearest wall wins each column; a child visit only draws where its parent's
nearest wall was its portal.

## dukeport_nojs (2026-11-29) -- bisect: jsafe without jstore's Jerry store guard

A copy of `../dukeport_jsafe`. Console report on jsafe (2026-12-14, video): still broken on the roof: walls as smeared vertical stripes and flat colour slabs, the sky streaked, 15-21 fps on the counter (faster than right, as if drawing the wrong walls). jsafe keeps the boot cartridge timing, so romstep's speed test is not the cause. Left: slopepc2 or jstore. nojs = jsafe with slopepc2's mkdspv.py (no guards); noslope (its sibling) = jsafe with romstep's gpu_p.s and ref.c (no sloped-floor pieces). Both cmpset clean and the menu test clean in cobweb jagemu. build.sh writes duke_nojs.j64. Not yet run on the console.

## dukeport_jsafe (2026-11-29) -- the cartridge speed test only reports; the boot timing stays

A copy of `../dukeport_jstore`. Console report on jstore (2026-12-13): it crashed on the roof: a lot of garbage on screen, Duke's hands speckled, frozen soon after; Grabbag on the title screen glitches badly when the selection moves a lot. Since skycache (the last ROM run on the console) three changes are stacked: romstep (the speed test may take 8 or 6 cycles), slopepc2, jstore. Cartridge reads too fast fit all of it (the hands, textures and the music are read from the cartridge; the menu runs after the test). jsafe: rom_speed still tests and shows ROM before>after (what it WOULD take) and the bad longs, then puts the console's boot timing back. jstore's guard store ($F1C77C, VV's last long) is used by nothing else; the menu's music player (dsp_m.s) is a separate program, untouched by jstore. build.sh writes duke_jsafe.j64. Not yet run on the console.

## dukeport_jstore (2026-11-29) -- Jerry's DRAM stores guarded (V a frame ahead)

A copy of `../dukeport_slopepc2`. Found with Budfolk's jagrun (../jaguar-tools): in its cycle-exact mode our frames came out wrong (walls grey or black, 9,597 bytes off ref.c on the roof), in --super exact. Traced stage by stage (tools/gstage.ps1, gstcmp.py, gchk.ps1, gdiff2.py, a memory watch): V runs on Jerry a frame ahead (dsp_v.s from mkdspv.py), and Jerry's long stores to DRAM with no load or store to its own RAM straight after lose the low word (it takes the high word's value; the Almanac measured up to 93 % of longs on a quiet bus). The wall cache's xas << 16 | zas became FFFEFFFE, RUNS lost wall $516's run of columns 67-138. mkdspv.py now puts `store r15,(r15+JV_GUARD)` (VV's long 31, Jerry's RAM) after each of V's 27 non-indexed stores; the 2 in jump delay slots move in front of the jump. jagrun exact now equals ref.c byte for byte; cobweb cmpset 7/7, regression and menu test clean. jagrun with the game's own frame counter (--frame-done 17F028): roof 11.0 fps (the HUD reads 11.2), cinema aisle 18.5, seats 26.4, back-alley door 28.4. Untested on the console: if the console loses these stores too, lost wall runs (see-through walls, lines) and garbled visits (much more work) would follow; the theatre's symptoms may be this. Not done: dsp.s's own long stores (the sound code, jagrun audit at $F1B270) and dsp_m.s. Side folder ../dukeport_b13fix (move rN,rN -> cmpq, Almanac's safe wait) changed nothing in jagrun; not in the chain. build.sh writes duke_jstore.j64. Not yet run on the console.

## dukeport_slopepc2 (2026-11-29) -- sloped floors and ceilings in 8-row pieces

A copy of `../dukeport_romstep`. The user: the theatre crawls (under 2 fps). P drew a sloped plane pixel by pixel, a divide each (the old slopepc side ROM, which did pieces, is gone). Now gpu_p.s, while more than 8 rows of a column's unclamped run are left: Z at the piece's first row and 8 rows on (one divide), u and v at both, stepped (u8 - u0) >> 3 a row, the level the first row's; the last 8 rows or fewer as before (exact, a divide a row), so the clamped ends are unchanged. r16 and r27 are kept in PV 27-28 through a sloped plane (ps_done puts them back), Z8 in PV 29; U0 and V0 reloaded after the pieces. ref.c slope_col the same (SLOPE_Z, SLOPE_PIX): cmpset 7/7 and the sloped views exact (tools/slopeprobe.sh: the cinema aisle, its seats, the roof vent box, sector 169). Stage times (tools/ptime.sh): roof start 2925 -> 2877 half-lines, vent box 2255 -> 2229, the cinema aisle 2150 -> 1942 (P 1421 -> 1212). Only 15% of P there: the aisle view has ~5,700 floor pixels and ~20,000 wall pixels, so P mostly waits on the Blitter's walls. The console's real cost: tools/areatex.sh (pixels by picture around a point, DRAM or cartridge): the roof 7% from the cartridge, the cinema (24000, 47000) 45% (742, 783, 346, 342, 814, 757: out of the cache since skycache). Next: a cache that follows Duke (the cinema's pictures into the sky's block while he is there). play3 170 (layout). build.sh writes duke_slopepc2.j64. Not yet run on the console.

## dukeport_romstep (2026-11-29) -- the cartridge speed test tries 6 and 8 cycles too

A copy of `../dukeport_skycache`. The user's console report on romspeed (2026-12-04): ROM 1865>1865 3000 FFFF: the GameDrive boots at ROMSPEED 0 (10 cycles a read) and at 5 (Budfolk's only try) every long of the test differed; skycache felt faster on the roof (hard to tell). ROMSPEED's other settings: 01 8 cycles, 10 6 cycles. rom_speed now tries 5, then 6, then 8 (only ones faster than the console's own) and keeps the first that reads right; bit 7 only at 5, as his. The menus show ROM before>after, then the differing longs at 5, 6, 8 cycles and bit 7 (FFFF: not tried). jagemu: 0000>0098 0000 FFFF FFFF 0000. The theatre (the user: under 2 fps entering from the back alley, the doors there glitch in lines and can be seen through) looked into here, not changed: the projector is sector 90 at (22016, 49152); its aisles and seats are sloped (sectors 91, 92: P draws a sloped plane pixel by pixel, a divide each: one aisle view, P 1421 half-lines, 2.7 fields; tools/theaterprobe.sh, slopes.py, projector.py); the back-alley doors are the swinging pair, sectors 53 and 54 at (25744, 45300-45830), drawn as wall sprites once turned (tools/thdoors.py). build.sh writes duke_romstep.j64. Not yet run on the console.

## dukeport_skycache (2026-11-29) -- the sky read from DRAM too

A copy of `../dukeport_texcache`. The sky is half of all pixels drawn (texstat: 8.4 of 16.2 G) and needs 256 KB in one piece (1024 columns of 256 rows). $1C0000-$1FFFFF is made free for it: the stack starts at $1B0000 (crt0.S; it grows into $1AB000-$1AFFFF, free past the status bar; SPRITES starts at $1B0000 itself), knuckle frames 34-36 at $1B2000 (to $1BB240, below JV_CAM), 37 and the fist at $09B000 (KN_RAM2, to $09F310), spr_done and sb_y1 at $08E000 (after the pistol's reload frames), the tile table's copy at $0C8000 (after the overlays). D_TCACHE's record -1 is the sky: tc_setup copies D_SKY there and the camera's C_SKYADDR points at it. The other pictures get the three screens' slack (12 pictures): 359 KB in DRAM, 78% of all pixels drawn (43% in texcache). tools/tccheck.sh (sky too): every copy equals the cartridge at the start and after 30 s of play; cmpset 7/7; tools/knuckshot.sh: the knuckle crack from its new place. Built after the user freed disk space (drive C was full: the first build's ROM copy was cut off and deleted; the November folders' data.bin, duke.j64, prog.j64 and shots/ were deleted at the user's request). build.sh writes duke_skycache.j64. Not yet run on the console.

## dukeport_texcache (2026-11-29) -- the most-drawn wall and floor textures read from DRAM

A copy of `../dukeport_romspeed`. The user picked a texture cache for the free DRAM (tools/dramuse.sh: ~690 KB never written on the roof). Every wall, floor and sky texel was read from the cartridge, whose bus is slow on the console (cobweb gamedrive.rs: a 68000 copy from it runs at 181 KB/s on silicon; jagemu charges DRAM speed, so it can't show the gain). ref.c's sweep with REFTEX counts the pixels drawn from each picture (tools/texstat.sh: centres 12000 apart over the whole map; tools/texhot.py -> texhot.txt). The sky is half of them (8.4 of 16.2 G) but 256 KB in one piece: no free hole that big yet (the next change). assets.py packs the rest by pixels a byte into the free areas (best fit): $1F8000, $1E1000, after the knuckle and fist frames, $1B2000, $1AB000, $0C8000, $09B000, $08E000 and the three screens' slack past 160 x 166; D_TCACHE 31: the tile table's copy at $1F0000 (above the stack's start) and (picture, DRAM address, bytes) records. 25 pictures, 383 KB: 43% of all pixels drawn (~90% of all but the sky). tc_setup (after the menus, which use the screens' slack) copies the table and the pictures by the Blitter (rom_speed's set-up, 32 KB a run) and points the copy's entries at them; the camera's C_TILES is the copy. The same bytes: frames exact (cmpset 7/7). tools/tccheck.sh: every copy equals the cartridge at the start and after 30 s of play. build.sh writes duke_texcache.j64. Not yet run on the console.

## dukeport_romspeed (2026-11-29) -- Budfolk's cartridge speed test at boot

A copy of `../dukeport_skill`. From the GALERIE analysis (../20261203-atari-jaguar-galerie-musikvideo/analysis/FINDINGS.md, his boot at cart $802088, read in boot.dis): before anything reads the cartridge, rom_speed() takes MEMCON1's ROM timing as the console left it and tries the faster ROMSPEED (bits 3-4 set), then, if that passed, bit 7 too: each by his test, the Blitter copying 16 KB of the cartridge from $820000 (256 runs of 64 bytes, $3E00 apart, 0-3 pixels off the phrase; his A1/A2 flags $15820, B_CMD $01800801) at the old timing to $040000 and at the new one to $044000, three times; any long that differs keeps the slower. Our walls and sprites are read from the cartridge by the Blitter, so a faster timing that reads right speeds the frame. Every Blitter wait has a limit; the test's copies are cleared out of the plane buffers after. The menus show ROM before>after and the two tests' differing longs (FFFF: not tried); jagemu doesn't model MEMCON1 (ROM 0000>0098 0000 0000). The boot takes ~0.4 s longer. bx_text takes a row width (bx_w) for the 320-wide menus. sb_y1 moved to DRAM $1E0800 (the program image was 0xE0 over). tools/dramuse.sh: which DRAM a run writes (filled with $A5 first): ~690 KB of $020000-$1FFFFF untouched in the menu and 30 s on the roof. build.sh writes duke_romspeed.j64. Not yet run on the console.

## dukeport_skill (2026-11-29) -- the four skills play as Duke's

A copy of `../dukeport_snd`. The user (2026-11-29): difficulty next. Duke's skill rules for E1L1 (game.c spawn, sector.c, GAME.CON): an enemy whose map lotag is above the skill isn't there (E1L1: lotag 1 at all skills, 2 from LET'S ROCK, 3 from COME GET SOME); from COME GET SOME an enemy's hit does 1.5x (checkhitsprite); DAMN I'M GOOD (respawn_monsters) stands a dead trooper or pig cop up again after RESPAWNACTORTIME (768 tics) at full strength, unless blown up; its bonus screen shows kills / N/A. assets.py now keeps every trooper and pig cop (lotag <= 4: 363 sprites, 22 more), the lowest skill in the record's lotag bits 12-14 over its angle; things_setup hides the ones above skill (K_NONE, cstat 4); en_fire x 1.5 at 3+; en_hurt marks a kill of 140+ (a blast) as blown up; en_die_tic leaves the others K_EDEAD (17) at skill 4, en_dead_tic stands them up (TRANSPORTERSTAR left out: not in the cartridge). Left out: PIECE OF CAKE's every-other-tic movement and the wider search angles below COME GET SOME (small AI details). ref.c leaves the same enemies out (REFSKILL, 2 as the test builds); a test build takes -DSKILL=n. Enemies placed: 18 / 31 / 53 / 53 (tools/skillcount.sh, as the map's lotags give); tools/respawn.sh (skill 4: the toilet fight's two dead troopers get up; skill 3: they don't). play3 175 frames (snd 184): the GPU's stage times and the 68000's total cycles are unchanged (tools/ptime.sh, tools/profcmp.sh), the count moves a few frames with the layout of code and data. build.sh writes duke_skill.j64. Not yet run on the console.

## dukeport_snd (2026-11-29) -- the opening reload heard, no jump grunt, Duke's "hm" at a wall

A copy of `../dukeport_nbsize`. The user (2026-11-29): the pistol reload at the start is no longer heard though his line plays; no grunt on a jump (Duke has none); his grunt when use finds nothing on a wall. The reload (clip out / in, after the knuckles) is queued (tools/startsnd.sh lists the requests) but since dline his start line plays to its end, and every other voice is a quarter loud under his. Now his own weapon sounds (snd(): ids 0-9 but the explosion: fire, kick, clip out / in, cock, select) carry bit 29 (SND_OWN); dsp.s gives that voice's volume bit 13 and skips the duck for it. The jump no longer grunts. Use with nothing to use (switch, swing door, sector, lift, door, nuke) and a wall within 512 ahead at eye height (sector.c checksectors' hits()) and no fountain in front: DUKE_SEARCH (PAIN87, 56), 1 in 16 DUKE_SEARCH2 (WHRSIT05, 57), in Duke's voice. tools/searchtest.sh (START=..., WALK=n), tools/peekvar.sh (a static's value by name). The console's weapon glitches (a grey column for the pistol once, lines on the shotgun reload) were not reproduced: not addressed. build.sh writes duke_snd.j64. Not yet run on the console.

## dukeport_nbsize (2026-11-29) -- the nuke button's pictures drawn at their own sizes

A copy of `../dukeport_mmain`. The user's console video on mfull (2026-11-29): the button turned to vertical-line garbage as the fist went in (also in jagemu: tools/fisttest.sh). NUKEBUTTON is 113 x 93, + 1 119 x 97, + 2 and + 3 142 x 110; nuke_pic changed the picture but kept 113 x 93, so S read each column at the wrong length. Now nuke_pic sets the size, the wall sprite's width (tilesizx * xrepeat / 4) and left end (its x offset), and its top and bottom from the bottom it was placed at (nb_z) less its y offset, as Build sizes a wall sprite by its picture. shots/fist_strip.png: AUTO DESTRUCT lit, then pushed in. build.sh writes duke_nbsize.j64. Not yet run on the console.

## dukeport_mmain (2026-11-29) -- the menus at 320 wide, with a main menu and OPTIONS

A copy of `../dukeport_mfull`. The user (2026-11-29): the title picture should be drawn like the status bar (320 columns), not 160 stretched; and a menu to start the game (difficulty) or OPTIONS, which only shows the controls. Now three 320 x 200 screens (assets.py, each 64000 bytes in titlepal: rows 0-165 into FB0 at 320 a row, 166-199 into the status bar's place): D_MMAIN 29 (menues.c case 0: INGAMEDUKETHREEDEE at 160,28, PLUTOPAKSPRITE+2, NEW GAME / OPTIONS at y 67 + 16k), D_MENU 25 (case 110, the skills) and D_MOPTS 30 (OPTIONS on MENUBAR, the controls in gametext over the picture at 30%). menu_show(): the view object 320 wide (40 phrases) at BASE_X, the bar right under it; dsp_m.s's VMODE_VIEW is PWIDTH 4 too, so the whole menu is narrow pixels. D_NUKEI: SPINNINGNUKEICON's 7 frames at full size, put at probe()'s 160 -+ 110, y - 4. Up / down, A C or Pause picks, B back, any button leaves OPTIONS. mus_pump mixes at most 2 blocks a call and gathers buttons while it waits (mus_pads): in jagemu after a long run Jerry only just kept up, the ring never filled and the menu stopped answering. spr_done moved to DRAM $1E0000 (the program image was 0x50 bytes over $020000; tools/bigstat.sh lists the largest statics). tools/menutest.sh walks every page into the game. build.sh writes duke_mmain.j64. Not yet run on the console.

## dukeport_mfull (2026-11-29) -- the menu picture fills the screen

A copy of `../dukeport_malign`. The user's console report on malign (2026-11-29): it works, the menu music plays and the game starts. The user asked for the title picture stretched to fill the screen vertically: it was squeezed from Duke's 200 rows into the 3D view's 166 and the status bar's 34 rows were blank. Now the view holds the picture's rows 0-165 as Duke draws them (2 columns averaged into one, no squash; the words and nuke icons at Duke's own places) and its rows 166-199 go in the status bar at their full 320 columns (D_MENUB 29, copied into SBAR_RAM by menu_skill; sbar_setup puts the bar back for the game). tools/menuview.py makes a jagemu frame look as the console shows it (shots/menu_console.png). build.sh writes duke_mfull.j64. Not yet run on the console.

## dukeport_malign (2026-11-29) -- the menu music no longer crashes the 68000

A copy of `../dukeport_dram`. The user's console report on mbbox (2026-11-29): the same garbage over the status bar's rows (a new pattern), then black, and no black box: the 68000 itself had died. jagemu performs a 68000 word read at an odd address (an address error on the chip) and only counts it: m68k_unaligned 25, all at PC $A2F2 (tools/pcwhere.sh), mus_row's trigger number t = (p[0] << 8) | p[1], which GCC merged into one word read (movew) while p, in song.bin's row bytes, is often odd. On the console the first one took the address error, the 68000 ran wild (the garbage) and the screen went. Every music build since menu did it; mnoreq (no mus_pump) didn't. Now the two bytes are read through a volatile pointer. tools/unal.sh: menu + 1500 fields of the game, the count after each (0 and 0). Check it after any new 68000 code. build.sh writes duke_malign.j64. Not yet run on the console.

## dukeport_dram (2026-11-28) -- the 68000 never writes into Jerry's RAM while he runs

A copy of `../dukeport_mbox`. The user's console report on mbox (2026-11-28): still black after the menu. What else the menu does that the game never did: the 68000 wrote the voice table and the request count into Jerry's RAM ~4700 times a second while he ran (the game's sound queue is in DRAM; its one write there, the Jerry split's stamp, only has to change). Garbled, a request count runs Jerry's clearing and mixing far past his RAM, through memory and the screen: the rising garbage, then black. Now all shared state is in DRAM: REQ ($097008, samples asked for so far), MNV_D ($09700C), the voices VTD ($097100, 8 longs each); Jerry copies them in per request, mixes at most 256 samples and 32 voices whatever he reads, writes the addresses and fractions back, then DONE. jagemu: menu, music (ringcmp exact), game as before. Side test ROM dukeport_nomus (off mbox): the same menu with the game's own Jerry and no music. build.sh writes duke_dram.j64. Not yet run on the console.

## dukeport_mbox (2026-11-28) -- the menu no longer starves Jerry

A copy of `../dukeport_fist`. The user's console report on fist (2026-11-28): the menu showed, a garbage column rose at the bottom, then black. Jerry keeps the screen (the display list each field); the 68000 waited for each block of music by polling dsp_m.s's MREQ in Jerry's own RAM, every access holding him up (jagemu doesn't model it; the game's Jerry split waits on DRAM). Now dsp_m.s also writes WRITTEN to DRAM ($097004, WRITTEN_D) and the 68000 waits on that with quiet() between polls; the menu loop rests off the bus each pass; no answer in ~12000 waits restarts Jerry and the music. jagemu: menu, music (ringcmp exact) and game as before. build.sh writes duke_mbox.j64. Not yet run on the console.

## dukeport_fist (2026-11-28) -- the nuke button's fist stays down

A copy of `../dukeport_bridge`. The user: the fist flew up and floated in the air. nuke placed it 22 rows above Duke's animatefist (194 + sin((6 + fisti) << 7) >> 9: it took 194 as the place at fisti 0) and kept rows of the picture down to Duke's row 240, while the tile's bottom rows are empty and Duke grows the fist 0.6x - 1.4x (fistzoom) so its wrist leaves his screen. Now Duke's place, the picture down to its last drawn row, and show() keeps that row at or below the status bar (the hand rule of the other hand-held frames). tools/fisttest.sh (shots/fist_strip.png, a frame every 6 fields). build.sh writes duke_fist.j64. Not yet run on the console.

## dukeport_bridge (2026-11-28) -- the bridge to the exit is solid

A copy of `../dukeport_menu`. The user's console photo: no bridge from the corridor to the red room, only the jetpack across. It is four floor sprites (247-250, picture 513, 1024 x 3072 over the street, sector 154: top at -37888, underside at -35840); the port drops floor sprites. Now Duke's floor and ceiling (getzrange's rule) take the blocking ones (D_FSPR 28, 7 in E1L1): in one's rectangle + 164, below his eye it is his floor, above his ceiling; one-sided only from its face. Still not drawn (the GPU has no floor sprites yet: the next change). tools/bridgewalk.sh. build.sh writes duke_bridge.j64. Not yet run on the console.

## dukeport_menu (2026-11-28) -- the difficulty menu, with Grabbag

A copy of `../dukeport_dline`. Before the level: SELECT SKILL as Duke draws it (menues.c case 110) on BETASCREEN in titlepal (LOOKUP.DAT; the bar, words and icons matched to titlepal, the picture box-averaged to 160 x 166: picked columns speckled), PIECE OF CAKE / LET'S ROCK / COME GET SOME / DAMN I'M GOOD, spinning nuke icons both sides (D_MENU 25, D_NUKEI 26, D_TPAL 27). Up / down, A B C or Pause picks (a held button counts once let go: the bonus screen's restart). The choice is kept in skill (1-4); the game is still LET'S ROCK's (the user: other skills later). Music: ../grabbag.xm (FT2, 17 channels, 800 KB) -> song.bin (xm2jag.py, 164 KB: the samples it plays, cut at their loops, resampled to the rate they're played at (16 kHz at most), 8-bit with an amplitude each; the cells resolved into events; envelopes a value a tick; D_SONG 24). Jerry runs dsp_m.s ($DF2000, 832 bytes): the I2S interrupt (15.98 kHz, SCLK 25) plays a ring (DRAM $098000, 2048 longs) and keeps the screen (dsp.s's keeper); the main loop mixes up to 256 samples of the 17 voices on the 68000's request. duke.c mus_* plays the song tick by tick (envelopes, fades, panning; the channels in DRAM $09A000: the statics were full); dsp_boot() after the menu puts the game's Jerry back. ref_mus.py renders the same integer steps (shots/ref_mus.wav, to listen to); tools/ringcmp.sh: Jerry's ring equals it sample for sample (4 s, 20 s, 62 s, after the loop). A test build (any flags) skips the menu (build.sh adds -DNOMENU; -DWITHMENU keeps it); tools/menutest.sh, menupng.py, mb.sh. Cartridge: data.bin 5.57 MB (~520 KB left). build.sh writes duke_menu.j64. Not yet run on the console.

## dukeport_dline (2026-11-28) -- Duke's opening line plays out

A copy of `../dukeport_pack`. The user's console report (2026-11-28): the start line still cut after "Damn...". tools/v0start.sh (Duke's voice, DSP voice 0, every 10 fields from boot, silicon): at +140 voice 0 held knuckle.voc. dsp.s set QNEXT (the round robin of the effects' voices 1-3) to 0 at its start, so the first ordinary sound after a boot -- the knuckle crack, ~0.5 s in -- took voice 0, Duke's. QNEXT starts at 1 now; the line plays to its end (4.27 s). build.sh writes duke_dline.j64. Not yet run on the console.

## dukeport_pack (2026-11-28) -- sprite pictures without padding (~660 KB back)

A copy of `../dukeport_nuke`. Room for the user's Grabbag .mod (intro and difficulty screens, 2026-11-28). The sprite pictures were stored with each column padded to a power-of-two height (pack_tile: H = 1 << log2h), and the sprite stage never reads past row h - 1 (it clamps v there): ~660 KB of padding (sprites 4-shade 2368 KB stored / 1787 KB used, full-bright 309 / 226). assets.py pack_tile (masked): columns at their real height; the picture's 'lh' byte (SP_LH, D_PICS) is now a shift: 0 for 4 shade copies, 2 for full-bright. gpu_s.s: column = picture + ((u << 2 | level) >> SP_LH) * h (a MULT for the shift; u << 2 | 3 < 1300, h < 256: 16-bit operands); ref.c draw_sprite the same; duke.c set_pic / nuke_pic store the byte as it is. data.bin 6.05 -> 5.37 MB: ~710 KB of cartridge free. Checks: cmpset exact; one-frame builds of nuke and pack at the start, the bathroom, the dumpster fire and the street give byte-identical frames (tools/samepix.sh); speed the same (192 frames in 1200 fields at the start, tools/fps3.sh). Next: the .mod (u235se in ../u235se plays MODs on Jerry; for the menus Jerry isn't doing V) once the user puts the file in the SDK folder. build.sh writes duke_pack.j64. Not yet run on the console.

## dukeport_nuke (2026-11-28) -- the nuke button ends the level, with a bonus screen

A copy of `../dukeport_anim`. sector.c NUKEBUTTON / actors.c / player.c fist_incs: C facing the button (within 1280) -> lit at 8 tics (NUKEBUTTON + 1), 16 (+2) and Duke's FIST (gun frame 38, at KN_RAM after the knuckles; it moves as animatefist, no zoom), pushed in at fist 26 (+3), at 28 PIPEBOMB_EXPLODE and a white flash (set_palette 64), past 42 the level ends: BONUSSCREEN (3240 as a 160 x 166 picture, D_BONUS item 22) with COMPLETED, TIME m:ss, KILLS k/total, SECRETS s/total in Duke's small font (STARTALPHANUM ' '..'Z', D_FONT item 23), no crosshair; after 2 s A B C or Pause starts the game again through the cartridge's boot stub ($802000). Kills: every enemy death (en_hurt); total: K_ENEMY things + the toilet trooper as placed for the current skill (31). Secrets: sectors lotag 32767 (8); entering one counts it and clears its lotag (player.c), with the pickup flash. The button's 3 frames full-bright, the very last D_PICS (nb_pics). To fit the program image: sec_seen to DRAM $097000, th_lot / th_shot to $097800 / $098000 (cleared by things_setup). Cartridge: ~47 KB left. Difficulty stays as it was (the user: other skills later). tools/nuketest.sh (shots/nk_grid.png, nk_bonus.png). build.sh writes duke_nuke.j64. Not yet run on the console.

## dukeport_anim (2026-11-28) -- fires burn and atomic health spins

A copy of `../dukeport_jswitch`. GAME.CON FIRE / FIRE2 (5 in the map: the dumpster's two in sector 184, one behind the stage curtain, two more): FIRE_FRAMES 2270-2283, a frame every 2 tics, each fire its own phase, full-bright; firestate hurts Duke within 844 when its sector was on view last frame (ifcansee), 32 in 256 a tic, -1. ATOMICHEALTH's picanm 100-115, every 2 tics. 30 pictures at the very end of D_PICS (duke.c an_pics, AN_N). tools/firecap.sh x y sect ang (shots/fire_strip.png: the dumpster from 10200 57000 185 1024). build.sh writes duke_anim.j64. Not yet run on the console.

## dukeport_jswitch (2026-11-28) -- a live switch for the Jerry split (# + 0)

A copy of `../dukeport_dvoice`. The user saw the bathroom glitch on entry and the exit ramp missing on the console (a jsplit-based ROM); jagemu shows both right with the split and without (tools/spotcmp.sh, shots/grid_*.png in dukeport_level). To tell on the console whether Jerry's V is at fault there: hold # and press 0 -- the split goes off (the GPU does V every frame; SND_SWITCH), again -- on (SND_GETITEM). 0 alone still toggles the frame counter. jagemu (tools/swtest.sh): off, Jerry's count stays while frames go on; on, it resumes. build.sh writes duke_jswitch.j64. Not yet run on the console.

## dukeport_dvoice (2026-11-28) -- Duke's lines can't be cut short

A copy of `../dukeport_level`. The user's console report on level (2026-11-28): Duke's opening line didn't play out. level put SND_PAY on Duke's voice (voice 0), where any later Duke sound replaced it (a jump's grunt). snd_duke is now a function with ranks: 3 dying and the fall scream, 2 his lines (SND_PAY, the 4 pickup lines, the 2 knuckle lines), 1 grunts / pain / drinking; a lower rank is dropped while a higher one still plays (its length from D_SOUND's sample count, 60 fields a second). jagemu (tools/v0.sh: DSP voice 0's pointer after A at the start): level switched to the grunt, dvoice keeps the line. build.sh writes duke_dvoice.j64. Not yet run on the console.

## dukeport_level (2026-11-27) -- the sounds evened out, Duke's voice on top

A copy of `../dukeport_fall`. The user's call (2026-11-27): even out the sounds; Duke's voice on top, never overpowered. assets.py: each sound to its group's loudness (the loudest 46 ms RMS; the gain also keeps peaks under 32000): Duke's voice 17000, weapons 10000, enemies and the world 8000, ambience 5000 (SND_GROUP / SND_TARGET; sounds.txt lists each sound's loudness and peak before and after). duke.c: Duke's lines that went to the effects voices now use his (voice 0, snd_duke): "Those alien bastards" (SND_PAY) and the weapon-pickup lines (cool01, getsom1a, groovy02, HAIL01). dsp.s (duck): while voice 0 plays, voices 1-4 at a quarter (was half). jagemu recordings (tools/audcap.sh, tools/fightcap.sh: shots/fight_before/after.wav, start_before/after.wav; before = dukeport_fall): the toilet-trooper fight peaked at 32767 (clipped), now 17631; the level start's opening is quieter (the burning ship and war ambience cut most), the wind ~65% louder. build.sh writes duke_level.j64. Not yet run on the console.

## dukeport_fall (2026-11-26) -- fall damage (player.c falling_counter)

A copy of `../dukeport_suffer`. player.c: while Duke falls faster than 2400 a tic, falling_counter counts tics; at 38 DUKE_SCREAM (DSCREM04.voc, 55); landing (not in a lotag 1 water sector) over 62 kills, over 9 costs counter - (0..3) health with DUKE_LAND_HURT (pain39.voc, 54) and the red flash; armor doesn't help (player.c takes it from extra). Here 2400 a tic is 1040 a field (FALL_MAX 6144 / 2662); fall_f counts fields, tics = fall_f * 26 / fall_hz; the jetpack resets it. $17F0D4 = health | fall_f << 16 (tests). jagemu: walking off the exit bridge (sector 138) to the floor of 154: 21+ fields, 100 -> 85 health. tools/falltest.sh x y sect ang walkfields. build.sh writes duke_fall.j64. Not yet run on the console.

## dukeport_suffer (2026-11-26) -- troopers can go down suffering (ATROOPSUFFERING)

A copy of `../dukeport_dbldoor`. GAME.CON checktroophit: a trooper killed by a bullet (not a blast), 32 times in 256 (SUF_ODDS; -DSUF_ODDS=256 always, for tests), lies on its back writhing (LIZTROOP + 59, 60, a frame every 5 tics) with LIZARD_BEG (chokn12.voc, sound 53) for 14 frames, or until shot again (PRED_DYING); then ATROOPSUFFERDEAD (58) and dead (54). New kind K_ESUF (bullets still hit it, Duke walks over it, it rides lifts); its 3 pictures are the very last D_PICS (duke.c sf_pics; gl_pics is now sf_pics - GL_N). Left out: BLOODPOOL, PLAYDEAD (a 1-in-4 fake that gets up), stopsound. $17F0CC counts troopers that went down suffering (tests). tools/suftest.sh: the toilet trooper, shots/suf_grid.png. build.sh writes duke_suffer.j64. Not yet run on the console.

## dukeport_dbldoor (2026-11-26) -- the other half of each double door no longer mirrored

A copy of `../dukeport_jsplit`. The user's console report on jsplit (2026-11-26): it runs fine, a little faster; the stall doors are right now but the other swinging doors still show their handles backwards once open. Cause: the open-door panel (bdoor) takes the room wall's picture, and Build's x-flip on that wall (wall cstat 8) was ignored. Each double door has it on one face (the panel uses the door sector's longest wall: doors 145, 54, 98 and the single door 143 got a flipped face, so those panels were mirrored; the stall doors' faces have none, which is why hinge fixed them). assets.py reverses the panel's axis once more when that wall has cstat 8. jagemu: each door shut vs turned 8 (tools/panelcheck.sh, tools/pair.sh: shots/cmp_*.png) now shows the same picture. Opened in DOS and ours side by side (tools/doorset.sh, shots/dX1.png vs jX_b.png): the doors swing the same way. build.sh writes duke_dbldoor.j64. Not yet run on the console.

## dukeport_jsplit (2026-11-26) -- Jerry works out the next frame's visibility while Tom draws (Budfolk's split)

A copy of `../dukeport_basin`. The structural change, in its own ROM at the user's request. The console Jerry test (jerryv: GPU V 0.9 | DSP V 1.0 | DSP V while the GPU draws 1.0 | GPU frame 4.9 | with the DSP 4.9 | 0 mismatches) said it pays. How: once the GPU is past T (phase >= 3: RUNS and WCACHE free) and things_to_gpu has read VQUEUE, duke.c js_kick writes the next frame's camera (x, y, cos, sin, sector, nsect, frame + 1 = the WCACHE stamp T looks for) into JV_CAM ($1BC900) and a new stamp into the DSP's VREQ ($F1CF10). Jerry runs overlay V (dsp_v.s at $F1B700, made from gpu_v.s by mkdspv.py: VOPEN/VBEST/VV in DSP RAM, CAM -> JV_CAM, VNV -> JV_VNV $1BCA0C, the SPANST spacing stores -> JV_PAD $1BC800 (P uses SPANST meanwhile), the end -> V_BACK $F1B060, which stores the stamp in JS_DONE $1BCA08). Before G_GO, js_settle waits for the stamp (8 fields at most: then Jerry is restarted with dsp_boot); if px, py, pang, psect are still those sent, VNV gets Jerry's count and OVTAB[0] points at gpu_nv.s (a 3-instruction stand-in that goes straight to T; the core is unchanged), else the GPU runs V itself. Counters for tests at $17F0C0: frames Jerry did, camera changed, timeouts. dsp.s: the main loop is now V on request in register bank 1 (REGPAGE); the screen's keeper moved into the I2S interrupt (bank 0 r0-r14, after the sample is written): PWIDTH 4 at SPLIT_HL (waiting inside the interrupt when within 4 half-lines; interrupts come every ~2.9 half-lines), and at the top of each field PWIDTH 8, the object list, the CLUT, FIELDS + 1. dsp.bin and dsp_v.bin live in the cartridge's last 64 KB ($DF0000, $DF1000; the 68000 program had no room, as in jerryv). Geometry: Jerry's V reads walls and sectors before the 68000's commits for that frame, so a moving door or lift shows in visibility one frame late. jagemu (start, 539 fields): 84 frames vs basin's 68 (+24%), Jerry 85 of 85, no timeouts, sound intact. The stage timer's V now reads ~0 (the stand-in). tools/jstest.sh [fields] prints the counters. build.sh writes duke_jsplit.j64. Not yet run on the console.

## dukeport_basin (2026-11-26) -- floors and ceilings textured the way Build maps them

A copy of `../dukeport_hinge`. The user's console photo of the washroom counter (sector 141, floor 575, stat 28: swap, x-flip, smooth; x-panning 56): a basin cut in half at the counter's end; DOS (tools/dosshot.sh, shots/sink3_d.png) shows plain counter there and the basins between the faucets. Build's florscan/ceilscan (engine.c) start a plane that is not wall-relative (stat bit 64 clear) at u = posx, v = -posy: world y runs the texture's v backwards. assets.py plane_frame gave v = +y, so every such floor and ceiling was mirrored in y against Duke (invisible on textures that repeat, and panning then shifts the wrong way: on a swapped plane like the counter the 56 panning moved the basins ~224 units towards the end). plane_frame now uses V = (0, -1) before the swap and flips; wall-relative planes were already right (checked against the engine.c formulas). Data only: the GPU and ref.c read the same frame, so cmpset stays exact. build.sh writes duke_basin.j64. Not yet run on the console.

## dukeport_hinge (2026-11-26) -- swinging doors hinge and turn as Duke's

A copy of `../dukeport_shipsnd`. Two fixes from the user's console photos (2026-11-26): (1) an opened door showed its handle at the hinge: the panel sprite (bdoor) took the room wall's texture (the door wall's nextwall, which runs b -> a) along the door wall's own axis a -> b, so it was mirrored; assets.py now reverses the axis when the room wall's picture is used (jagemu: a door turned 8 shows its handle where the shut door does). (2) swing_tic turned the doors against t[3] (from the swing build's belief that sector extra was -1); actors.c case 11 turns them by (extra >> 3) x t[3] and premap.c sets every extra to 256 first, so they now turn with t[3]: the stall doors open outward as the user said, checked in DOS Duke (tools/dosstall.sh: shots/dos_st0/1.png, the left stall door swings out towards Duke, hinged at its west end) and in jagemu (shots/st_open.png). Every swinging door (lobby too) now turns the other way from before. -DSWING_TEST turns them the opening way. build.sh writes duke_hinge.j64. Tools: tools/doorshot.sh x y sect ang out [flags], tools/sinkcmp.sh (ours beside DOS), tools/dosstall.sh. The sinks: jagemu draws the washroom counter as DOS does (basins on the counter top, faucets 574 at the back; ours a little darker and 1.2x taller) -- the console photo's black faucet blobs are not seen in jagemu. Not yet run on the console.

## dukeport_shipsnd (2026-11-26) -- the burning ship is heard

A copy of `../dukeport_knuckle`. actors.c DUKECAR: spritesound(WAR_AMBIENCE2) at its tic 4 (WARAMB21.VOC, sound 52; USER.CON flag 16: heard anywhere), in the ambience voice (the roof's wind waits until it ends), and sound(RPG_EXPLODE) at full volume when it crashes (tic 208, ~8 s). Checked in jagemu's sound queue: 52 at the start, the wind back after it, the explosion at ~field 650. Not yet run on the console.

## dukeport_knuckle (2026-11-26) -- Duke cracks his knuckles

A copy of `../dukeport_halffade`. player.c animateknuckles: as the level starts (and after a respawn, and after 777 tics, 30 s, with no input) Duke cracks his knuckles: knuckle_incs 1-21, frames CRACKKNUCKLES 2324-2327 by knuckle_frames, drawn at Duke's (160, 180) mirrored (myospal orientation 4); knuckle.voc at 10, plus WAITIN03/COMEON02 in Duke's voice after the first 8.5 s; B stops it. The opening pistol reload waits for it. The 4 frames (50 KB) live at KN_RAM $1C0000 (free DRAM below the stack); the hand shows nothing while the level loads (it showed the pistol). Sounds 49-51. Seen in jagemu: knuckles, then the reload. Not yet run on the console.

## dukeport_halffade (2026-11-24) -- TEST: half the distance fade

A copy of `../dukeport_chain`. As nofade but each sector's fade factor halved (rounded down): far surfaces darken half as fast; room light and switches as Duke. Sibling of nofade; data only. Run on the console: Console (2026-11-25): the user's pick over nofade -- the theatre darkens when the projector starts, the bathroom lights switch on and off, the lobby works, and the crate-jump secret room on the streets is a little brighter. Build on this folder.

## dukeport_chain (2026-11-24) -- canisters go off one after another

A copy of `../dukeport_glass`. The user: the roof's canisters all blew at once. actors.c SEENINE: only a canister not yet armed (shade not -32) looks for hits; the one hit gets lotag 0, its hitag group is armed, each counting its own lotag down 3 a tic, and blasts no longer reach armed ones. Ours let a blast zero an armed canister's fuse (hit_thing). Now hit_thing ignores armed canisters. Tested (scratch hook hitting a hitag-253 roof canister at tic 50): explosions at tics 51 52 59 60 76 76 93 93 100 (before: 51-61). Not yet run on the console.

## dukeport_glass (2026-11-24) -- glass panes drawn; they shatter

A copy of `../dukeport_amb`. Masked walls draw nothing here (a portal). assets.py makes each GLASS (503) and MASKWALL2 (913) masked wall a two-sided wall sprite over its opening (a tile across, floor to ceiling of the opening, the brighter side's shade): the nuke button's pane (wall 516), the theatre entrance (47), the screen (680), a fence (326). Opaque (Duke draws GLASS translucent; we have no translucency). glass_hit removes the pane's sprite and throws 8 GLASSPIECES (1031-1033, full-bright, D_PICS last: gl_pics) that fly and fall as casings (K_SHELL, 30 tics). Tested in jagemu at the nuke button: the pane shows over the button; one shot: glass sound, pane gone, pieces fall. Not done: W_FORCEFIELD (663) walls, palette 2 (red) of the button room. Not yet run on the console.

## dukeport_amb (2026-11-24) -- ambient sounds (MUSICANDSFX)

A copy of `../dukeport_duck`. E1L1's MUSICANDSFX sprites that actors.c plays as ambience: WIND_AMBIENCE (sprites 19, 35 -- the roof --, 440), FIRE_CRACKLE (69, 608-610), GENERIC_AMBIENCE11 (441, the projector booth) loop while Duke is within their hitag; WAR_AMBIENCE1 (626) now and then (40-80 s) in sector 258. duke.c amb_tab / amb_tic: the nearest for its range, louder nearer, restarted when it ends (snd_tics from D_SOUND). dsp.s: a 5th voice (4) only for ambience (request bit 30, snd_amb), so it never takes a gun's voice; QTAIL/QNEXT moved to $F1CF00. The water's gurgle uses it too. Sounds 45-48 (49 in all, 365 KB). Not done: the doors' own MUSICANDSFX sounds (DOOR_OPERATE2-4), the roof's WAR_AMBIENCE2 (Duke skips it: sector lotag 10189). Tested: the roof's wind plays in voice 4 and restarts. Not yet run on the console.

## dukeport_duck (2026-11-24) -- the other voices duck under Duke's

A copy of `../dukeport_lift`. Console: Duke's grunts still under the lasers (the laser sample's RMS is 14k, his pain sounds 8-12k). dsp.s: while voice 0 (Duke's) plays, voices 1-3 play at half (each voice's 8th long, 0/1, is a right shift after its volume, set each sample from voice 0's samples left). The troopers' laser at 5/8 of its distance volume (was 3/4). Tested: Duke's jump grunt set the flag on voices 1-3, cleared when it ended. Not yet run on the console.

## dukeport_lift (2026-11-24) -- enemies ride lifts and the arcade elevator

A copy of `../dukeport_shade8`. The user saw the pig cop on the arcade elevator (sector 55, sprite 493) stay up when the lift went down. plat_tic moved only the floor; lifts_tic moved sprites but not an enemy's th_z (set_pic's source), so it snapped back. ride(sect, d): every thing in the sector moves with the floor, enemies (and dying ones, sprays) their th_z too. Tested (scratch hook starting lift 55): the pig's th_z followed the floor -23552 -> 8192. Not yet run on the console.

## dukeport_shade8 (2026-11-24) -- shade copies at rows 0 8 16 24 (darks lighter)

A copy of `../dukeport_drink`. The user found the street's secret corridor (sector 200) dark with its far ceiling cut off black. Against DOS Duke at the same spots: near walls match, but the far ceiling (sector 241, shade 20, visibility 48) and the corridor's end went black where DOS is dim grey. The 4 shade copies were Duke's shade rows 0 9 18 27 while every stage picks copy L = shade >> 3, so shades 24-31 drew at 27 (up to 3 darker than Duke) and 16-17 at 18. assets.py rows4 is now 0 8 16 24: a surface draws at its own shade or up to 7 brighter, never darker; the darkest copy is shade 24 (dark grey, not near black). Data only (the GPU and ref.c pick copies as before); all views 0 differing bytes. Still 4 steps: the hard edges where the copy changes (the theatre's split) remain; dithering or 8 copies would smooth them. Not yet run on the console.

## dukeport_drink (2026-11-24) -- drink from the water: +1 health, gurgle

A copy of `../dukeport_spray`. Console report on spray (2026-11-24): the hydrant busts and sprays; theatre fine; mixing barely better. GAME.CON TOILETWATER: with Duke alive within RETRIEVEDISTANCE (844), facing the spray, use (C or keypad 8) held, under 100 health and 32 tics since the last sip at that spray: +1 health and DUKE_DRINKING (drink18.voc, Duke's voice). Within 8192 the spray plays WATER_GURGLE (h2ogrgl2.voc, 3 s) again every 78 tics, louder nearer. th_st of a spray: frame bits 0-1, tics since a sip 2-7, gurgle tics left 8-15. Sounds 43, 44 (45 in all, 284 KB). Tested in jagemu: 50 health, shot the hydrant, held C 5 s: 54. Not yet run on the console.

## dukeport_spray (2026-11-23) -- water sprays from broken toilets, urinals, the hydrant

A copy of `../dukeport_crawl`. GAME.CON TOILETWATER: a broken toilet, urinal or hydrant spawns a spray (K_SPRAY) at its foot cycling the 4 frames 921-924 a tic, 34 x 34 from a toilet, else 24 x 32, in the broken thing's light (D_PICS: the last 4, sp_pics). No gurgle sound or drinking yet. Tested: shooting the hydrant leaves a blue jet. Not yet run on the console.

## dukeport_crawl (2026-11-23) -- crouching fits through vents

A copy of `../dukeport_twake`. passable() asked for the standing height (38) even crouching, so the bathroom's vent (sector 266, 32 high) could not be entered. Crouching it needs 28 (CROUCH_H 22 + 6), and under a low ceiling Duke stays down as before. Tested: crouching, Duke went from sector 267 through the vent to sector 96 (before: stopped at the opening). Not yet run on the console.

## dukeport_twake (2026-11-23) -- the toilet trooper waits for its door

A copy of `../dukeport_mix`. As the user expected (and Duke's actors only wake when the player can see them): the trooper on the toilet stays sitting until its stall door (the swinging door nearest it) turns -- the stall doors are half height, so Duke's view reached the stall over them and our sight ray (64-unit steps) skipped the 32-thick door -- or until it is shot. Tested: still sitting after 10 s with the door shut, up after Duke opened it. Not yet run on the console.

## dukeport_mix (2026-11-23) -- Duke's voice keeps its own mixer voice

A copy of `../dukeport_card3`. The user heard Duke's pain grunts under the troopers' lasers. The DSP gave each new sound the next of its 4 voices in turn, so in a fight the lasers took the voice of Duke's grunt. dsp.s: a request with bit 31 set (duke.c snd_duke) always plays in voice 0; every other sound takes voices 1-3 in turn. Duke's voice: hurt (now full volume), killed, the jump's grunt. The troopers' laser is played at 3/4 of its distance volume. Not yet run on the console.

## dukeport_card3 (2026-11-23) -- Duke's two card-pushing frames

A copy of `../dukeport_jet5`. The access card's animation has all three of Duke's frames again: the hand with the card (tics 1-10), then HANDHOLDINGLASER + 1 (11-15) and + 2 (16-20), each cropped to the rows that can show. Found doing it: the weapons' second DRAM area ($080000) really ends at $090000 (the things' records, TH_RAM, since deco), not $0A0000 as assets.py checked: these frames ran into the thing records (garbage on screen). The card's frames now go to $1A0000 (the old GUN_RAM, 32 KB, unused since weap), and assets.py checks both areas. Earlier folders were within the real limit (61 KB of 64). Not yet run on the console.

## dukeport_jet5 (2026-11-23) -- the jetpack trooper shaded, with its 5 views

A copy of `../dukeport_sfx`. Now that there is room: ATROOPJETPACK's 5 views (1720-1724) at the 4 shade levels, half width as the other enemies (JT_N 5; enemy_view picks the view again). Not yet run on the console.

## dukeport_sfx (2026-11-23) -- more of Duke's own sounds

A copy of `../dukeport_se32`. 14 more of USER.CON's sounds (43 in all, 263 KB): the troopers fire PRED_ATTACK (gblasr01) instead of the pistol's sound; troopers and pig cops have their own sight (PRED_RECOG / PIG_RECOG, on waking), pain (now and then when hit) and death sounds; Duke grunts when hurt (one of DUKE_LONGTERM_PAIN5-8, at most every 12 tics), DUKE_DEAD when killed; the jetpack's on and off sounds. en_say: louder nearer. Not yet run on the console.

## dukeport_se32 (2026-11-23) -- SE 32: the projector booth's secret wall

A copy of `../dukeport_grate`. SE 32 (a "true drop ceiling"): game.c spawn puts the sector's ceiling down at the effector's z unless its angle is 1536; an activator of its sector raises it back at the sector's GPSPEED. We had none, so sector 158 (between the booth's room 177 and the secret 157) stood open. assets.py now shuts those ceilings in the map data (frame 1 stays as ref.c sees it) and adds D_TRIG kind 5 (sector, ang, speed, shut z, open z); duke.c runs them as lifts of the ceiling (lift_ceil, lift_spd), with DOOR_OPERATE's sound. E1L1 has three: 158 (touchplate 235 in sector 90), 132 (touchplate 217 in 67), 243 (switches 307). Tested: shut at the start, the touchplate raised 158's ceiling from -43008 to -67584. Not yet run on the console.

## dukeport_grate (2026-11-23) -- the bathroom vent breaks

A copy of `../dukeport_toilet`. GRATE1 (595: the vent above the bathroom, sprite 306) is a breakable too (checkhitsprite: BGRATE1 596, VENT_BUST); BR_N 4. Tested: a shot from sector 267 broke it. Not yet run on the console.

## dukeport_toilet (2026-11-23) -- the trooper on the toilet gets up

A copy of `../dukeport_cart`. LIZTROOPONTOILET (1741, sprite 512 in the stall, sector 311) was a picture. Now an enemy of type 4: it keeps its sitting picture (enemy_view leaves it), bullets stop at it, and once Duke is within 2048 (the stall door hides it) or his view reaches its sector within 6144, or a shot hits it, 24 tics later (GAME.CON: "ifcount 24 { sound FLUSH_TOILET operate ai AITROOPSEEKPLAYER cactor LIZTROOP }") it flushes (flush.voc, SND_FLUSH 28), opens the nearest shut swinging door (its stall's) and is a standing trooper on the floor. Tested in jagemu: the stall door swung open, it came out and shot Duke. Not yet run on the console.

## dukeport_cart (2026-11-23) -- data.bin at $820000: ~900 KB more cartridge

A copy of `../dukeport_card`. The cartridge's first megabyte was the program slot, but the program image (header, boot stub, the 68000 program, which must end below $020000 anyway) uses ~70 KB of it. build.sh now keeps the image's first 128 KB (it stops if anything lies beyond) and puts data.bin at $820000 (assets.py DATA_BASE, engine.h DATA_BASE; was $900000). The data budget is 6,160,384 bytes instead of 5,242,880: 925 KB free. The cart header is jrom's signed universal header, so the rest of the first megabyte is ours. Checked: data.bin sits byte for byte at file offset $20000; it boots and plays in jagemu; all views 0 differing bytes. Not yet run on the console.

## dukeport_card (2026-11-23) -- the access card goes in: Duke's hand, the switch sound, door sounds

A copy of `../dukeport_fly`. C on the access switch with the card starts player.c's access_incs: the gun drops and Duke's hand holding the card (HANDHOLDINGACCESS 2568 in palette 21, gun frame GF_CARD 31) rises and falls by Duke's access_y over 20 tics; at tic 12 the switch works (sw_flip: the switch picture, its lights and activators -- the door's ACTIVATORLOCKED unlocks, as in Duke; C then opens the door) with SWITCH_ON, and the card is used up. Without the card nothing happens (no switch sound). Duke's two pushing frames (HANDHOLDINGLASER + 1, + 2) did not fit (8 KB left after this one, cropped to the rows that can show). Doors now sound however they are worked (operate_sector): sliding doors and the curtains DOOR_OPERATE3 (edoor10, their MUSICANDSFX), ceiling doors slidoor. Tested in jagemu (TEST_CARD build at the switch, 17300 55700 ang 902): the hand rises with the card, the lock clears. Not yet run on the console.

## dukeport_fly (2026-11-23) -- enemies in the air: the pig cop falls, jetpack troopers fly

A copy of `../dukeport_break`. Duke's enemies fall to their floor: assets.py puts an enemy above a flat floor on it (pig cop 143 was placed 52 up in sector 227 and could not step down). LIZTROOPJETPACK (1725; sprites 220, 474 at Let's Rock) were drawn as frozen decorations: now enemies of type 3 (AITROOPJETPACK): they fly at Duke (TROOPJETPACKVELS 64 -> 48 a tic, en_fly: any sector that holds them, floor to ceiling - 8), rise or sink 2 a tic towards Duke's eye height (en_hover), shoot as troopers, and drop to the floor to die as troopers. Their picture is ATROOPJETPACK's front view only (1720, full-bright, half width: one D_PICS entry, jt_pics; enemy_view shows it from every side) -- the cartridge had no room for 5 views. The lotag-3 jetpack troopers (skill 3) are no longer drawn as decorations. Tested in jagemu: one woke, flew 650 towards Duke, came down to his eye height and shot him. Not yet run on the console.

## dukeport_break (2026-11-23) -- urinals, toilets, the hydrant and GLASS walls break

A copy of `../dukeport_sdclip`. Duke's checkhitsprite: a shot (or blast) turns STALL into STALLBROKE, TOILET into TOILETBROKE (both no longer solid), HYDRENT into BROKEFIREHYDRENT (no water spray yet), with GLASS.VOC (SND_GLASS 27). The broken pictures are the last 3 D_PICS entries (br_pics), stored half width (HALF) to fit. They sit low, so a shot passing up to 48 over one hits it (Duke aims down at them). checkhitwall's GLASS (masked walls with overpicnum 503, never drawn by us) now breaks when a shot crosses it: cstat 0 both sides, no longer solid -- the glass in front of the nuke button (walls 516/519) can be shot out (tested: before, Duke stopped at x 21724; after, he reaches 21852). Cartridge: 5 KB left. Not yet run on the console.

## dukeport_sdclip (2026-11-23) -- shut doors block Duke; C opens the door he faces

A copy of `../dukeport_sdoor`. Three collision/use fixes, all for the doors the user could walk through. (1) clip_move: a wall stops Duke only if he was on its front before the move -- the bathroom stall doors (sectors 79/80) and the pair at x 25728 (53/54) are slabs notched into the room's loop, whose far edge is a wall of the room facing away, and pushing "out" along it carried Duke through the shut door. (2) door_face_near: crossing into a sliding door's sector (lotag 25) is refused while one of its one-sided door faces is within RADIUS (he stood half inside the face). (3) door_scan measures to the door wall itself, not its endless line: the two stall doors share a line and C opened the neighbour's. Tested in jagemu: every shut door stops him; opened with C, the stall doors, 53/54 and 86/87 let him through. regress clean. Not yet run on the console.

## dukeport_sdoor (2026-11-23) -- sliding doors drawn

A copy of `../dukeport_walk`. E1L1's sliding doors (sector lotag 25 + SE 15: the access-card door, sectors 219/220, and the one at 15424, 60352-61504, sectors 215/216) were invisible: each door face is a one-sided wall lying exactly on the door sector's own doorway, and V threw out every wall at a depth <= the portal it is seen through. V now keeps a wall level with its portal (gpu_v.s: the `jump eq` after `cmp r9,r7` is gone; ref.c `<` for `<=`). Checked: 0 differing bytes on the 11 usual views plus the two doors (17500 55500 512 295, 15200 60600 0 168); a closed door also stops the view behind it (those views went from ~12 to ~20-23 fps in jagemu). Not yet run on the console.

## dukeport_walk (2026-11-23) -- enemies walk

A copy of `../dukeport_ai`. Awake troopers and pig cops walk towards Duke (seekplayer: 54 units a tic, TROOPWALKVELS / PIGWALKVELS 72 through movesprite) with their 4 walking frames (frame 0 the standing picture, 1-3 new: 30 D_PICS entries, en_pics + 26), stop about 770 from him, and now and then (or when near) stop to shoot. A step is taken only into a sector whose floor is at most 24 up or 32 down with 48 of room and with a point 128 further on in a sector (off walls); blocked, they slide along one axis or take a short random detour. Moving between sectors relinks them in the sector thing lists (th_relink). A crouching trooper stays down until its first shot, then gets up. To make room, every enemy picture (standing, shooting, dying, dead, walking) is stored at half width (every other column; D_PICS lv bit 7, set_pic halves SP_W; their size in the world is unchanged): on the 160-column screen that hardly shows. Cartridge: 35 KB left. Tools: `tools/*.sh` here point at this folder (since dukeport_fix68 the copies' cmp_at.sh pointed at dukeport_audio). Tested in jagemu: a trooper 4500 away woke, walked up and shot Duke from 100 to 51. Not yet run on the console.

## dukeport_ai (2026-11-23) -- enemy AI, first step: they fight back

A copy of `../dukeport_inv`. Troopers, crouching troopers and pig cops wake when Duke's view reaches their sector and he is within 6144, turn to face him (8 directions), and shoot when they can see him (a 64-unit ray through the sectors): the trooper's laser 7, the pig cop's shotgun 8-17; nearer hits more often, crouching less. They show their shooting frames (ATROOPSHOOT, ATROOPDUCKSHOOT, APIGSHOOT; 4 shade copies), take Duke's bullets (kick 10, pistol 6-10, shotgun pellet 10, chaingun 9) and blasts (140), have TROOPSTRENGTH 30 / PIGCOPSTRENGTH 100, and die through their dying frames (full-bright) to a body. Duke's armor takes 20-49 %; hits flash the view red; at 0 health the view sinks and A or B (after 2 s) starts him again at the roof with the pistol (world kept). They do not walk yet (no walking frames in the cartridge: 112 KB left). The art is 26 D_PICS entries after the switches (en_pics = count - 26). Tested in jagemu: a trooper 1500 away took Duke from 100 to 16 in 8 s (accuracy lowered after that), eight pistol shots killed it. Not yet run on the console.

## dukeport_inv (2026-11-23) -- the inventory: pick up, show, use items

A copy of `../dukeport_wlist`. First aid, steroids, holoduke, jetpack and night vision (HEATSENSOR, now a pickup) go into the inventory (USER.CON amounts; picked up only if not full) and show in the INV box as Duke draws it: icon, %, ON/OFF (10 patches pre-composed by assets.py), the percentage in THREEBYFIVE. Keypad 8 uses the item shown (with none it opens as before), 9 shows the next. First aid heals to 100 and keeps the rest; steroids double the speed until they wear off (400 tics); jetpack: A up, * down, held 32 over the floor, drains 1 a tic; night vision and holoduke switch on/off and drain (night vision gets a green palette in dukeport_ai; holoduke has no enemies to fool yet). Tested in jagemu: jetpack picked up, 8 lifts Duke, ON 96% drains, off drops him. Not yet run on the console.

## dukeport_wlist (2026-11-23) -- the status bar's weapon list

A copy of `../dukeport_aim`. Duke's weapon_amounts (game.c): rows "2: 48/200" in THREEBYFIVE at Duke's places (96/135/166, rows 182/188/194), the weapon in hand bright (shade 0), held ones shade 12, missing ones shade 21, the slot digit in palette 7. assets.py appends the font (6 shade/palette sets) to the D_SBAR item; duke.c wl_update redraws the block when a weapon or count changes. Shrinker, devastator, tripbomb, freezer show 0/max, dark (not in E1L1). Not yet run on the console.

## dukeport_aim (2026-11-23) -- crosshair in the middle, the gun moved right

A copy of `../dukeport_spclip`. The hand-held frames sit at Duke's own x (assets.py ox = L // 2; it was 13 columns further left), and Duke's CROSSHAIR (tile 2523) is a fourth OP object centred on column 80, row 83 (VIEW_MID): where bullets go. Object list: view, bar, gun, crosshair, STOP (20 longs). Not yet run on the console.

## dukeport_spclip (2026-11-23) -- sprites clipped by a wall a hair behind them

A copy of `../dukeport_elev2`. S's wall-depth test (s_find) gets +8 of slack (the depth is stored >> 13), so a switch or sprite flat on a wall is not hidden by that wall; ref.c follows. A safeguard for the theatre's light switches: they render in jagemu (close-up of switch 363), so if any still look missing on the console, note where. Not yet run on the console.

## dukeport_elev2 (2026-11-23) -- the arcade lift works from outside

A copy of `../dukeport_gcc`. C (or keypad 8) on a lift now works for the lift Duke faces, not only the one he stands on (use_plat: door_ahead(17), then door_ahead(16)). Tested: lift 55 (to the arcade) came down from -23552 to 8192 when used from the corridor. Not yet run on the console.

## dukeport_mirror (2026-11-22) -- mirrors as dark glass

A copy of `../dukeport_enemy`. Only assets.py.
The restroom's magenta grid (and the other mirror, walls 949/960) is Duke's
MIRROR (560): a 10 x 10 marker Build replaces by drawing the room again,
flipped, into the empty sector behind the glass. We have no second pass; the
marker's pixels are now a generated 64 x 64 dark glass (slate, lighter at the
top, two faint diagonal glints, nearest palette colours). No code change, no
cost. A real reflection (a second V/T/W/P pass from the mirrored camera,
clipped to the mirror's columns) stays possible but would about double the
drawing cost while a mirror is in view.

## dukeport_enemy (2026-11-22) -- troopers and pig cops standing (Let's Rock), 5 views by angle; bullets stop at them

A copy of `../dukeport_deco`.
ENEMY_BASE: 1680/1682 -> LIZTROOP 1680-1684, 1744 -> crouching 1744-1748,
2000/2001 -> PIGCOP 2000-2004 (D_PICS 18-32); lotag <= 2 spawn. Frame 1 shows
the record as assets.py made it (as ref.c); from then things_to_gpu picks the
view (game.c animatesprites: k = ((ang + 3072 + 128 - a) & 2047) >> 8, 5-7
mirrored; a = ang8, the nearest 256). An assets pack_spr cache keeps one copy
of a picture however used. data.bin 4.57 MB.
Seen, not new: the restroom's magenta grid (a masked wall: W draws its
see-through pixels; it is in tcache too).

## dukeport_deco (2026-11-22) -- every map decoration (things in DRAM at $090000, MAXTH 512)

A copy of `../dukeport_spr4`.
assets.py takes every drawable sprite (the enemies apart). th_rec moved to
DRAM at $090000 (the program image must end below $020000: statics are in
duke.bin, 84 bytes a thing). data.bin 4.18 MB.

## dukeport_spr4 (2026-11-22) -- sprites keep 4 shade copies too (ref.c follows)

A copy of `../dukeport_reload`.
S: level >> 3, (u << 2 | level) << lh; full-bright pictures lh - 2. assets.py
LEVELS 4. Frees ~400 KB.

## dukeport_reload (2026-11-22) -- the pistol reloads every 12 shots (FIRSTGUN+4 .. +8)

A copy of `../dukeport_weap`.
pistol_clip counts shots; at kb 5 with 12 fired the reload runs kb 5-26
(frames 25-29); the clip falls below our view. Frames past $15FFFF go on at
$080000.

## dukeport_weap (2026-11-22) -- kick, pistol, shotgun, chaingun, RPG, pipe bombs; keypad 1-6, 7 quick kick; their pickups

A copy of `../dukeport_ctrl`.
assets.py composes each frame from player.c displayweapon's parts (x - (w/2 +
xoff), y - (h/2 + yoff); weapon_xoffset 12, gun_pos 80), half width, and keeps
its place on our screen ((x - 26) / 2, y - 31). 25 frames (GF_*), copied to
DRAM at $130000. duke.c: cur_w, wkb (Duke's kickback, 26 a second in
weapon_tic), gun_pick (displayweapon's frame tables), fire_weapon; shoot_ray
(angle, reach); shotgun 7 pellets; chaingun every 3 tics; pipe bomb thrown at
kb 7 (K_BOMB: flies, falls, lies), then the detonator: B sets them all off.
Pickups by GAME.CON / USER.CON amounts (+ health, armor). Keys 4/6 tapped
choose, held strafe. The roof shotgun stays out (an earlier request).

## dukeport_ctrl (2026-11-22) -- Budfolk's controls (A jump, B fire, C use / strafe / look, * crouch, Option run, 0 fps, # timer, Pause)

A copy of `../dukeport_hud`.
From his How to Play screen (Downloads/duke3djag.mp4 ~2 s): D-pad walk/turn;
A jump; B fire; C open/use (with no direction held); C+left/right strafe; C+up/
down look; hold 4/6 strafe; * crouch (eye 22 up, half speed, stays down under a
low ceiling); Option run on/off (off: half speed); 1-6 weapons; 7 quick kick;
8 use; 0 the frame counter; # the stage timer (was keypad 1); Pause.
read_pad reads the whole keypad by Atari's JAGUAR.INC (top row = bit 27);
jagemu's 1/4/7 column has 1 and 7 swapped (its "1" is our 7). taps.sh fires
with B now.

## dukeport_hud (2026-11-22) -- health, armor, ammo on the status bar (DIGITALNUM, Duke's places)

A copy of `../dukeport_lv4`.
duke.c sbar_num / hud_update: the numbers redrawn when they change, the plate
under them put back from the picture. p_health 100, p_armor 0, pistol 48.

## dukeport_lv4 (2026-11-22) -- walls and floors keep 4 shade copies, not 8 (frees ~1.8 MB of cartridge; ref.c follows)

A copy of `../dukeport_fan`.
W: level sat8 >> 6, (u << 2 | level) << log2h. P: flats >> 3, u's shift 14 -
log2h, wmask << (log2h + 2), the Blitter's A1 width 4h; slopes >> 6. ref.c the
same. Shade rows 0 9 18 27. data.bin 5.21 -> 3.41 MB. Byte-exact vs the new
ref.c.

## dukeport_fan (2026-11-22) -- the roof vent fan spins (FANSPRITE frames 407-410)

A copy of `../dukeport_bdoor`.
FANSPRITE's picanm: 4 frames forward. assets.py packs 408-410 (D_PICS 14-16);
duke.c fan_tic swaps SP_ADDR a tic (frame 0 = the record's own, kept in th_z).

## dukeport_bdoor (2026-11-22) -- swinging doors drawn as wall sprites once turned (the stall doors vanished)

A copy of `../dukeport_tcache`.
A turned swinging door's sector leaves its slot (a stall door swings into the
stall, a sector it has no portal to); V gives each column of a visit to the
nearest wall only, so the doorway beat the door's own walls and it vanished
(GPU = ref.c: the algorithm, not a GPU bug). assets.py adds a hidden,
two-sided, Duke-blocking wall sprite per door (lotag $7FFE, hitag its D_SWING
number; the wall's picture as an 8-copy sprite, its height the part the door
blocks); duke.c swing_apply shows and turns it while the angle isn't 0 and
gives the door sector the room's heights; at 0 all is as before.

## dukeport_tcache (2026-11-22) -- T takes each wall's set-up from V's cache (exact)

A copy of `../dukeport_sfind`. `gpu_v.s`, `gpu_t.s`.
T did the same per-wall work as V for every wall run (t_dist, two t_xform,
the near-plane clip with its divides, two t_proj divides, the shift loop).
Every wall of a run passed V this frame, so its WCACHE entry is current: V
now also keeps fa, fb (Pa, Pb as wall fractions, worked out exactly as T
does) in the entry's long 5, and T's t_hit takes c1 c2 (cut to the run),
fa fb, the scaled ends and the shift from it, then goes on at t_shd2. A stale
stamp falls back to T's own path. T_FRAME (unused before) holds the frame.
Start view T 494 -> 430 (-13%); fpsab 8.55 vs 8.40. Byte-exact, regress
clean, strict live run clean.
Tried after it and dropped: V handing W each column's t (a word per column in
DRAM) to save W's divide: W -41 half-lines but V +27 for the DRAM writes.

## dukeport_sfind (2026-11-22) -- S's chain walk one entry ahead (exact)

A copy of `../dukeport_wcache`. Only `gpu_s.s`.
s_find walks a sprite column's CHAIN (DRAM) near to far for the first visit
whose wall is behind the sprite; each entry's load was used at once. Now the
next entry's load is issued before this one is tested (the last reads a word
past the chain, unused), the two depth tests are one compare, and the delay
slots do work. Start view S ~503 -> ~465; fpsab 8.40 vs 8.35. Byte-exact,
regress clean.

## dukeport_wcache (2026-11-22) -- V's per-wall set-up cached per frame (exact)

A copy of `../dukeport_ppipe`. `gpu_v.s`, `duke.c` (boot fill), `engine.h`.
Everything V works out for a wall before its column loop (facing, both ends
in view space, the near-plane clip, both projected columns, the scaled ends
and shift) depends on the wall and the camera only, and the roof's few
sectors are visited many times a frame (105 visits on the start view). Now it
is done at the wall's first visit and kept in WCACHE ($070000, 32 bytes a
wall: frame, c1 << 16 | c2 before the window cut ($7FFFFFFF = culled),
xas << 16 | zas, dxs << 16 | dz, shift); later visits read it and only cut
c1, c2 to their window. The 68000 fills WCACHE with -1 at boot. Reads are
always of an entry stored at an earlier visit: v_pad's 8 DRAM stores come
between, so never a word just stored (the silicon store->load hazard).
Start view V 889 -> 714 (-20%); fpsab 8.35 vs 7.95 (+5%). Byte-exact,
regress clean, strict live run clean.
Tried first and dropped: caching only the transformed points (X, Z) -- no
faster than working them out (two DRAM reads vs ~40 instructions), and it
read words just stored. Lesson from it: a subroutine that returns values
just loaded from DRAM must settle them (`move rN,rN`) before returning if a
caller stores them by index; jas can't see across the return, and on silicon
jagemu the store wrote the old register value (V saw garbage).

## dukeport_ppipe (2026-11-22) -- sloped floors: the divide a pixel ahead (exact)

A copy of `../dukeport_wedge`. Only `gpu_p.s`; ref.c unchanged.
ps_pix used each pixel's divide (Z = |H| FY 16 / e16) on the very next
instruction, so every sloped pixel waited the whole divide. Now the next
pixel's divide (into r24) is started first and runs while this pixel's level
and texel are worked out; the last pixel starts none (past the end e16 can be
0: a ceiling's far rows). r24 (ceiling/floor) is kept in PV_CF meanwhile.
Start view P 741 -> 710 half-lines; fpsab 7.95 vs 7.90. Byte-exact (cmpset,
4 extra views), regress clean, strict live run clean.

## dukeport_wedge (2026-11-22) -- W's column loop in registers (exact)

A copy of `../dukeport_sblit` (console-tested 2026-11-21: runs fine, roof
over 8 fps). Only `gpu_w.s` changed; ref.c unchanged.

What W spends its time on (ref.c counters, start view): 127 SEG records,
1177 column-visits, of which 1017 are portal columns and only 180 wall parts
are drawn. So W is mostly per-column bookkeeping for portals (t, Z, the
ceiling/floor rows, the sprite chain, the plane word), not drawing.
- The column's values stay in registers (r3 u0, r4 d0, r5 the open-rows
  word, r6 t, r10 Z, r7 yc, r8 yf, r9/r2 nu/nd); they go to WV only around a
  call (w_part, w_sky). All four row computations are inline (w_row is gone;
  r24 = w_col, r26 = 32768 for the clamp). Portals fall through; a solid wall
  is a side path; an upper/lower wall with no rows is skipped without a call.
- The sky (most roof sectors have a sky ceiling): a column with no sky rows
  left (u0 >= yc, yf >= d0) just zeroes its half of the plane word: no
  spills, no call. Only columns with sky rows take the old path.
- w_seg: the per-record longs (flags, x1/x2, tn dtn td dtd, vis) load
  straight into registers; ZA .. DHNF (13) and the two parts (8) are copied
  into WSEG (21 of 29 longs). A try that left the parts in DRAM (w_part
  reading the record) drew frame 1 right but left the vent box undrawn from
  frame 2 on (S filled the holes, 1700 half-lines): reverted, cause not
  found. Keep W's reads in the column loop to GPU RAM.
GPU vs ref.c 0 bytes (cmpset 7/7, street, auditorium, lobby views); regress
clean (vent walk to 274, play3, taps). Start view W 1449 -> 1313 half-lines
(-9%); fpsab over 1200 fields 7.90 fps vs sblit's 7.65 (+3%).
Hardware risk: low (no new Blitter use; same registers and DRAM access as
before, fewer of them).
**Console (2026-11-22):** runs fine (wedge runs fine), faster again; the
user notices some input lag now that the frame rate is higher.

## dukeport_sblit (2026-11-21) -- sprite columns by the Blitter (exact)

A copy of `../dukeport_wfast` (the game; the self-test lives in
`../dukeport_blittest`, which passed on the console 2026-11-21: DCOMPEN at
8 bits from the cartridge, steps 1, 0.7, 1.6, -1.3). Only `gpu_s.s` and
`gpu_defs.inc` (BCMD_SPR = BCMD_COL + DCOMPEN, B_PATD) changed; ref.c
unchanged.
- s_start, after the hole fill: A1_FLAGS = A1F_COL, A2_BASE = this frame's
  screen, A2_FLAGS = A2F_COLUMN, A2_STEP = a row, B_PATD = all 255.
- A column's run before the clamp (n1 rows, sfast's split) of SB_MIN (4)
  rows or more is one blit: A1_BASE = the column's phrase, its offset into
  x; straight x = off + v by vstep; flipped x = ((h - 1 + off) << 16) +
  65535 - v by -vstep (the same texels as h - 1 - (v >> 16)). The GPU goes
  on to the next column while it draws.
- Shorter runs and the clamped tail stay on the GPU, which first waits for
  the Blitter (s_gpu, the tail): a farther sprite's blit must not land on a
  nearer sprite's pixels. s_done waits too.
GPU vs ref.c 0 bytes (cmpset 7/7 + auditorium, street, lobby doors);
REFSWEEP 46128 views, 0 failed, worst undrawn 0; regress clean. Start view
S ~900 -> ~510 half-lines; fpsab 7.65 fps vs wfast's 7.10 (+8%).
Hardware risk: the first time S issues blits on silicon (the GPU path
before; W and P have blitted for a long time). If sprites tear or the game
hangs in S, compare with dukeport_wfast.
**Console result (2026-11-21):** runs fine, no sprite problems seen; the
roof frame counter crossed 8 fps (jr5 was 6.6).

## dukeport_wfast (2026-11-20) -- fewer branches and jumps in W (exact)

A copy of `../dukeport_slopefast`. Only `gpu_w.s` changed; ref.c unchanged.
- Clamps without branches (GPU sat8/sat16): w_row's height to -32768..32767
  (sat16 of h + 32768, then - 32768); the sprites' depth word (Z >> 3 up to
  $FFFF); w_part's Z (up to 65535) and shade level (sat8 of 8x, as P).
- w_part's v-step divide by 5 overlaps the row - horizon work.
- w_row inlined at the column's two calls (ceiling, floor rows); the portal
  calls still go through r24. w_row's open rows load once, after its cmp.
- w_sky moved ahead of w_part, so a wall part falls into w_blitcol (the sky
  jumps there instead).
GPU vs ref.c 0 bytes (cmpset 7/7 + auditorium, street, lobby doors);
REFSWEEP 46128 views, 0 failed, worst undrawn 0; regress clean (the vent
walk ends 1 unit further in x: frame pacing, not drawing). Start view W 1510
-> 1449 half-lines; fpsab 7.10 fps vs slopefast's 7.00.
phaseprof before: W's time is spread over many small per-column pieces
(jump refills 14%, DRAM 15%: the SEG copy, plane buffer and chain stores);
no single loop left to tighten. Bigger W gains need structural changes
(OPTIMIZE.md item 4: T hands W each wall edge's rows).

## dukeport_slopefast (2026-11-20) -- a leaner sloped-floor pixel loop (exact)

A copy of `../dukeport_pfast`. Only `gpu_p.s`'s sloped planes (p_slope,
ps_col, ps_pix) changed; ref.c unchanged.
- Z = |H| FY 16 / e16 is clamped at 32767 exactly where e16 <= E0 =
  floor(|H| FY 16 / 32767) (or e16 < 1). e16 is linear down a column, so
  those rows are one run at an end -- a floor's first, a ceiling's last --
  and all one texel: worked out once a column and filled. The pixel loop
  has no Z tests left.
- The shade clamp is the GPU's sat8: clamp(v, 0, 31) >> 2 =
  sat8(8v) >> 5, and 8v = (Z >> 2) vis >> 13 + shade << 3 (shade << 3 kept
  per plane). No branches in the loop but its own.
- About 45 instructions + nops a pixel -> 31, one branch.
GPU vs ref.c 0 bytes (cmpset 7/7 + auditorium, street, lobby doors);
REFSWEEP 46128 views, 0 failed, worst undrawn 0; regress clean. Start view
P 783 -> 741 half-lines; fpsab 7.00 fps, same as pfast (under its
resolution). phaseprof: ps_pix is still ~31% of P -- its divide a pixel
(div stalls 10% of P), two imults and the cartridge read. Fewer divides
(one every 2-4 rows, interpolated) would change pixels: ref.c must mirror it.

## dukeport_pfast (2026-11-20) -- floor span set-up once per plane (exact)

A copy of `../dukeport_sfast`. Only `gpu_p.s` changed (OPTIMIZE.md item 2,
step A); ref.c unchanged. Blitter register writes are in the same order as
before (no new silicon behaviour).
- p_plane now works out what every span of a plane shares and keeps it in
  PV slots 10-22: min(|H|, 32767) x FY, vis, shade, 20 << shift, shift - 2,
  -log2h, 13 - log2h, wmask << (log2h + 3), hmask, the Blitter thresholds
  w/h << P_BSH, h << 16, w << 16, and A1_FLAGS (slot 8).
- p_mul is inlined in p_span (no jump there and back; r1 - 80 once).
GPU vs ref.c 0 bytes (cmpset 7/7 + auditorium, street, lobby doors);
REFSWEEP 46128 views, 0 failed, worst undrawn 0; regress clean. Start view
P 803 -> 783 half-lines; fpsab 7.00 fps vs sfast's 6.95.

Why so little: phaseprof (PHASE=4 OVL=p) on the start view puts span set-up
at only ~15% of P. The sloped-floor pixel loop (ps_pix, ps_z, ps_l2: a divide,
a shade clamp and u, v every pixel) is ~36%, the Blitter register writes
(pb_waited) ~9%, the plane record copy (p_copy, 15 longs from DRAM) ~7%.
The sloped loop is the next floor target.

## dukeport_sfast (2026-11-20) -- a faster sprite pixel loop (exact)

A copy of `../dukeport_fy160`. Only `gpu_s.s`'s pixel loop changed (OPTIMIZE.md
item 1, step A); ref.c is unchanged because the output is identical.
- The clamp of v to h - 1 left the loop: one divide a column finds the rows
  before v reaches h (ceil((h << 16 - v) / vstep)); the rows after it all show
  texel h - 1, drawn by a tail loop that loads it once (or skips the tail if
  it is see-through).
- The y-flip test left the loop: two loops, straight (column + tv) and
  flipped (column + h - 1 - tv).
- PITCH and 255 sit in registers; the count's subq fills the see-through
  branch's delay slot. About 19 instructions + 3 nops a pixel -> 10 (11 flipped).
GPU vs ref.c 0 bytes (cmpset 7/7 + auditorium, street, lobby doors);
REFSWEEP 46128 views, 0 failed, worst undrawn 0; regress clean (vent 274,
taps all 4 rockets). Start view: S 1091 -> ~880 half-lines; fpsab 6.95 fps vs
fy160's 6.75 over 1200 fields. On that view W (1510) is now the biggest stage.

## dukeport_fy160 (2026-11-19) -- Build's own vertical scale

A copy of `../dukeport_doors`. FY (rows per unit of Z/Z) 192 -> 160, Build's
own at 320 x 200. 192 was Build's 160 x the VGA pixel's 1.2, and made the
picture 1.2x taller than DOS: floors looked deep, and the swinging doors'
top and bottom edges fell off our 166 rows (they read as flat slabs).
Budfolk's video (the user's `duke3djag.mp4`) shows the roof planks more
compressed, as DOS and now ours. Every constant derived from FY changed in
the GPU and ref.c together:
- P: |H| * FY * 16 = 2560 (shifts 11 + 9, were 11 + 10); a slope's horizon
  hz16 x FY / 256 = x 5 >> 3 (was x 3 >> 2) -- gpu_p.s, ref.c slope_col.
- W: v a row = Z |yrepeat| x 16 / 5 (was x 8 / 3); the sky one texel a row
  (65536 = a shift: `mult` takes 16 bits; was 54613 = 160 / 192) -- gpu_w.s,
  ref.c, duke.c's C_SKYV0.
- S: texels a row Z x 1638 / yrepeat (4 x 65536 / 160 = 1638.4; was 1365).
- engine.h / gpu_defs.inc FY; duke.c's aim and rocket climb use FY by name.
GPU vs ref.c 0 bytes (cmpset 7/7 + auditorium, street, lobby doors);
REFSWEEP 46128 views, 0 failed, worst undrawn 0; regress clean (vent 274,
play3, taps all 4 rockets). A little faster (smaller sprites): start view
S 1206 -> 1091, P 830 -> 804 half-lines; fpsab 6.75 fps vs doors' 6.55 over
1200 fields. `shots/fylook.png`: DOS | FY 192 | FY 160 (roof, auditorium,
street; DOS's view is 200 rows with no status bar, ours 166).

Budfolk's counter (same place as ours, top right of the right INV box),
read off the video frame by frame: roof 22.7, 20.1, ~15.6; street ~15.4,
17.0. Ours on hardware (jr5): roof 6.6, street 13.5. The roof is the gap.

## dukeport_doors (2026-11-19) -- every door and switch in E1L1

A copy of `../dukeport_jr6` (the rebuild's best). duke.c and assets.py only;
no renderer change (GPU vs ref.c 0 bytes, cmpset 7/7; regress clean; fps
within 1% of jr6 over 1200 fields).
- **Sliding doors** (sector lotag 25 + SE 15; 215/216 upstairs, 219/220
  locked): sector.c case 25 / actors.c case 15. The whole sector slides 16 a
  tic along the SE's angle (reversed by each use) for extra >> 3 tics = 512
  units, then back. Every sector's `extra` is 256 when the level loads
  (premap.c) unless a GPSPEED sprite (picture 10) sets it -- the map's -1 is
  never used.
- **Stretching sectors** (lotag 27 + SE 20): the auditorium's stage
  curtains (sectors 1, 2, 21, 22, 150, 151, GPSPEED 2560). The SE's two
  nearest points move 8 a tic, out 2560 units (~12 s), and back.
- **Activators** as operateactivators: a switch or touchplate's lotag
  operates every ACTIVATOR of that lotag -> its sector by lotag (20 ceiling
  door, 23 swinging, 25 sliding, 27 curtains) or lift; ACTIVATORLOCKED
  (picture 4, new kind 4 in D_TRIG) locks its sector at the start and each
  activation toggles the lock (C on a locked door does nothing).
- **Every switch sprite** works (not only the light switches): SLOTDOOR,
  DIP2, ACCESS, LIGHTSWITCH2 -- 12 in E1L1 (SP_CST 64), both pictures in
  D_PICS. The access switch (490, pal 21) needs the blue access card
  (sprite 449; SP_CST 128, `have_card` on pickup). So: the slot switch at the
  back of the auditorium (338, channel 135) turns its lights off and opens the
  curtains (and the lift in 176); switch 490 with the card unlocks the
  sliding doors 219/220.
- **Swinging doors**: 64 a tic (extra 256 >> 3 x 2: 8 tics a quarter turn,
  was 32); direction as DOS (away from Duke).
- D_MOVER (item 18): the sliders and stretchers with their wall lists
  (assets.py). inside()'s boxes are unbounded for all their walls' sectors.
  mover_tic skips while nothing moves (`mv_busy`).
- Test flags: `-DSWING_TEST=ang` (swinging doors start turned), `-DTEST_CARD`
  (start with the card). Debug long $17F0FC = the view angle.
- jagemu checks (silicon, strict, stale DRAM): sliders 215/216 open 512 and
  shut; 219/220 stay shut until switch 490 with the card, then slide;
  switch 338: sector 305 shades back to 17/15 and curtain point 8 moves
  2192 in 600 fields; lobby doors exactly 90 degrees in 8 tics and back.
- The swinging doors "strange and flat" (hardware, 2026-11-19): compared at
  fixed angles with DOS (`-DSWING_TEST`, `dosrot.sh` in the session notes;
  `shots/rotcmp.png`, DOS left): the geometry matches (same gap at 22, 45, 67
  degrees). What differs is the framing: our view is 166 rows and FY = 192
  makes everything 1.2x taller than DOS, so the panels' top and bottom edges
  (DOS shows them slanting away under the ceiling) are off our screen and
  the doors read as flat full-height slabs. FY = 160 would match DOS; it is
  baked into P (3072), W (8/3) and S (1365) as well -- not changed, the
  user's call.

## dukeport_swing (2026-11-14) -- swinging doors, doors that shut by themselves

A copy of `../dukeport_switch`. C opens Duke's swinging doors (sector lotag
23 + SE 11; E1L1 has 11: the lobby's double doors 145/146, 53/54, 86/87,
97/98, singles 143, 79, 80). As sector.c case 23 and actors.c case 11: every
door of the SE's hitag in the same state starts, reverses its direction and
turns its sector's points about the SE (the pivot) a step a tic to a quarter
turn, dragging the neighbours' matching points (Build's dragpoint, the lists
made by assets.py, D_SWING item 17). Duke in the way (a door wall within
144, clipinsidebox): the door steps back and waits 8 tics. Speed: Duke's
step is (sector extra >> 3) x t[3]; extra is -1 here, which also makes it
turn against t[3] (we had the doors swinging into Duke until that). DOS
Duke measured (dosctl at the lobby doors, shots/dosdoor.png): ~60 degrees at
0.68 s, open by 1.2 s, so 32 a tic (16 tics, ~0.6 s). The 68000 writes the
points between frames (swing_commit, beside commit_sectors) with the moved
walls' collision normals (and the walls ending at moved points) worked out
again. The GPU takes the walls from DRAM each frame, so nothing changed in
the overlays. SE 10 (auto-close): a door whose sector has one shuts again
after its hitag in tics while Duke is out of that sector -- swinging doors
53/54, 86/87, 97/98 (192 tics) and the ceiling doors 85, 101 (64) and 242
(128). door_ahead (the C search) now also looks at the walls of the sectors
next to Duke's, as Duke's neartag does (door 53/54 stands in its own
sector 93, not in a sector Duke can be in before it). Tested in jagemu
(strict, silicon): lobby doors open away from Duke and he walks through
(`shots/swrow.png`); 53/54 open and shut themselves (`shots/acrow.png`);
door 85 opens and shuts after 64 tics. GPU vs ref.c 0 bytes (doors shut);
frames drawn as dukeport_switch. Still not done: sliding doors (25 + SE 15),
the theatre's stretch doors (27 + SE 20) and switch activators.

## dukeport_switch (2026-11-14) -- light switches; doors checked

A copy of `../dukeport_floorfade`. C now works Duke's light switches: the
switch sprite Duke faces within 1280 (45 degrees either side) flips, with
every switch of its channel (both pictures in the cartridge, D_PICS 14+), and
the channel's SE 12s step as sector.c's checkhitswitch: off -> flickering on
-> (C again) going off. Each tic (actors.c) "on" brings the floor, ceiling
and walls down 2 until the floor reaches the effector's shade; "off" puts the
floor and ceiling back to their own shades and the walls to the floor's (as
Duke). Sprites in the sector take its shade. D_LIGHT (item 16) holds the
switch pictures and each SE 12 (sector, channel, shade, own floor and ceiling
shade, start state, its walls); the 7 light-switch sprites are now in the
cartridge (118 sprites). Tested in jagemu: switch 448 (channel 200) at
(25014, 48918) facing 548: sector 18 12/16 -> -4/0, sector 136 16/16 -> 8/8,
and back on the second press (`shots/swrow.png`).
Doors: C already opened Build's ceiling doors (lotag 20); all four in E1L1
(sectors 85, 101, 242, 286) open from their doorways (`shots/doors.png`).
Not done: swinging doors (lotag 23 + SE 11, 11 sectors: the walls rotate),
sliding doors (25 + SE 15, 4) and the theatre entrance's stretch doors (27 +
SE 20, 6), and switches' activators (sprite 338 also works channel 135's
doors). Two jcc68k traps met: "int b = *d++, pk = *d++;" moved d once (a
misread count overran se12_w into the next statics), and a break inside a
braced if in an inner for looped forever -- both rewritten (plain indexing,
a helper that returns). Statics aren't zeroed at boot: set them in setup.
Debug words: $17F0F4 C presses << 16 | the switch found + 1, $17F0F8 the pad.

## dukeport_floorfade (2026-11-14) -- floors fade as Build's

A copy of `../dukeport_bright`. Build shades floors and ceilings by depth
at 4/5 of the walls' rate: hline's horizlookup2 with globalcisibility
(640) works out to a shade per 1280 units of depth, walls (swall with
globalvisibility 512) a shade per 1024, at 320 x 200. Ours used the walls'
rate for both, so big floors darkened too soon. T now stores the plane's
visibility factor x 64 / 5 (4 more bits); P shifts by 16, not 12 (flat and
sloped); ref.c the same. `shots/cmp_street.png`, `cmp_audfront.png`
(DOS | blitfloor | bright | floorfade). 0 bytes in all views; timing as before.

## dukeport_bright (2026-11-14) -- the theatre's lights, Duke's sprite shades

A copy of `../dukeport_blitfloor`; assets.py only. Why the auditorium was
~10 shades darker than DOS: Duke turns lights on as the level loads
(premap.c): a switch sprite drawn in its "on" picture (switch + 1) starts
the light effectors (SE 12) of its channel, each bringing its sector's floor
and ceiling and walls (hitag != 1) down 2 shades a tic until the floor is at
the effector's shade. In E1L1 the slot switch (sprite 338, channel 135)
lights the auditorium and the rooms off it (curtain wall 6 -> -4), and
sprite 320 channel 141. Now applied to the map when it is converted.
Measured first: the curtain's depth is the same in both (3588), DOS's
picture matches shade ~3 where Build's formula without the lights gives 13.
Also Duke's sprite shades (game.c animatesprites): a sprite takes its
sector's floor shade (ceiling's under a sky), not its own -- except
wall-aligned sprites and neon signs (their own) and cracks and bullet holes
(16: the booth's crack was drawn white, DOS dark). `shots/audit.png`,
`audit2.png`, `cmp_audfront.png`: DOS | before | after. GPU vs ref.c 0 bytes
(roof, auditorium, street).

## dukeport_blitfloor (2026-11-14) -- floor spans by the Blitter

A copy of `../dukeport_corner`. P hands flat floor and ceiling spans to the
Blitter, Jaguar Doom's r_phase7 recipe: one row, A1 walking the picture by
A1_INC/A1_FINC a pixel (XADDINC), A2 the screen (XADDPIX). The pictures are
column-major (8h bytes a column), so A1 is an 8h-wide window: y = u's column,
x = the shade level's rows + v's row; the picture's address below a phrase
goes into A1's x. The Blitter can't wrap, so a span is cut where u or v
leaves the picture (two divides a piece, as W's columns). Spans of 8+
columns whose u and v step under 1/8 of the picture a column go to the
Blitter (P_BMIN, P_BSH); the rest, and sloped planes, stay on the GPU. The
texels are the same either way, so ref.c is unchanged: 0 bytes in all views.
The GPU computes the next piece while the Blitter draws, and P waits for the
last blit at its end. P: 983 -> 829 half-lines at the start view (-16%),
350 -> 305 turned; the frame 10.4 -> 10.1 fields. The Blitter is busy only
~6% of the GPU's time: what is left in P is the GPU's per-row setup (three
divides a span: distance, du, dv) and MakeSpans -- the next thing to cut
(a per-row distance table, Doom's yslope). gpu_p.bin's budget is now its
real one, 2784 (SPANS at $F03BE0). Thresholds 4/14, 4/15, 2/15 measured: no
better.

## dukeport_corner (2026-11-13) -- the last missing fence panel

A copy of `../dukeport_light`. The user's photo (fence build on hardware):
the panel right of the roof's east corner post missing. ref.c showed the
same gap, so not S: sprite 573 was never in the cartridge. assets.py keeps
decorations inside a box of +-SPRITE_RANGE around the start; 573 sits 9,247
east of it. SPRITE_RANGE 9000 -> 10000 adds exactly that sprite (111 sprites
now). `tools/corners.sh` (the running game, the 68000 picking sprites, vs
ref.c, facing each roof corner) and `shots/corner2_dos_after.png` (DOS |
ours): the corner is whole. GPU vs ref.c 0 bytes; vent walk strict clean.

## dukeport_light (2026-11-13) -- the dark street and theatre

A copy of `../dukeport_fence`. On hardware the theatre entrance and the
ticket booth behind it were near-black. Their sectors (265, 206; also 264,
207) have visibility 240; Build uses `(uint8_t)(visibility + 16)`, which
wraps 240 to 0: no distance shading at all. T and ref.c used `vis + 16` =
256, sixteen times the normal fog. Now masked to a byte (gpu_t.s, ref.c;
sprites already were, assets.py). DOS vs before vs after:
`shots/entrance.png`, `shots/lobby.png` (doors, posters and the lit canopy
under NOW PLAYING; the booth's blue tiles). GPU vs ref.c 0 bytes at the
lobby, street and roof.

Measured but not changed (tools/falloff.sh, calib.py, visrule.sh): the
auditorium curtain (sector 305, visibility 16) stays brighter in DOS than
ours out to ~4000 units (ours a shade table darker); the roof matches; other
visibility-16/32 rooms match or come out a little brighter than DOS. No
single rule fits all of them; Duke's runtime light effectors (SE 3/4/12)
don't explain it either. Left for later, with DOS pictures to check against.
Also seen: the cracked-wall sprite in the booth is drawn large, white and at
mid-height; DOS shows a small dark crack near the floor.

## dukeport_fence (2026-11-13) -- the missing rooftop fences

A copy of `../dukeport_sbar320`: on hardware (slopedraw) fence sections were
missing from the roof's edge. 21 of the 30 rooftop fence sprites (pic 913)
sit in sector 310, the void past the edge (floor 50176), just beyond the
ledge walls. S drew a sprite only inside visits of its own sector, so a
fence vanished wherever 310 was seen through another sector first (the
sky-band strips, the ledges). Now as Build: W keeps, per column, the chain of
visits through it, near to far (CHAIN $198000, 32 longs a column: [0] the
count, then each visit's open rows and wall depth, the plane buffer's
second long); S draws a sprite column in the first visit whose wall lies
behind it, in that visit's open rows, whatever its sector. The "sector
visited?" filter and the per-sector visit list (VK) are gone. W counts in
GPU RAM (W_KEYS) and copies the counts to CHAIN at its end: storing a count
to DRAM and reading it straight back was a silicon store->load round trip
(strict caught it on a one-column visit). ref.c the same.

Checks: 10 views GPU vs ref.c 0 differing bytes / plane-buffer columns;
REFSWEEP 47,904 views (walls, floors) clean; vent walk strict clean;
`tools/fencegrid.sh` (ref.c before/after at 16 angles) and
`shots/fence_dos_old_new_640.png` (DOS | before | after): the fences match
DOS. Cost at the start: 10.2 -> 10.5 fields (W +100, S +40 half-lines).

## dukeport_sbar320 (2026-11-13) -- the status bar at full width

A copy of `../dukeport_slopedraw`: on hardware the half-width (160) status
bar was unreadable apart from the frame counter. PWIDTH is one VMODE setting
for the whole screen, so the DSP now switches it every field: PWIDTH 8 (the
160-wide 3D view) at the top of the field, PWIDTH 4 at half-line 414
(dsp.s SPLIT_HL). The bar is stored 320 wide (assets.py, DIGITALNUM glyphs
8 x 10) and sits 2 black lines below the view (duke.c SBAR_GAP, XPOS 16
narrow pixels = the view's 8 wide ones), so a switch a line early or late
lands in black. The renderer is unchanged. (Not done as a scaled OP object:
../tr1jag's hardware notes: horizontal OP scaling starves the bus and blacks
the display.) jagemu models no PWIDTH: its screenshot shows the view 160 and
the bar 320 pixels wide (`tools/sbarshot.sh`); strict clean. Hardware only
can show whether the split is clean.

## dukeport_slopedraw (2026-11-13) -- sloped floors and ceilings

A copy of `../dukeport_fire`: a sloped floor or ceiling is drawn exactly,
pixel by pixel, instead of flat at its height under the camera (the roof's
vent box, sectors 234/235, smeared into a triangle).

- T (`t_plane`, end): a sloped plane's PLANE record gets bit 0 in PL_PB, its
  true (unclamped) height under the camera in PL_H, heinum (PL_HEI) and the
  first wall's normal against the view (PL_NF, PL_NR; AXIS with the wall's
  first point as origin). PLANE_LONGS 12 -> 15.
- P (`p_slope`): column by column over the plane buffer's rows. 1/Z is linear
  down a column: Z = |H| * FY * 16 / e16 with e16 stepping 16 a row from
  (y - hor) * 16 - hz16 (hz16 = the column's horizon from heinum and the
  normal); u = U0 + (Z * Ku) >> (shift - 2), Ku = FU + RU * t / 160 (v
  likewise); shade from Z as for flat spans. One divide a pixel.
- ref.c: `slope_col` the same, byte for byte (engine.h has the formulas).

Checks: `tools/cmpset.sh` 7 views 0 differing bytes / plane-buffer columns;
REFSWEEP 47,904 views around the box: 0 faults, 0 undrawn; jagemu silicon
strict walk over the box clean. Cost: facing the box P 908 -> 1249
half-lines, the frame 9.1 -> 9.8 fields (no change without slopes on view).
Compared with DOS Duke at the same pose (`../tools/dosview.sh`): the box's
shape and grille panels match; ours is ~20% taller (DOS Build squashes for
the 320x200 pixel; see CLAUDE.md) and a little lighter.

## dukeport_fire (2026-11-13) -- the fire button

A copy of `../dukeport_skyreg` with one change in duke.c: A was only seen as
a press when it was up at one frame's pad read and down at the next; a
release and new press while the GPU drew (~10 fields a frame) was lost --
"the fire button doesn't work most of the time". Now the 68000 notes every
up->down change while it waits (PAD_POLL), counts A presses (up to 2 kept),
each press fires once as soon as the gun is ready, and holding A keeps firing
(as Duke's pistol does). `tools/taps.sh`: two taps a frame apart fire twice
(once before); a 40-field hold keeps firing until the RPG is empty.

## dukeport_skyreg (2026-11-13) -- the roof freeze

A copy of `../dukeport_slope` with one fix: **the black screen running up to
the vent box** (seen on hardware with dukeport_blitd). Reproduced in jagemu
(`tools/vent.sh`: strict stops at a GPU divide by zero in P once Duke is up
on the box). Cause: W builds a column's plane-buffer word (ceiling and floor
rows for P) in r13 and calls w_sky in between; since the Blitter walls
(blitw/blitd) w_sky ends in w_blitcol, which uses r13 as scratch, so the word
came out OR'd with `$00F037xx` (the address of wb_loop). P then got floor
rows up to ~246 for any visit with sky on view: SPANS (200 longs at
$F03BE0) ran over its PLANE record (PREC) and, at row 221, its saved return
link (PV+5) -> garbage divides or a jump into nowhere. Usually the rows fell
below the view (166) where nobody looks; up on the box the far sky band
pushed them past 200. The GPU-drawn builds (items, 160) didn't touch r13 in
w_sky. Now the word is rebuilt / reloaded (WV slot V_PBW) after each w_sky.

ref.c can dump its plane buffers (REFPB); `tools/cmp_at.sh` now compares
them with the GPU's too (the screen compare only covers rows < 166, which is
how this hid). `tools/cmpset.sh` runs 7 rooftop views: all 0 differing bytes,
0 differing plane-buffer columns (before: 975 bytes differed at the crash
view). jagemu silicon strict: the walk up, over and down the box is clean.

## dukeport_slope (2026-11-13) — work in progress

A copy of `../dukeport_blitd` with Duke's status bar (BOTTOMSTATUSBAR at
half width, its own OP object below the view) and a frame counter in place
of the word KEYS (DIGITALNUM glyphs, updated every half second by the
68000 into SBAR_RAM $1A8000). The 3D view is 166 rows (ROWS), horizon and
crosshair at row 83 (VIEW_MID). Frames byte-identical to ref.c over the
view; strict clean; 9.6 fields a frame. Not tested on hardware.

Not done yet (see CLAUDE.md): the roof crash seen on hardware with
dukeport_blitd, sloped floors, the spinning fan, missing roof fences.

## dukeport_blitd (2026-11-13)

A copy of `../dukeport_blitw`: on hardware the Blitter walls drew garbage
and froze. blitw ran a column as one inner-loop run with the screen pointer
moving down inside it (A2 YADD1) and the texture by A1 XADDINC -- a recipe
jagemu models but nothing shipped uses. Now Jaguar Doom's (R_DrawTexture,
r_phase6.gas, proven on hardware): a column is an OUTER loop of one-pixel
rows (B_COUNT rows << 16 | 1), both pointers XADD0; after each row A1 moves
by A1_STEP + A1_FSTEP (UPDA1 | UPDA1F: x = v, v a row) and A2 by A2_STEP =
+1 row (UPDA2). B_CMD $01800F01.

jagemu didn't model UPDA1F (the fractional outer step); it was added to
cobweb-main/sim/crates/jag-core/src/tom/blit.rs (step_outer_frac) and
jagemu rebuilt. Frames byte-identical to ref.c (roof, street, booth,
lobby); strict clean; 9.8 fields a frame, as blitw. Not tested on hardware.

Known: sloped floors/ceilings are drawn flat (the roof's slanted vent box,
sector 234, comes out as a smeared triangle) -- needs real slope drawing.

## dukeport_blitw (2026-11-13)

A copy of `../dukeport_160` with walls and sky drawn by the Blitter (the
way Budfolk's port draws): W works out each column part (picture column,
v, v a row) and hands it to the Blitter as one run down the screen column
(A1 PIXEL8 XADDINC, x = v stepped by A1_INC/A1_FINC; A2 PIXEL8 WID160
XADD0|YADD1; B_COUNT 1 << 16 | rows), split where v wraps the picture;
the GPU works out the next column while the Blitter draws. W waits for the
last blit before P and S draw. Floors and sprites are still GPU loops.
Frames byte-identical to ref.c (roof, street, booth, lobby); jagemu silicon
strict clean; 9.8 fields a frame at the start (11.2 in dukeport_160).

## dukeport_160 (2026-11-13)

A copy of `../dukeport_items` with one change: the screen is 160 columns of
one byte each (PITCH 160) and VMODE PWIDTH 8 ($0EC7) shows each pixel two
wide -- Jaguar Doom's mode, and Budfolk's 160-column mode. The GPU writes a
byte a pixel instead of a doubled pair; the pistol and RPG pictures are
stored at half width. Frames byte-identical to ref.c; jagemu silicon: 11.2
fields a frame at the start (12.4 before). jagemu doesn't model PWIDTH (its
screenshots show 160 pixels unstretched): only hardware shows the width.

## dukeport_items (2026-11-13)

A copy of `../dukeport_fix`:

- **The projector booth (horizontal bars, then broken):** walking into the
  booth window carried Duke through it: a 4-field step (176 units) crossed
  the 160-deep window ledge and the window wall at once, leaving him outside
  his sector. Movement now goes in pieces of at most 64 units, and a piece
  that would leave Duke in no sector is undone.
- **Explosive sectors (SE 13):** duke.c shut only the first 8 of the
  level's 26 at the start (and ref.c handled ang != 512 differently), so
  sealed sectors drew open -- likely the floor "to infinity". All 26 now,
  as Duke does (ang 512: the ceiling or floor at the effector's z; else
  both, the blast putting the ceiling straight back).
- **Slopes:** a sloped floor or ceiling is drawn at its height where the
  camera is; that point is now kept within the sector's own corners
  (S_DMIN / S_DMAX), so a slope seen from far off can't come out at eye level.
- **Jumping:** Duke's jump (player.c: 64 units, 20 tics) and his step: any
  floor below his eye (clipmove's flordist), as the original. From the
  street: the crate (64 up), the awning (sector 163, 72 more), the block
  (293, 88 more).
- **Items:** every pickup in the level is drawn (full-bright: one shade copy
  each, the cartridge is nearly full) and picked up by walking over it; the
  roof's shotgun is gone. RPGSPRITE gives the RPG (4 rockets, selected);
  RPGAMMO adds 4. Only these two do anything yet.
- **The RPG:** Option switches pistol / RPG; A fires a rocket (Duke's
  speed, 644 a tic) that explodes at a wall, floor, ceiling or anything it
  can blow up (radius 1780). The cracked walls (CRACK1-4 with a hitag) open
  their SE 13: the theatre entrance (hitag 237) opens to a rocket.
- **Touchplates, activators, lifts (SE 31):** the touchplate on block 293
  raises the RPG's pit (sector 262) to the top.
- The sky is stored 256 rows tall (the view reaches rows ~50-250 of 300),
  freeing 256 KB of cartridge for the items.
- The 68000: sprites go to the GPU only from sectors V visited last frame
  (or within 3072 of Duke); record helpers are macros (jcc68k doesn't
  inline: a function call per record read had made the 68000 the bottleneck).
- Test builds: `-DSTART_X= -DSTART_Y= -DSTART_SECT= -DSTART_ANG= -DSTART_RPG`.
  Duke's state goes to $17F0E0 (x, y, z, sector, weapon | rpg << 8 | ammo << 16).

jagemu silicon strict: roof, street and booth frames byte-identical to
ref.c; crate -> awning -> block -> lift -> RPG -> rocket at the theatre crack
all run (the entrance sectors 171/172 open). Not tested on hardware.

## dukeport_fix (2026-11-13)

A copy of `../dukeport_action` with two fixes for what the street showed
on hardware:

- **Holes (garbage on screen):** V sometimes lost a column at a portal's
  corner (the next sector's wall there is exactly as deep as the portal,
  and rounding put it in front), so no sector was drawn behind the portal
  in that column. On the console an undrawn pixel shows whatever an older
  frame left there. Now W saves each column's still-open rows at its end
  (HOLES, $18D000) and S first copies them from the last whole column to
  the left. ref.c does the same (`fill_holes`). REFSWEEP around the street
  (72,000 views): worst undrawn 1,266 pixels before, 0 after. (A slack in
  V's depth test was tried and rejected: sectors saw each other through
  the corner back and forth up to the 256-visit limit.)
- **Doors and SE 13:** the 68000 moved a door's ceiling while the GPU was
  drawing, so V and W could see different maps in one frame. The game now
  moves its own copy (S_DCZ, `se13_z`) and `commit_sectors` writes them
  into the sector records just before each frame, with the GPU idle.

Also: test builds can start anywhere (`-DSTART_X= -DSTART_Y= -DSTART_SECT=
-DSTART_ANG=`). Street views byte-identical to ref.c; all 4 doors open and
shut in jagemu silicon strict; the vent-to-street path still works.

## dukeport_action (2026-11-12)

A copy of `../dukeport_move` with the start of E1L1's action, following the
original's code (chocolate duke3d actors.c / sector.c, GAME.CON):

- **The car-ship (DUKECAR)** flies off at the start: xvel 292 along its
  heading, falling 720 z a tic, a puff of EXPLOSION2 every 4 tics; after
  208 tics (8 s) it blows up (3 explosions, the view shakes).
- **The pistol** (A) fires a bullet along the crosshair: it steps through
  the sectors to the first wall, floor or ceiling, and hits the nearest
  sprite marked as hittable on the way (the canisters, the vent fan).
  Button taps shorter than a frame are caught while the 68000 waits.
- **The gas canisters (SEENINE)**: a hit arms every canister with its
  hitag; each counts its lotag down 3 a tic, flickers through SEENINEDEAD
  and explodes (EXPLOSION2, a 2048 blast that sets off canisters and
  breaks the fan, the view shakes). The tiny hidden ones are timers that
  explode inside the vent. SE 13 sectors with that hitag open.
- **The vent fan (FANSPRITE)** blocks the vent until a bullet or blast
  breaks it (FANSPRITEBROKE). Then Duke can walk into the vent shaft and
  fall; the transporter (SE 7) halfway down puts him on the **street**
  outside the theatre, still falling.
- Explosions: 10 of EXPLOSION2's 20 frames (8 tics each), one shade copy
  each (drawn at level 0, `SP_LH = log2h - 3`); sprite pictures are no
  longer padded to power-of-two widths. The cartridge has ~56 KB left.

Game logic runs in Duke's 26 tics a second (`game_tic`), sprites are kept
in the 68000's RAM and copied to SPRITES before each frame. New data items:
11 D_PICS, 12 D_TELE, 13 D_SE13; sprite records carry picnum, lotag, hitag,
xrepeat and game bits (engine.h SP_PIC .. SP_CST). Duke's position goes to
$17F0E0 (x, y, z, sector) each frame for debugging. Test builds:
`bash build.sh -DSTART_ANG=512 -DSTART_X=-25700 -DSTART_Y=13300` starts
facing the vent fan.

jagemu silicon: first frames byte-identical to ref.c (3 views); strict
clean through the canister chain, the fan, the fall and the street. Roof
12.4 fields a frame (the ship's trail on view), street ~17.6 (~3.4 fps).
Not yet tested on hardware. Not done: damage to Duke, debris, sounds.

## dukeport_move (2026-11-12)

A copy of `../dukeport` (the reference) with one change: the main loop
runs play() over all the fields since the last frame in steps of at most
4 (a frame takes ~12), so Duke walks and turns at full speed; capped at 30
fields after a hitch. Before, the time past 4 fields was dropped and Duke
moved at about a third of his speed.

## Status

- jagemu `--strict`: no silicon faults over 340 fields of walking, turning, firing.
- jagemu `--fidelity silicon`: ~12 fps at the start view.
- **Hardware, first run (2026-11-10):** drew E1L1, then the roof structure
  showed as stacked bands, the picture froze with several pistols, faded to
  black. Fixed since (untested on hardware): every GPU divide is now plain
  integer (DIVCTRL = 0; the 16.16 mode was fed dividends up to 2^29, which
  jagemu computes 48 bits wide), W guards a zero divisor, and T checks each
  visit it reads back from its DRAM queue (a stale window could make W clear
  half of DRAM, the mailboxes at $17F000 included). ref.c follows; the first
  frame is byte-identical to it.
- **Hardware, second run (2026-11-10):** no black screen, but a freeze and
  stale garbage in the background when looking around. Causes, fixed since
  (untested on hardware): the per-visit plane buffers at $130000 ran into the
  map and the mailboxes once a view needed 150+ visits (moved to $020000);
  the sky band over far buildings (Duke's zero-height sky sectors) was never
  drawn, so it kept old frames; the portal walk queued sectors without
  knowing what nearer walls hid, so it looped and ran out of visits. New
  overlay V decides each column's wall exactly (ref.c's sweep of 46,128
  rooftop views: no faults, at most 211 visits, worst gap 600 pixels outside
  the unreachable void sector). GPU frame byte-identical to ref.c; jagemu
  strict + silicon + stale-DRAM clean while turning and walking; ~8-9 fps.
- **2026-11-10, sprites + sprint:** the 45 sprites on and around the rooftop
  (chain-link fences, posts, antenna lights, pickups, the
  car-ship) are drawn by a fifth overlay S; GPU frame byte-identical to
  ref.c with fences in view. Duke always sprints. jagemu silicon: ~6 fps;
  per frame V 1.7, T 0.9, W 5.4, P 2.1, S 1.8 fields at the start view (the
  core stamps each phase into $18BF00). Next: Blitter drawing as Jaguar
  Doom does (../jaguar-doom-master: 160-wide 16-bit CRY, columns and spans
  by the Blitter, lighting by SRCSHADE).
- Simplified: slopes are exact on walls but floors/ceilings use the height
  under the camera; masked walls, sprites, swinging/sliding doors, elevators,
  animated tiles and palette tints (pal) are not drawn yet.

**Console result (2026-12-15): the bisect is settled.** nojs runs fine on the roof (it drops under 3 fps in the
theatre, as before); noslope is broken like jsafe. So jstore's Jerry store guard (`store r15,(r15+JV_GUARD)` after
each of dsp_v.s's DRAM stores) breaks the console, though both emulators were exact with it, and jagrun's exact
mode only matched ref.c with it. Why is not known: the Almanac says a load or store to Jerry's own RAM straight
after the DRAM store protects it. jagrun's model of Jerry's long-store fault does not match this console for this
code. **nojs is the base to build on** (= skycache + the speed test report-only + slopepc2's sloped-floor pieces).
Next for the theatre: the stage timer (# alone) on the console where it crawls: V T W P S and the GPU's idle gap.
