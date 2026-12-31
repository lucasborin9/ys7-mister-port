# Plan and status

**Status (2026-12-31):** first release, 0.5.0. The user looked at all picture fixes on the MiSTer: all right. Open: the slow stretches in the 70-minute session (needs its `.csv`), the story after the first town in tests, macOS and ARM installs.
**Before that (2026-12-30):** Gates 1 to 3 done. Sixth run on the MiSTer, normal speed with sound: **plains 22.0 ms (`original`), 23.4 ms (`full`) a picture**, limit 33, 29.8 and 29.5
pictures a second. The user started a new game and played in the first town: works well, picture looks right. No combat by hand yet, sound, buttons and saving confirmed since.
**Fourth limit (agreed 2026-12-30):** two sessions, then a play test by the user. Played 40 minutes in `full` on 2026-12-30: no crash, nothing blocks, saving, buttons and sound are fine;
dialogue misplaced in `full`, portraits fade in choppily. Both fixed; the user looked at them on the MiSTer the same day: all fine.
**Fifth limit (agreed 2026-12-30):** two sessions for the PC installer (Windows, Linux, macOS), as for T3B. Nothing is published until the user asks. Results: see "The installer" at the end.
Results: `sd-test/results-1` to `-6`.
Stop at the first gate that fails and tell the user.

## Gate 1: the disc (PC only, no game running)
1. ISO: disc id, version, size, SHA-256. The US release should be `ULUS10551` (check).
2. Decrypt `PSP_GAME/SYSDIR/EBOOT.BIN`. Use the recomp's `eboot_decrypt` (many key tags); T3B's own `generator/eboot.py`
   knows only T3B's tag.
3. Is the program relocatable (PRX) or fixed? List every other PRX or overlay on the disc and who loads it.
   **This matters most:** the recomp fakes `sceKernelLoadModule`, it never loads or runs the module's code.
4. Run `imports.py`, `analyze.py`, `codegen.py`: functions found, unknown instructions, VFPU share.
5. List the imported system functions that have no handler in `hle*.c`.

Go on if the program translates and any extra modules are few enough to translate ahead of time as well.

## Gate 2: it runs on the PC (the biggest risk)
Headless x64 build with T3B's runtime and stand-ins, then the first picture, title, New Game, first field and fight.
Compare with PPSSPP at every step. Set a limit with the user before starting; if the title screen isn't reached by then, stop.

**Limit (agreed 2026-12-29):** three working sessions. 1: it builds, boots and reaches its main loop. 2: first picture.
3: title screen with the right picture. Stop after the third if the title isn't there; one more session only if the cause is
known and named. The first field and fight get their own limit after that.

**Second limit (agreed 2026-12-29), PC only:** two sessions. 1: walk around the first playable area, the user's save loads.
2: win a first fight, pictures compared with PPSSPP. If the game isn't playable after the second, stop and look at why.

**First jobs:** the 21 missing system functions (list in Results), mailboxes first; take T3B's addresses out of the runtime.

## Gate 3: speed on the MiSTer
Before sound, films or packaging. Time game code and graphics apart, in Altago Plains (reported as heavy in PPSSPP) and a big
boss fight, from a late save. First find out the game's own rate: at 30 fps a frame has 33.3 ms, at 60 fps 16.7 ms.

**Limits (agreed 2026-12-29):** two sessions and one test by the user. 1: build the MiSTer version, prove on the PC that it runs.
2: the user runs one command that walks to the final boss and measures the fight. The game runs at 30 fps: 33.3 ms a picture.

| Average per picture in the boss fight | Decision |
|---|---|
| Up to 33 ms | Go on; Altago Plains is measured next |
| 33 to 50 ms | Say what optimising would take, the user decides |
| Over 50 ms | Stop, or accept a lower frame rate |

**Second limit (agreed 2026-12-30):** two sessions, mostly PC. 1: find out why the game waits, let the cores overlap where that is safe. 2: a way from
the save to Altago Plains, so that one run measures both places.

| Average per picture, in both places | Decision |
|---|---|
| Up to 30 ms | Go on to sound and controller |
| 30 to 33 ms | Go on, but expect dips; the user decides whether to optimise more first |
| Over 33 ms | Say what is left to try, the user decides |

**Picture modes (asked for 2026-12-30):** `original` (16:9 with bars, default) and `full` (stretched to 4:3), in a text file; no `middle`.

## After that
Picture through Pinedra, sound and controls, films, a long play session, then the PC installer and the release: the order
that worked for T3B.

## Results
### Gate 1, 2026-12-29: passed (PC only; nothing was run as a game)
Repeat with `bash tools/gate1/gate1.sh <ISO> <T3B sources> <empty folder>` (half a minute).

| | |
|---|---|
| Disc | `ULUS10551`, version 1.00, 763,756,544 bytes, firmware 6.20 |
| ISO SHA-256 | `2dfded3cb31dbdcb38182586ba79857a98f074ad379a142a07f8c13e3918b523` |
| Program | relocatable PRX, module name `kernel`, key tag `0xD91613F0` (same as T3B), entry `0x08804108` at base `0x08804000` |
| Decrypted | 3,433,864 bytes, SHA-256 `783972705406c9c9aa17e7cdb470ba9bb1ef08632647aa42b7653e7b20784f76` |
| Extra modules | **none** |
| Functions | 15,658 (T3B about 19,400); 579,410 instructions, about 0.3 % VFPU |
| Not translatable | 5 functions (`vsgn`, `vasin`: check the names); the optimiser refuses 3 more. No call, jump or pointer leads to any of the 8 |
| Compiles | plain C: all files pass the PC compiler's check. Optimised C: all pass clang's check for the ARM, 3 files fully compiled |
| System functions | 206 used, 185 have a handler, 21 missing |

- **Extra modules:** all 5,109 files searched for program headers: only the main program, a small encrypted Sony file
  (`OPNSSMP.BIN`) and the firmware updater. The program doesn't import `sceKernelLoadModule` or `StartModule`; it only asks the
  firmware for its codecs. A module packed inside compressed data would not show up in the search, but could not be started.
- **Two faults in the recomp's `analyze.py`,** invisible in T3B because its section names are stripped: tables in `.rodata.0001` to
  `.data.0001` were skipped (295 functions missed), and import stubs were left out (every system call would have ended the
  program). Fixed by `tools/gate1/recomp.patch`. Afterwards every pointer to code in the relocation table leads to a known function, apart from 5 that look like false matches (middle of a function).
- **The optimiser** ran to the end only as a probe that emptied the 3 refused functions. A real build must leave out those 3 as
  well: `f_08a1d80c`, `f_08a1da38`, `f_08a1db2c`. `functions-ok.toml` leaves out only the first 5.
- **Frame rate:** the frame code computes 30 / fps, limited to 2. So probably 30 fps with a variable time step (Gate 2: confirmed on the title, one picture every 2 vblanks).

**Missing system functions**

| Group | Functions |
|---|---|
| Mailboxes (43 places send): needed | `sceKernelCreateMbx`, `SendMbx`, `ReceiveMbx`, `PollMbx`, `DeleteMbx` |
| Mutexes: needed | `sceKernelCreateMutex`, `LockMutex`, `UnlockMutex`, `DeleteMutex` |
| Every frame or at start: needed, small | `sceDisplayWaitVblankStartMulti`, `sceCtrlPeekBufferPositive`, `sceKernelCpuResumeIntrWithSync`, `sceKernelChangeCurrentThreadAttr`, `sceKernelSetCompiledSdkVersion600_602`, `scePowerSetClockFrequency350` |
| Files | `sceIoWriteAsync`, `sceIoSync`, `sceIoIoctlAsync` |
| Films | `sceMpegAvcDecodeDetail` |
| No direct caller found | `sceKernelGetGPI`, `scePowerSetCpuClockFrequency` |

**Have a handler, but T3B never used them, so untested:** `sceAtracGetBufferInfoForResetting`, `sceAtracResetPlayPosition`,
`sceDisplayGetVcount`, `sceUmdWaitDriveStat`, `sceMpegQueryStreamSize`, `sceMpegAvcDecodeStop`, `sceRtcGetCurrentClockLocalTime`,
`sceKernelTotalFreeMemSize`, `sceKernelPollEventFlag`, `sceKernelPollSema`, `sceKernelTerminateDeleteThread`, `sceKernelSetGPO`.
**Answer "fine" and do nothing:** among others `sceKernelFreePartitionMemory` (memory is never given back), `sceGeBreak`,
`sceGeContinue`. First suspects if the game runs out of memory or the picture stops.

**Decided:** both Gate 1 conditions are met: go on to Gate 2. The user has put a save in `saves/`.

### Gate 2, session 1, 2026-12-29: title screen and opening scene (PC only, no window, software renderer)
Build with `tools/build_x64.sh`, run with `tools/debug/run.sh` (its header lists the switches).

| | |
|---|---|
| Boots, main loop, 5 threads | yes |
| Logo film (H.264, T3B's decoder) | all 330 pictures |
| Title and difficulty menus | drawn; compared with PPSSPP in the next session |
| Music | the title track is accepted and decoded; **nobody has listened to it** |
| New Game, Normal | opening scene in the game's 3D: sea, ship, captions, Adol on deck. Watched up to vblank 2,400 (40 s of game time), no crash |
| Pictures | 1 per 2 vblanks on the title and in the opening scene: 30 fps |

**Seven faults found and fixed,** none visible in T3B. All must also go into the MiSTer build:

| Where | Fault | What it did |
|---|---|---|
| `codegen.py` | `lv.q`/`sv.q` took two flag bits as part of the address (T3B fixed only the optimiser) | matrices garbage, no 3D |
| `sceIoLseekAsync` | read its 64-bit offset from the wrong registers | files of size 0 |
| Vblank handlers | wrong argument order, only one handler kept | stopped after 3 pictures |
| `sce_lbn` file names | hex sector numbers read as octal | wrong data for sounds and maps |
| `sceMpegAvcDecodeMode` | ignored: films always 32 bit | overwrote the memory behind the film buffer |
| `sceKernelStartThread` | arguments not copied to the new thread's stack | sound effect thread deaf, New Game hung |
| 21 missing functions | written in `src/hle_ys7.inc` | |

**Open:**
- The logo film takes about 15 s instead of 11 (one picture per 4 vblanks there). Cause not looked for.
- This build is unoptimised and draws in software: it says nothing about the speed on the MiSTer.

### Second limit, session 1, 2026-12-29: the late save, walking and the final boss (PC only)
The user's save (36:56, level 67, "Well of Souls: Bottom", just before the final boss) loads. The PSP encrypts saves;
`src/savecrypt.c` decrypts them with the game's own key and checks the checksum. Saving has not been tried.

**Reference:** PPSSPP in `ppsspp/` (git-ignored), driven by `tools/debug/ppsspp.ps1`. Compare with `SoftwareRenderer = True` in its
ini: that mode is as exact as the PSP. The graphics-card mode draws glows too bright (more bits per colour, and the game feeds
the glow back every frame); that is not a fault of ours.

| Compared with PPSSPP | Result |
|---|---|
| Title, pixel by pixel, still pixels only | 68 % identical, 31 % one step of 32 off, 1.4 % more, along fine edges (cause not proven, probably texture smoothing) |
| Save area, by eye | same, including the crystal's glow; the pulsing floor light swings through the same range |
| Way to the boss's door, door scene, by eye | same |

| Final boss fight, by eye | same attacks, orbs, projectiles, sword trails. A cursed character is green as it should be, but somewhat darker (typical green 88, PPSSPP about 115): **open** |

| Fight | Result |
|---|---|
| First form (47,955 HP), X only | plays; down to 35,884 HP, the lead changes when Adol falls. Not won: seven blind button scripts all fail to beat it on Nightmare |
| With the HP set to 1 (`YS7_POKE`) | defeated, scene, second form (96,140 HP) starts and plays |
| Longest runs | six of 60,000 vblanks (almost 17 minutes of game time each), no crash or hang; item menu and pause work |

**Eighth fault, in the drawing:** the game draws everything with "separate specular" (highlight added after the texture), the runtime ignored
it: cursed characters nearly black, effects without their coloured glow. Fixed in `ge.c` through `patches/patch_rt.py`.
**The MiSTer needs its own answer:** T3B's `gefast.c` also works with one colour per vertex, so Gate 3 must first find out how to add the second
one (another pass costs time) or leave it out where it is black, which is most draws.

**Test route for the final boss:** `YS7_FAST=12 LIMIT=420 tools/debug/run.sh 36000 300 tools/debug/boss.pad`. `YS7_FAST` draws only just
before each saved picture, about 7 times faster; checked against a full run: only glow pixels differ.

### Gate 3, session 1, 2026-12-29: the MiSTer version, checked on the PC only
Build: `tools/build_fast.sh arm` (`x64` = the same code for the PC). Game code on core 0, graphics thread on core 1, Pinedra draws.

| Check | Result |
|---|---|
| Load, walk, door, scene, fight | same HP and positions as the plain build; PC version of the build ran to vblank 58,000, no crash |
| Fast drawing code against the old, way to the boss and fight | 21.9 million triangles match, 7 and 8 only in one; colours equal |
| Same on ARM code (qemu), start of the game | 281,120 triangles match, none differ |
| Pictures through a model of the graphics chip, 4 scenes | same as the software picture by eye |
| Launcher, with a stand-in for MiSTer's main program | finishes, fails and stops at its time limit cleanly; returns to the menu each time |
| The whole test as packed, emulated ARM | ran to the end (vblank 24,600), no crash; only the report after an early stop was added afterwards and rehearsed in two short runs |

Times under qemu or on the PC say nothing about the MiSTer. Not provable here: the real chip, its speed, `/dev/mem`, thread priority.

**How the second colour works:** the vertex colour carries both, the texture stage subtracts the part that must not be textured. No second pass.
**Known differences:** highlights on cursed characters slightly dark. Sound is mixed but not played in the test (its output will cost a little
more), and the controller is not connected yet.

**The test:** `measure.sh` runs without waiting for the clock, so a picture's time is its full cost. It measures vblanks 20,600 to 24,600 of the
fight, about 2,000 pictures; `times.csv` has every picture since the start. Results in `ys7-test/results`.

### Gate 3, first run on the MiSTer, 2026-12-29/30
| Boss fight, 1,999 pictures | |
|---|---|
| Average per picture | **31.2 ms** (limit 33.3): passed, with little to spare |
| Pictures over 33.4 ms | 16 %; slowest 99.6 ms |
| Graphics thread | 14.5 ms; the game waits 14.3 ms for it |
| Whole route | 12,227 pictures, no crash |

**The user saw** messy, warping textures, some on top of each other, and much flicker. My PC check before the run had looked at only 4 pictures. Comparing
moments along the whole route showed four faults, all ours:

| Fault | Seen as | Fix |
|---|---|---|
| The glow was drawn without the scene's depth (known, and wrongly called minor) | glowing things behind walls smeared over the picture | the scene's depth is drawn again into the glow's target (`pnd_zreplay`; `YS7_GLOWZ=0` turns it off) |
| The highlight fields of flat 2D vertices were never set | parts of the display with random colour and opacity, flickering | `gefast_legacy_out` uses them only where they are set |
| Kept pictures (crossfades) were not handled | black or stale pictures at scene changes | the copy in the game's memory is a stamp that is recognised wherever the game moves it |
| The game clears that buffer again at once, before the second core has drawn from it | crossfades would flicker | the game waits at the end of a list that uses one |

**Checked on the PC only:** 20 moments of the route and one crossfade against the software picture, all alike apart from the PSP's coarser colours;
textures, vertices and palettes unchanged between hand-over and drawing with the second core as late as possible (647,000 texture uses, 0 changed).
**Expected cost:** the depth pass roughly doubles the triangles where something glows. **The glow** may still be brighter than on the PSP, whose 5-bit colours lose some
of it in every picture; a single captured picture cannot show that.
**Check method for later:** compare many moments (`tools/debug/pnd_render.py`; `PRE=` draws earlier pictures first), not a few, and with the second core on.

### Gate 3, second run on the MiSTer, 2026-12-30 (stopped by the user before the fight; no crash)
Pictures took 0 to 9 ms longer than in the first run on the same stretch, because the chip had become the brake: it needed up to 31 ms a picture (first run: 8)
where much glows. The user's videos showed pieces of the arena's floor flickering in bright colours.

| Fault | Cause | Fix |
|---|---|---|
| Flickering pieces of floor | The game lays the glowing runes and their mask exactly on the floor and tests depth for equal. Our two ways to compute corners rounded differently, so a layer now and then fell behind the one below. The PSP's depth is 256 times coarser and hides that | one way for all corners (`pos_mesh`); cut triangles always the same way (`all_clip`), whichever corner comes first |
| Chip too slow | the glow's depth pass redrew the whole scene; the chip's early depth rejection was never switched on (T3B neither: a line was missing); the game's clears were drawn as triangles | depth only in the glow's box; depth stored turned round (`PND_ZREV`); clears as the chip's own |

Hardware simulation (Pinedra's source for core 1.6.3 in Verilator, slow memory assumed; good for comparing, not for real times), ms of chip time a picture:

| Moment | First run's way (no depth) | Second run | Now |
|---|---|---|---|
| 4,800 way to the boss | 30.3 | 41.1 | 28.9 |
| 7,780 scene | 29.0 | 41.1 | 25.2 |
| 21,000 fight | 31.9 | 44.0 | 29.0 |
| 23,000 fight | 29.8 | 41.7 | 26.8 |

**Checked on the PC only:** the picture is the same before and after the speed-up (1 pixel of 1.2 million differs); layered triangles identical at 31 moments, and at 4 with
the MiSTer's own program; the packed test ran to the end on the emulated ARM; 21.9 million triangles match the old code (3 and 3 only in one).
**Why the PC check had missed it:** the moments compared were not the bad ones. `tools/debug/pnd_layers.py` finds this fault in numbers; `pnd_rtl.sh` draws and times
captured frames with the real chip's logic. Open: the picture is a little brighter than the software picture (about 10 of 255 on average), probably the glow.

### Gate 3, third run on the MiSTer, 2026-12-30 (complete, no crash; the user: textures fixed)
| Boss fight | First run | Third run |
|---|---|---|
| Average per picture | 31.2 ms | **32.1 ms** (limit 33) |
| Pictures over 33.4 ms | 16 % | 25 % |
| Half / 90 % / 99 % of the pictures within | | 31.3 / 36.4 / 51.2 ms |
| Slowest | 99.6 ms | 74.3 ms |
| Graphics thread / game waits for it | 14.5 / 14.3 ms | 15.6 / 15.1 ms |
| Graphics thread waits for the chip | about 0.5 ms | 0.0 ms |

The chip is no longer the brake. The two cores work almost one after the other: of the graphics thread's 15.6 ms the game waits 15.1. If part of that can overlap,
a picture gets shorter; how much is not known yet (find out what the game waits for: `ge_thread`, the end of a list, a sync call).
The corner fix and the glow's box probably cost the graphics thread the extra millisecond.

### Gate 3, second limit, 2026-12-30: overlap, Altago Plains, picture modes (PC only)
**Why the game waited.** A picture is three display lists (a tiny one, the scene, a small one). Our runtime waited for the drawing at the start of every list, so
the scene was drawn while the game stood still. The game queues all three, computes the next picture meanwhile and then asks for the drawing's end itself
(`sceGeDrawSync`, `sceGeListSync`; ours returned at once). Now only a picture's first list waits, and the two sync calls really wait, as on the PSP
(`ge_thread_list`, `ge_thread_sync` in `src/gethread.c`). `YS7_OVERLAP=0` is the old way, `YS7_OVLOG=<vblank>` logs the order.

On the PC about half of the game's own time now runs beside the drawing. What that saves on the MiSTer is not known yet.

**Tried and dropped:** not copying the vertices (up to 380 KB a picture in the plains). In Altago Plains 128 to 160 vertices changed before they were drawn (`YS7_COPY=0`).

**Altago Plains.** The save point before the last boss offers no warp. A test switch changes the map and the place while the save is loaded, no file is
touched: `YS7_SAVEMAP=mp_0010:0,0,30` (the save holds the map's name, three positions and a checksum: sum of all words, sum of their inverses).
Plains East `mp_0010`, `mp_0011`; Southeast `mp_0020`; Gorge Way `mp_0035`; Shannoa Forest West `mp_2100`. `tools/debug/altago.pad` wanders and fights.

| PC, ms a picture | Average |
|---|---|
| Plains East `mp_0010` (used in the test) | 2.3 |
| Plains East `mp_0011` | 2.2 |
| Plains Southeast `mp_0020` | 1.7 |
| Boss fight | 1.6 |

So the plains are about 40 % heavier than the fight for the ARM. The chip is not the problem there: 22 to 25 ms in the simulation.

**Checks:** output of one core and of two (as late as allowed) identical at 15 moments of the boss route and 12 in the plains; nothing changed after hand-over;
triangles against the old code: boss route 21.9 million match, 3 on each side do not, plains 3.9 million match, 1 does not; layers identical at 21 moments;
three plains pictures of the simulated chip look like the software ones by eye.

**Rehearsal** of the packed test (both places, qemu with a stand-in for MiSTer's main program): ran to the end, no crash. The emulator's times say nothing
about the MiSTer, but the plains were again about 40 % heavier than the fight (34.9 against 24.5 ms), so expect the plains to be the harder limit.

### Gate 3, fourth run on the MiSTer, 2026-12-30 (both places complete, no crash; the user: picture seemed ok)
| | Altago Plains | Boss fight | Boss, third run |
|---|---|---|---|
| Average per picture | 30.8 ms | 25.9 ms | 32.1 ms |
| Over 33.4 ms | 9% | 4% | 25% |
| Slowest | 54.0 ms | 83.4 ms | 74.3 ms |
| Game waits for the graphics core of the ARM | 14.8 ms | 7.0 ms | 15.1 ms |

- The overlap saved 6.2 ms in the fight. The plains are even along the route (30.3 to 31.9 ms per stretch of 400 vblanks). The Pinedra core is not the limit.
- Still without sound output and controller. The files `log`, `prof`, `times.csv` in `results-4` are leftovers of the third run.

### Trial: taller 3D view for 4:3, 2026-12-30 (PC only, software renderer)
- `tools/debug/patch_tall.py` (not in the build): every perspective projection's y row x 0.75556 (= (4/3) / (480/272)). Stretched to 4:3 the 3D has its right
  shape and shows a third more in height. The game always sets up 480:272 cameras, so one place covers them all.
- Same moments with and without it, 9 pairs (`sd-test/tall-view`): plains, cave, boss-route scenes. No holes or missing scenery seen; dialogue scenes fine.
- Open: 2D (display, portraits, text) is still stretched; party health bars are placed by the game itself, so they sit slightly off; the game may leave out
  objects just outside its own view (none seen); films and full-screen effects stay stretched.
- Cost on the PC: 13 to 24% more triangles drawn, 2 to 3% more vertices computed. Not measured on the MiSTer.

### Third limit, session 1, 2026-12-30: sound, controller, normal speed, expanded picture (PC only)
Agreed with the user: two sessions, then one test. Average in the plains with sound (work per picture): up to 33 ms go on to a version playable from the start; over 33 ms
optimise first. If only `full` is over, the user decides whether its dips are worth it.

- **Sound** (`src/snd_out.c`, stand-in device): title music and plains at normal speed without a gap; the logo film takes 11.0 s at normal speed. Nobody has listened yet.
- **Controller** (`src/input.c`, `pnd_pad.c`, from T3B): settings in `options.txt`. Stick and d-pad both walk, so the right stick is off by default.
- **Saving**: list of 48 slots, asks before overwriting, keeps a backup of the old save, the new save loads. `play.sh` works on `play-saves`, a copy.
- **Slow scenes**: the runtime dropped vblanks it missed, which gave slow motion. Now small delays carry over and whole missed ones are delivered: 59.9 ticks a second at any
  load; the game takes its step from the tick count. A picture still appears on a full tick, so one over 33.4 ms stays three ticks (50 ms).
- **Sound in slow scenes**: the game's wait for the drawing now lets its sound thread run (`drain_yielding`): 0 late buffers at 28, 36 and 44 ms a picture, before 2, 14 and 38.
- **Expanded `full`** (`src/tall.c`, `patches/patch_tall.py`): the game's perspective builder `f_08928210` gets its vertical scale x 0.75556 for 480:272 cameras (not square
  ones, not the title's 0.1 degree camera). Its one world-to-screen function `f_08927184`/`f_08927384` follows, so health bars and damage numbers sit right; camera and lock-on
  get the PSP's coordinates back. `original` unchanged (183 pictures). Cost: 3 to 23% more triangles, 1 to 3% more vertices. In the boss fight the course can differ from
  `original`, because the game draws random numbers for damage numbers on screen only. Open: 2D and films still stretched; a small sky gap in the opening's ship scene; the
  boss arena's rim is visible. Other maps, shops and other bosses not looked at.
- **Final checks**: boss route 21,939,694 triangles match, 3/3 only in one; `full` in the plains 3,390,640 match, 1/0; one and two cores identical at 4 moments in `full`; nothing changed
  after hand-over; simulated chip 24 to 26 ms in `full`. Rehearsal of both measurements and `play.sh` on the emulated processor: finished, no crash.
- The speed test starts its clock when the save is loaded (`YS7_PADLOAD`): at normal speed the old fixed button times missed the menu.

### Fifth run on the MiSTer, 2026-12-30 (no crash; the user: `full` looks good, text and portraits stretched; new game: black screen after skipping the film)
| Plains, normal speed with sound | `original` | `full` |
|---|---|---|
| Work a picture on average | 34.3 ms | 34.6 ms |
| Over 33.4 ms | 45% | 52% |
| Pictures a second | 25.8 | 25.4 |
| Longer than 50 ms | 228 of 1720 | 218 of 1695 |
| Game waited for the drawing | 14.3 ms | 15.3 ms |

Sound: 3 and 2 late buffers, the device never empty. `play.txt` and `play.csv` were not copied.

### Third limit, session 2, 2026-12-30: black screen and one picture ahead (PC only)
- **Black screen**: the game's main thread waited for the film's thread, which ended by returning from its function; the runtime never woke the waiter (`patch_rt.py`). Film skipped or
  watched to the end, the game now goes on to the harbour of Altago and can be walked; also checked on the emulated processor. The opening film has sound, 30 pictures a second.
- **One picture ahead** (`src/gethread.c`, `YS7_AHEAD=0` turns it off): commands and vertices are copied into one of two buffers, `sceGeDrawSync` answers at once, and the game waits only for
  the picture before the last one. With a made-up load of 14 ms game and 18 ms drawing: 20 -> 29 to 30 pictures a second; same for 14/22 and 16/28. Price: a picture appears up to one picture (33 ms) later.
- **Where it may not**: films, textures in their first 8 pictures, textures that keep changing (dialogue letters). Found with `tools/debug/texsum.sh`, a checksum of all textures in every picture.
  Without these rules every second film picture was wrong. What still differs there is not visible (see the script).
- `SPEED` now gives the busier core, with both cores' own times. Before it was the game's core with its waiting, so old and new numbers compare as "time a picture needs".
- **Checks**: boss route 21,939,694 triangles match, 3/3 only in one; layers 0 wrong at 21 moments; 41 moments one core against as late as allowed: 33 identical, 8 with textures at other
  addresses but the same picture; `full` 3,390,640 match, 1/0, simulated chip 24.0 and 25.9 ms. Rehearsal of `measure.sh`, `play.sh` and a new game with the film skipped on the emulated processor: finished, no crash.

### Sixth run on the MiSTer, 2026-12-30 (complete, no crash; the user: works well, picture looks right)
| Plains, normal speed with sound | `original` | `full` | fifth run (`original`) |
|---|---|---|---|
| Work a picture (busier core) | 22.0 ms | 23.4 ms | 34.3 ms |
| Over 33.4 ms | 6% | 8% | 45% |
| Pictures a second | 29.8 | 29.5 | 25.8 |
| Longer than 50 ms | 8 of 1990 | 22 of 1969 | 228 of 1720 |
| Game waited for the drawing | 0.5 ms | 0.6 ms | 14.3 ms |

- Sound: 2 and 4 late buffers, the device never empty.
- Played by hand (`play.csv`, the last start only, 3.6 minutes): 6425 pictures, 11.8 ms on average, 59 longer than 50 ms, the longest 1.03 s. No crash.
- The user could not leave town yet (the story asks for something first), so fighting by hand is untested. The `boss.*`, `log`, `prof`, `times.csv` files in `results-6` are old.

### Fourth limit, 2026-12-30: flat parts of `full`, longer play (PC only)
- **`full`** (`src/tall.c`, `patches/patch_ge_flat.py`): text, portraits, status, small map, menus and shops keep their shape; title, menus and films are 16:9 with bars. `YS7_FLATLOG` lists the draws.
- **Big map** (both modes): the world behind it was missing. The game copies the unfinished screen into RAM, clears the screen and draws the copy; now done in the core's memory (`pnd_screen_moved`).
- **Random play** (`tools/debug/monkey.py`, `sweep.sh`, `entries.py`): the late save started in each of the 158 maps, buttons at random. Five full rounds and one of 153 maps, 1 to 2.5 minutes of game
  each, no crash or hang; 16 new games of 12 to 17 minutes in the first town, **one crash**, fixed; ten of them ran after the fix.
- **The crash** (`patches/patch_null.py`): talking to somebody who stops being the target in the same moment makes the game read through an empty pointer (0x08978538). Probably the game's own fault. Now nobody turns.
- **Shops** open, buying works. **Saving** and overwriting work in both modes. `play.sh` keeps a log per session in `play-logs` (last 30).
- **Checks**: as in the last round (21,939,694 triangles match, 3/3; `full` 3,390,641, 1/0; 21 moments of layers, 41 moments; chip 23.9 and 25.7 ms; timing under load; rehearsal on the emulated processor).
- **Not covered**: the story after the first town and the bosses before the last one (the late save has them beaten). Open: small sky gap in the ship scene, arena rim in `full`, picture slightly brighter.

### Play test in `full`, 2026-12-30 (`sd-test/play-logs`), and the fixes (PC only)
- 71,834 pictures in 40 minutes, 99% on time (two vblanks), 11.5 ms of work on average, no crash. The late ones are mostly loading.
- **Dialogue** in `full`: the box ends at row 268 in a town, at 256 in cutscenes; without the small map the status rule caught the text. New rule in `src/tall.c`: the dialogue's frame decides for all inside it.
  `YS7_FLATLOG` now reports whatever does not move with its window (SPLIT): none in all 158 maps and in 14,000 dialogue pictures indoors.
- **Portraits**: new textures made the game wait for the drawing in their first 8 pictures, just the length of the fade. Small new, changing or game-painted textures are now copied for the picture
  (`shadow` in `src/gethread.c`, `YS7_SHADOW=0`: not): 79 instead of 760 pictures waited for in the opening, 17 KB a picture. `texsum.sh`: fewer differences than before. That this was the stutter seen is deduced, not measured.
- **By the user's choice**: title and menus fill the screen (stretched), films and cutscenes keep their bars.

### The installer, fifth limit, session 1, 2026-12-30 (PC only)
`installer/`, `build/`, `generator/eboot.py`, `README.md`, `LICENSE` after T3B's. Package: `dist/ys7-pc-0.5.0.zip` (git-ignored, 10.1 MB, 150 files). On the card: `ys7-native` and `Scripts/ys7_setup.sh`,
then "Other > Ys Seven" in MiSTer's menu. `generator/mark.py` replaces `marktrap.py` for players. `tools/build_fast.sh` has `ONLY_RUNTIME=1` for the package.
- Built from freshly fetched sources; a second build of the package gave the same runtime.
- **The C made from the ISO is byte for byte the tested build's** (90 files). The compiled program is not (Zig's clang instead of Debian's), so it was compared: same data for the chip at 15 moments
  of three routes (`tools/checks/same_program.sh`).
- **Setup** on a mock card with another port's lines: cut-short ISO, damaged program, twice, `--off` (`build/cardtest.sh`). **Start from the menu** through the SDK's real launcher on the emulated processor,
  another core loaded, clean end (`tools/checks/rehearsal_installed.sh`).
- Nothing of the game in the package (623 pieces of the program searched for, no hit).
- Linux (WSL): 5 minutes with 16 threads. macOS and ARM PCs: never tried.
- `tools/checks/`: the check scripts that were only in the session's scratchpad.
- **Windows 11**: installed from a folder with a space in its name; all 26 files for the card are the same as from Linux. That result is in `sd-test/install` (git-ignored) for the first install on the MiSTer.
- **Next**: the user installs it on the MiSTer and starts it from the menu. Starts and plays: ready for a first release (0.5.0), when the user asks. Otherwise fix it in the second session.

### After the install on the MiSTer, 2026-12-30
The user installed it, started it from the menu, played and saved: all as expected. Two faults reported:
- **Logos before the title were black** (about 11 seconds, since the first version that ran on the MiSTer). `g_gefast` was only set at the first draw with triangles; until then `perf.c`'s hooks dropped ge.c's
  rectangles, and the logo film is nothing else. Now `gefast_init()` at the start. Seen in the user's logs too (`bytes` 8 in every picture before the title). Rendered as the chip draws it, both modes: right.
  The checks missed it because the pictures of the start came from the software drawing: `tools/checks/sent.sh` now looks for pictures that are drawn but not sent.
- **First boss's entrance**: dark picture, static in the lower half (the user's photos; their save right before it is `saves/ULUS105510003`). The game blurs by drawing a copy of the screen over the NEXT picture.
  The copy is made in the core's memory, but was forgotten at the end of each picture; then old RAM was drawn instead. Now it stays good until the next copy, with a stamp in RAM (`pnd_screen_moved`,
  `pnd_scr_is` in `src/pnd_out.h`; `screen copy lost` in a log would mean the fault is back). Reproduced from the save, right in both modes afterwards. Route: `tools/debug/firstboss.pad`, with `MS=` a copy of that save
  and `YS7_PADLOAD=1`; the blur runs from vblank 8211 to 8850.
- **Checks with both fixes**: route 21,939,694 triangles match, 3/3, 21 moments of layers; `full` 3,390,640, chip 23.9 and 25.5 ms; 30 pictures a second under load; every picture sent; the ARM program on the emulated
  processor through the boss's entrance, both modes. Not measured: the time of the blur on the MiSTer.
- `kept picture lost` in the new-game route is a false alarm: dark textures that look like the stamp. They are drawn normally.
- New package `dist/ys7-pc-0.5.0.zip` with both fixes: Linux and Windows installs give the same 26 files, the program matches the tested build at 15 moments. On the card only `ys7` and `data/program.sha256` change.
  **Next:** the user looks at the logos and the first boss's entrance on the MiSTer. Right: ready for the first release, when the user asks.

### Dark pieces of ground flashing, and the Extra Skill, 2026-12-31 (PC only)
- **The user's video** (`texture-artifacts.mp4`, the field before the first town, at the bent wall): dark wedges of ground for single pictures. Reproduced from a copy of the third save (`tools/debug/savemap.py`,
  `fieldwall.pad`): 16 of 166 pictures, up to 9,600 pixels. The ground is drawn in layers with the same corners listed in another order; the core computes depth from the first corner in rounded steps, so the upper
  layer sometimes came out one step deeper. The "turned" triangles written off as harmless before were this fault. Two changes in `src/pnd_out.h`: a triangle always goes out from its highest corner (`pnd_tri_v`; not with flat shading,
  where the last corner gives the color), and layers that test depth without writing it lie 32 of the core's steps (1/8 of a PSP step) nearer (`pnd_state`; found in map 3133).
- **New checks**: `tools/checks/field.sh` (that wall) and `areas.sh` (all 158 maps, 1,896 pictures, 1 minute): no layer behind the one below it any more. `tri.py` now counts "turned" as a fault.
- **Extra Skill** (hold L, press R; `extraskill.pad`, late save in map 0010): same screen copy over the next picture as at the first boss. The user saw it broken in a session that began at 22:37 on 2026-12-30, before the
  version with that fix existed (23:04). In the new program the copy comes from the core's memory in every recorded picture.
- That session (log 005): 70 minutes, 120,993 pictures, no crash, sound 17 late buffers. Slow for a few seconds at vblanks 9,600 to 10,500, 197,400 to 198,600 and 219,300 to 219,900 (down to 16 pictures a second); cause not looked at, needs its `.csv`.
- **All drawing checks** as before: route 21,939,694 triangles match, 3/3; `full` 3,390,640; chip 23.9 and 25.5 ms; 30 pictures a second under load; every picture sent.
- **The MiSTer's own program on the emulated processor** (`tools/checks/field_arm.sh`): the wall (51 pictures) and the Extra Skill (31), `full`: no layer behind the one below it, no faults.
- **Package** `dist/ys7-pc-0.5.0.zip` rebuilt with this. Windows and Linux installs give the same files. Linux result: same as the tested build at 15 moments, and the rehearsal from the menu ends cleanly. That result is in `sd-test/install`; on the card only `ys7`
  and `data/program.sha256` change.
- **Done 2026-12-31, all right; released as 0.5.0:** the user looks at the logos, the wall in the field, the first boss's entrance and an Extra Skill on the MiSTer. Right: ready for the first release, when the user asks.
