# PlayroomsFix

Makes **Playrooms** (Steam 5037510) run on a base PS4 through [OrbisDesk](https://github.com/jl-casella/OrbisDesk). It lowers the memory the game needs and stops the freeze in the ending.

**Test version.** Made for and tested with **game version 1.0.9 only**, on a base PS4 with firmware 9.00.

Unofficial: not made or supported by the game's developers. It contains none of the game's files, only differences and checksums, so you need your own copy.

## You need

- A jailbroken PS4 with OrbisDesk, and Playrooms installed in it.
- An OrbisDesk version with **"Extra 700 MB of RAM patch"** in its settings, switched **on** (it is off by default). **No OrbisDesk release has it yet**, 04.79 included; it is in the `dev` branch. Without it, expect a crash.
- A PS4 that was restarted before a long session, above all after using Netflix or another media app.

## Install

1. Back up your save and close the game.
2. Download the zip from [Releases](../../releases).
3. By FTP, copy `winhttp.dll` and `PlayroomsFix.ini` into `/data/orbisdesk/steam-games/5037510/`, beside `Playrooms.exe`. If a `winhttp.dll` is already there, rename the old one first.
4. Start the game. The first start patches the files, so it can take longer.
5. `PlayroomsFix.log` in the same folder should say `Game files: done.`

## If the game gets an update

The plugin is not updated for every small game update. It may keep working after small ones, but only 1.0.9 is tested.

If your game is **newer than 1.0.9** and the log says `NOTHING WAS CHANGED`, back up your save and set this in `PlayroomsFix.ini`:

```
ForcePluginOnIncompatibleVersionWarningThisMayCauseCorruption=true
```

- Files that still match in every place the plugin changes are patched. The others, and changed game code, are skipped and named in the log.
- With only some of the fixes, the game can still run out of memory. It could also crash or damage a save.
- Best before an update: start the game once with `RemovePatches=1`, update, then set it back to `0`.

**Something broke?** Please [open an issue](../../issues) with your game version, OrbisDesk version, PS4 model and `PlayroomsFix.log`.

## What it changes

- Lower-memory graphics settings and smaller surface-detail textures; no water surface; plain snow in the Christmas mall.
- Physics 30 times a second instead of 50. Resting balls freeze sooner when many are loose.
- At lights-out the lamps still go off one by one, but the bounced light stays until the last one.
- The old level is unloaded before the Christmas mall loads, and on the way back.
- Skin uses another lighting shader, so it can look a little different. The game's own one hangs the graphics chip in the ending. [OrbisDesk #618](https://github.com/jl-casella/OrbisDesk/pull/618) is a fix for the cause; with an OrbisDesk that has it, you can set `EndingFix=0`.
- `UnityCrashHandler64.exe` is renamed to `.old`.

The switches are explained in `PlayroomsFix.ini`.

## Remove

1. Set `RemovePatches=1` in `PlayroomsFix.ini` and start the game once. Quit at the main menu: without the fixes, loading a big save can crash.
2. `PlayroomsFix.log` should say `original bytes put back`. Close the game, then delete `winhttp.dll` and the `PlayroomsFix` files.

## Known limits

- Expect roughly 13 to 29 fps, lower in big ball piles.
- Long sessions can still run out of memory. Save and restart about once an hour.
- The way back from the Christmas mall has crashed before and is not confirmed fixed.

## Build

`build.ps1` builds `winhttp.dll` with MinGW-w64. For another game version, make patched copies of the files and run `tools/make_patches.py` to write `src/patches.inc`. `GA_BUILD` in `src/fix.c` and the addresses in `src/shared.inc` also belong to one exact game build.

MIT licence.
