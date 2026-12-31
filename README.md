# Ys Seven for MiSTer

A port of *Ys Seven* (PSP, USA) to the MiSTer DE10-Nano.

The game's program is translated into code for the MiSTer's ARM processor, and the
[Pinedra GPU](https://github.com/catallo/pinedra-gpu) core draws the picture. Sound, films, saves and controller work.
**It runs at 30 fps, which is the game's native speed:** it draws 30 pictures a second on the PSP too, so this isn't a
limit of the port. On a CRT it can fill the whole 4:3 screen without stretching the 3D world: see [Picture on a 4:3 CRT](#picture-on-a-43-crt).

You need your own, unchanged ISO of the US version (`ULUS10551`, 763,756,544 bytes). **No game data and no game code is
included.** The program made from your ISO contains the game's code: keep it to yourself.

**Status (0.5.0):** playable. The start of the game was played on a MiSTer for 40 minutes without a crash, and on a PC every one of
the game's 158 areas starts and the last boss can be fought. Nobody has played it from start to finish yet, so this isn't called 1.0.
Please report what you find: where you were in the game, and the log (see Settings).

## Installing

> **The game has to be compiled on a PC first.** This is too heavy for the MiSTer. You do it only once, and the installer does
> all of it for you.

You need a PC with **Windows 10/11, Linux or macOS**, an internet connection and 2.5 GB of free space. It makes the
game's program from your ISO, and you copy the result to the MiSTer's SD card.

1. Download `ys7-pc-<version>.zip` from the [releases page](../../releases) and unzip it anywhere.
2. Put your ISO into the `ys7-pc` folder, under any name.
3. Start the installer:
   - **Windows:** double-click `install_windows.bat`. If Windows warns about an unknown app, choose *More info*, then
     *Run anyway*.
   - **Linux:** open a terminal in the folder and run `sh install_linux.sh`.
   - **macOS:** open *Terminal*, type `sh` and a space, drag `install_mac.command` into the window and press Return.
     (macOS may refuse a double-click, because the file isn't signed.)
4. Wait until it says **Finished**. If it stops, start it again: it goes on where it ended.
5. Open the new folder `COPY TO SD CARD` and copy the two folders in it, `ys7-native` and `Scripts`, to the top of the
   MiSTer's SD card. Let `Scripts` merge with the one on the card. Your ISO is already inside. Over the network instead:
   `scp -r ys7-native Scripts root@<mister-ip>:/media/fat/`
6. In MiSTer's menu, open **Scripts** and run **ys7_setup**. It takes a moment.
7. Start **Other > Ys Seven**.

The installer downloads Python (python-build-standalone) and a compiler (Zig), checks both, and keeps them in its own `tools`
folder. It installs nothing on your system, and your ISO is not sent anywhere. Once the game runs you can delete the whole
`ys7-pc` folder (keep a copy of your ISO).

*Tested on Windows 11 and Linux with 64-bit Intel/AMD processors. The macOS and ARM versions haven't been tried on a real
machine yet: reports are welcome.*

### How long it takes, and why

**About 5 to 10 minutes on a fast PC** (measured with 16 threads), perhaps 20 on an older one, plus the time to copy 0.8 GB to the SD card.

The PSP has a different kind of processor than the MiSTer, so all of the game's roughly 15,700 functions have to be
translated and then compiled. This happens once: afterwards the game starts normally. The finished program is compared with
the tested one, so an installation that says *Finished* is right.

### Good to know

- **Keep the ISO on the card:** the game reads it while you play.
- **To quit,** load another core from MiSTer's menu.
- **Running the setup again** does no harm. `bash /media/fat/Scripts/ys7_setup.sh --off` (over ssh) takes the game
  out of the menu and its launcher out of the boot. The game's folder and your saves stay.
- **Your saves** are in `ys7-native/play-saves`. A save from a PSP works too: copy its folder (`ULUS10551…`) into
  `ys7-native/play-saves/PSP/SAVEDATA`.
- **Updating from an older version:** run the new installer on the PC and copy the two folders to the card again, over the old ones.
  Your saves and settings stay.

### If something goes wrong

| Message | What to do |
| --- | --- |
| No .iso file found | Put the ISO into the folder named in the message |
| Not the US version / not an unchanged copy | Only an unmodified ISO of the US version works, not a patched or compressed one (CSO) |
| The download did not work | Check the internet connection and start the installer again |
| The program is missing or did not arrive (setup on the MiSTer) | Copy `ys7-native` to the card again |
| Your ISO was not copied completely (setup on the MiSTer) | Copy the ISO into `ys7-native` again |

The installer's log is `install-log.txt` in its folder.

## Controls

| MiSTer controller | PSP |
| --- | --- |
| A (right), B (bottom), X (top), Y (left) | circle, cross, triangle, square |
| L, R (also L2, R2), Start, Select | the same |
| Left stick or d-pad | walk |

## Settings

`ys7-native/options.txt` is made at the first start. It holds the shape of the picture (next section), the buttons, the sticks and the
keyboard. One button can press several, which is handy for the shoulder skills: `l2 = r+cross`. Changes count from the next start of the game.

Each session writes a small log, `ys7-native/play-logs/NNN.txt`; the last 10 are kept. Please add it to a problem report.

## Picture on a 4:3 CRT

The PSP has a wide screen, 480 x 272 (about 16:9). A CRT is 4:3, so the picture can't fill it without a change. Choose how in
`ys7-native/options.txt`:

| `picture =` | On a 4:3 screen |
| --- | --- |
| `original` (default) | The whole PSP picture in its own shape, with black bars above and below |
| `full` | Fills the screen. You see more of the 3D world instead of a stretched one |

**How `full` works.** Simply pulling the picture to 4:3 would make everything a third too tall. Instead, the game's own camera is
opened up: it shows as much to the left and right as on the PSP, and about a third more above and below.

| In `full` | |
| --- | --- |
| 3D world, characters, enemies | Right proportions, with more to see above and below |
| Text, dialogue, portraits, on-screen display, shops | Right proportions |
| Title screen and menus | Stretched to fill the screen |
| Films and cutscenes with bars | Their own shape, with bars |

In a few places the taller view shows an edge that the PSP hides, such as a gap in the sky in the opening scene on the ship.
`full` is a little slower: 23.4 ms instead of 22.0 ms of work for a picture in Altago Plains, one of the heaviest areas, where 33.3 ms are
available. It is meant for 4:3 screens: on a widescreen TV use `original`.

## Building the installer

Only for changing the port itself; players don't need this. On Linux or WSL, with Docker, git, curl and patch:

```
docker build -t ys7-port-build build
bash build/fetch.sh <work>
docker run --rm --network none -v <work>:/w -v "$PWD":/port:ro ys7-port-build bash /port/build/build.sh <version>
```

`<work>` is an empty folder outside the repository, given with its full path. The result is `<work>/dist/ys7-pc-<version>.zip`.
No ISO is needed and nothing of the game goes into it. `fetch.sh` holds the exact versions of everything the port is built from.

The installer compares what it makes with `installer/files/expect.txt` (checksums only). After a change to the runtime or the
generator, run it once with `YS7_REFERENCE=1` set: it then writes the new `expect.txt` and `program.sha256` instead.

## Repository

- `src/`, `compat/`: the port's own code: graphics (`gefast.c`, `gethread.c`, `pnd_*`), the 4:3 view (`tall.c`), films, sound, input, saves.
- `patches/`: what changes in the recomp's runtime and in the translated program.
- `generator/`: from the ISO to C: decryption, translation and the optimiser.
- `installer/`: the PC installer and what goes on the SD card.
- `build/`: the build container, the sources' versions, the package.
- `tools/`: checks and test runs used during development. `docs/lessons.md`, `PLAN.md`: notes from the work.

## Credits

- [The 3rd Birthday Recomp](https://github.com/BasedYuki/the-3rd-birthday-recomp) by BasedYuki: the translator and the
  runtime this port is built on.
- [Pinedra GPU](https://github.com/catallo/pinedra-gpu) by catallo.
- PPSSPP (parts of the runtime, replacement fonts, tables) and libkirk; FFmpeg (films and sound).
- LLVM, Zig, Python and python-build-standalone for the installer.

It follows the same method as [The 3rd Birthday for MiSTer](https://github.com/lucasborin9/3rd-birthday-mister-port).

The port is under the GPL, version 3 (`LICENSE`); the terms and origins of all parts are in `installer/licences` (`licences` in the
download).

*Ys* belongs to Nihon Falcom. This is an unofficial fan project, not connected with Nihon Falcom or Sony.
