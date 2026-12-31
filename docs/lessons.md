# What *The 3rd Birthday* (T3B) taught us

Paths are in `../3rd birthday/3rd-birthday-mister-port` unless another is named. Numbers are from a real MiSTer unless marked.

## How the port works
ISO -> decrypt -> `prxload.py` (memory image) + `imports.py` + `analyze.py` (functions) -> `codegen.py` (C) -> `optgen_lm.py`
(faster C, same results) -> clang for Cortex-A9, Thumb-2. The runtime is the recomp's (system functions, thread scheduler, PSP
graphics interpreter), patched by `patches/`, plus our `src/`. Game code on core 0, graphics on core 1, drawing by Pinedra.

| Part | For another game |
|---|---|
| `src/gefast.c`, `gethread.c`, `pnd_*`, `snd_out.c`, `input.c`, `misalign.c`, `main.c` | Reusable. `gefast.c` handles the vertex formats T3B uses: survey the new game's first |
| `generator/optgen_lm.py`, `gen_stream.py` | Reusable in principle; tried on one game only |
| `generator/hot.txt` | T3B's busiest functions: make a new list from a profile |
| `generator/eboot.py` | T3B's key tag only |
| `patches/patch_film.py`, `src/h264_ff.c` (`sub_clock`), scene parts of `src/stubs.c`, `src/watch.c` | T3B's addresses: take out or find again |
| `~/t3b-clean/recomp/versions/ULUS10567.toml`, `game_addrs.h`, `twinstick.c`, `cheats.c`, `recomp.c` around line 357 | T3B's addresses |
| `installer/`, `build/` | Reusable; name, disc id, checksums and `expect.txt` are T3B's |

The recomp's `PLAN.md` is a diary of the faults its author met on the way to a playable game. Search it when a picture is black, a
model is missing or the game waits for ever. Causes there: a drive-status callback that never came (films), matrices all
zero (invisible heroine), a picture copied out of video memory (black notice).

## Speed
Unoptimised game code was never the problem in T3B (9.9 ms in mission 1, 27 ms at worst); the graphics interpreter was (189 ms).

| Change | Effect |
|---|---|
| Vertex path rewritten with NEON, meshes cached without duplicate vertices | 189 -> 27 ms, heaviest scene |
| Light and convert only the vertices of visible triangles | Shipped; not measured alone on the MiSTer |
| Graphics on the second core, working from a private copy of the command list | Needed; the game rewrites bones and lights while a frame is drawn |
| Graphics thread at nice -10 | Needed: MiSTer's own program keeps core 1 busy |
| Mipmaps made by us (the game had none) | 56 -> 30 ms in the scene that waited for Pinedra; also less shimmer |
| Second code optimiser (guest registers in C locals) | 32.5 -> 26.8 ms in the scene limited by game code |

- Pinedra only draws: transform, light, skinning are the ARM's job. Its core is 98 % full, so no custom FPGA parts.
- Pixels were rarely the limit: texture fetches were (hence the mipmaps). A smaller picture gained nothing.
- Average and the worst 5 seconds both matter. Time the heaviest scenes, not the first level (up to 3 times heavier).

## Traps that cost a test
- **Rehearse with exactly the commands the user gets.** The picture was white because one hook needed `CSV=1`, which every
  rehearsal had set.
- **qemu doesn't fault on misaligned accesses, the ARM does.** The recomp's generator put a register bit of `sv.q` into the
  address. Fixed in ours; `misalign.c` is the net. Run a checking build after generator changes.
- **qemu says nothing about speed**, and a PC's cache hides ARM gains.
- **The timer must include the wait for Pinedra.** Two runs were misread because it didn't.
- **Films:** never drop pictures behind the game's back: subtitles follow the game's own picture count. The player thread
  needs enough turns; PSP decoding delays come on top of real ones.
- **Stills copied through video memory** (notices, loading and title backgrounds) must be kept on Pinedra's side, or they are black.
- **Layers on one another need the same corners in the same order** (Ys Seven). The core computes depth from a triangle's first corner in rounded steps; the same three corners in another order
  can come out one step deeper, and a piece of ground flashes for one picture. Send every triangle from a fixed corner (`pnd_tri_v`).
- **Changing a default** (intro skip) after its reason is gone gets forgotten: list temporary settings.
- Test parts without a speed limit look "too fast" to the user: say so beforehand.

## Test tools worth having early
Still in `src/stubs.c`: `T3B_PAD` (scripted buttons), `T3B_SHOT`, `T3B_END`, `T3B_CSV` (per-frame times), `T3B_DUMPAT`, `T3B_POKE`.
Deleted with T3B's working folder, to be made again (text in the old chat, see `CLAUDE.local.md`): the x64 headless build and
link scripts, the survey of all scenes, the save decrypter, the scene jump by editing a save, the profiler `prof.py`, the
picture comparison, the misalignment checker.

- Save early how to start in any scene: it made the worst-case test possible.
- Same game state on PC and ARM, frame by frame (draws, triangles), finds errors faster than looking at pictures.
- PPSSPP is the reference for what is right.

## References
- https://github.com/BasedYuki/the-3rd-birthday-recomp (GPL-2.0-or-later; ours is v0.9.32, commit 0a94a3e): translator and runtime
- https://github.com/catallo/pinedra-gpu : core and driver; `sdk/docs` has the guides (driver calls, debugging, shipping)
- https://gitlab.com/DecompRecomp/lumines-recomp : another PSP game on Pinedra, `docs/PSP_ON_PINEDRA.md`
- https://github.com/hrydgard/ppsspp : how the PSP's system functions, graphics and saves behave (GPL-2.0-or-later)
- https://psp-re.github.io/quickstart/ : PSP reverse engineering
- https://github.com/zmbkilla/psprecomp (generic, showed no game on screen yet on 2026-12-29) and
  https://github.com/jessicanataliagta/PSPRecomp (one profile, GTA VCS): other recompilers, both MIT, for a second opinion
- https://forums.ppsspp.org/showthread.php?pid=29714 : Ys Seven speed in PPSSPP, 2013: drops to 20 fps in Altago Plains, fixed later
- Licences: parts come from the recomp, PPSSPP, libkirk and FFmpeg, so the port is GPL-3.0 and its source must be published with it.
