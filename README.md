<p align="center">
  <img src="NSMBWRECOMPART.png" width="400" alt="New Super Mario Bros. Wiicompiled">
</p>

---

**New Super Mario Bros. Wii as a native Windows game.** Play the PAL or USA version in high resolution, widescreen or ultrawide, at up to 240 fps, in any language your disc has, with keyboard or any gamepad, Dolphin HD texture packs, any character and up to four players. No emulator needed.

<p align="center">
  <img src="docs/images/hero.jpg" alt="The title screen in widescreen at high resolution" width="800">
</p>

**[Download the latest release](https://github.com/ral1009/NSMBWiicompiled/releases/latest)**

<a href="https://recomplauncher.com/game/nsmbwiicompiled"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> [!IMPORTANT]
> This download contains no game assets: no levels, graphics, music or sound. You need your own copy of the game, dumped from the **PAL disc (SMNP01) or the USA disc (SMNE01), revision 1**. Other versions will not work. Please don't ask for game files.

## Contents
- [System requirements](#system-requirements)
- [How to install](#how-to-install)
- [Features](#features)
- [Controls](#controls)
- [Future plans](#future-plans)
- [Known issues](#known-issues)
- [FAQ](#faq)
- [Building from source](#building-from-source)
- [Credits](#credits)

## System requirements
- Windows 10 or 11, 64-bit
- A 64-bit CPU with SSE4.2: Intel Nehalem (2008) or newer, AMD Bulldozer (2011) or newer. CPUs with AVX2 (Intel Haswell or newer, any AMD Ryzen) run the faster build; older ones get a compatibility build automatically (see [Known issues](#known-issues))
- A GPU with Direct3D 12 or Vulkan; integrated graphics work (see [FAQ](#faq))
- About 1 GB of free space
- Your own dump of the PAL or USA disc (revision 1) as `.rvz`, `.iso` or `.wbfs`. Dolphin's [ripping guide](https://dolphin-emu.org/docs/guides/ripping-games/) explains how to dump a disc from a Wii.

## How to install
1. Download the zip from the [releases page](https://github.com/ral1009/NSMBWiicompiled/releases/latest) and extract all of it into its own folder.
2. Run `NSMBWCompiled.exe`.
3. In the setup window, pick your disc image. It is extracted once into your settings folder (`discs\images`), which takes a few seconds; picking the same image again reuses it. You can also pick a folder you already extracted with Dolphin. The window shows which version it found (PAL or USA).
4. Optionally, install a Dolphin HD texture pack from the same window, then press **Play**. Hold **Shift** while starting the game to come back to this window later.
5. The options menu opens before the title screen the first time, so you can set resolution, frame rate and controls before playing. Press **F10** to open it again at any time.

Later launches go straight to the game.

## Features

### An options menu that looks like it belongs
Press **F10**, or choose **Options** in the pause menu or the world-map menu. The menu uses the game's own windows, buttons, fonts, animations and sounds.

| | |
|---|---|
| ![The options menu](docs/images/options.webp) | ![The world-map menu with its Options button](docs/images/map-menu.jpg) |

**Save** in that world-map menu always does a full save and lets you keep playing, at any point in the game. The original only offers Quick Save, which quits to the title screen, until you beat the final boss.

- **Graphics:** windowed, borderless or fullscreen; resolution from native (528p) up to 6K; aspect ratio (16:9, an experimental 21:9, or the game's own letterboxed 4:3); frame interpolation; HD textures; smooth or upscaled drawing of the game's own textures; 4x anti-aliasing
- **Audio:** separate volumes for music, sound effects and menu sounds
- **Gameplay:** infinite lives, unlimited time, player collision, the power-up freeze, a death counter and level timer, and which HUD parts are shown (coins, Star Coins, score)
- **Input:** pick which controller each player uses, motion tilt, and rebind any button, including to combinations such as L + R
- **System:** the game's language, the title screen's look, Riivolution mods, an FPS counter, the Wii's CRT anti-flicker blur (copy filter, off by default), and **Quit game**

To quit: press **+** (keyboard: **=** or **Esc**) twice on the title screen (the first press shows a prompt), select **Quit game** twice in the options menu, or close the window. Progress since your last save is lost, as on the Wii.

### Assists and practice tools
Under **Gameplay** in the options menu:
- **Infinite lives** (losing a life doesn't lower your count) and **Unlimited time** (the course clock doesn't count down). The lives count and clock leave the HUD while they are on.
- **Player collision** off lets players walk through each other in co-op.
- **Death counter** (this level or all levels) and **Level timer** (stops at the goal pole), drawn in the HUD's own style.
- **Level records on the world map:** each level's deaths and best time (start to the goal pole, or to beating the boss), saved per save file, shown in the lives box for the level you stand on (F10 > Gameplay, off by default).
- **Show coins / Star Coins / score** hide parts of the HUD; changes apply at once, even mid-course.
- **Restart** in the pause menu starts the course again straight away, without the map or the lives screen; coins, score, lives, power-ups and Star Coins go back to what you had when you entered it.

### Riivolution mods
Riivolution mods that replace or patch the game's files (level packs, graphics, text) work. Install them from the setup window (**Mods...**; hold **Shift** while starting the game to open it) or manage them in game with **F9** (or **Options → System → Mods**): turn them on, order them and set their options, then restart. Tested with *Riivolution: Wario & Waluigi* and *Primm Level Pack*. Mods that change the game's code (Kamek / Newer-style code patches) are not supported, because the code is translated ahead of time; their code parts are skipped and logged.

### Updates
From 0.4.0 on, the game checks GitHub for a newer release when it starts. If there is one, you can download and install it (the download is checked before anything is replaced, and the game restarts into the new version), skip that version, or be asked again next time. Your saves and settings are not touched.

### Your disc's languages
Choose **Language** in the options menu (System) and restart: English, French, German, Spanish or Italian, whichever your disc has (the PAL disc has all five, the USA disc English, French and Spanish). The options menu follows the same language.

### Title screen biomes
The title screen's flat grass level can be desert, snow, beach, forest, mountain, sky, lava, underground or underwater, each with its world's own background and lighting. By default a random one is picked each time the title loads; choose one, or Grass for the original, under **Title screen** in the options menu (System).

### High resolution and widescreen
Render at up to 6K (3456 rows, 6.5 times the Wii's native 528). Pick a preset by height: 528p (native), 720p, 1080p, 1440p, 4K, 5K, 6K, or Auto to match the window. The game logic still runs at 60 fps like the original. **Frame interpolation** adds in-between frames for 120, 180 or 240 fps on high-refresh monitors, or **Match display** to follow your monitor's exact refresh rate.

### Ultrawide 21:9 (experimental)
Set **Aspect ratio** to 21:9 in the options menu (it applies after a restart). You see more of each level and of the world map, nothing is stretched, and the HUD moves to the screen edges. Rooms narrower than the wider view are zoomed in so their walls reach the edges.

| | |
|---|---|
| ![A lava level in 21:9](docs/images/volcano-21x9.webp) | ![An ice level in 21:9](docs/images/ice-21x9.webp) |

### HD texture packs
Dolphin texture packs for NSMBW work without changes. Install one during setup, or later by copying it into the game folder, and switch it on or off in the options menu while you play. Tested with *NSMBW HD v2.81* and nymo642's [HD HUD Tweaks](https://gamebanana.com/mods/480785). No packs are included; download them from their authors.

![World 1-1 with the HD texture pack](docs/images/hd-1-1.jpg)

### Keyboard, gamepads and multiplayer
- Every SDL-supported gamepad works: Xbox, PlayStation, Switch Pro and most others.
- **Motion tilt.** Controllers with an accelerometer (Switch Pro, Joy-Con, DualShock 4, DualSense, Steam Controller; not Xbox) can tilt platforms by tilting the controller and spin by shaking it. Turn it on per player in **Options → Input** (Off / Low / Medium / High). New and lightly tested: please report which way platforms tilt for you.
- Mouse buttons (left, right, middle and the two side buttons) can be bound like keys: pick a keyboard slot in Options > Input and click.
- Buttons are bound separately for levels, the world map and menus, so jump and confirm can sit on different buttons. A binding can also be a combination: hold the buttons together when binding.
- On-screen button prompts show the buttons you actually press, for the controller you last used.
- **Your own button icons.** Put a folder of PNGs in the `glyphs` folder next to your `Config.toml` and pick it in **Options → Input → Button prompts**. Icons you don't make come from a built-in set, so one file is enough. File names and settings are in `PLAYING.txt`. Dolphin texture packs with button icons work too: put the pack's folder in `glyphs`. Their pictures are fixed, so they don't follow your button bindings.
- **Mouse in menus.** Point at a button in the game's own menus to select it, click to press it, right-click to go back; the wheel moves through lists. It works in file select (Free Mode and Coin Battle included), the player count, the Free Mode / Coin Battle course list and its page arrows, the hint-movie list, the world-map menu, Items, the pause menu and yes / no windows. On Select World, click the island in front to pick it and click left or right of it (or turn the wheel) to turn the ring. It moves the game's own cursor, so sounds and animations are the game's.
- Each connected gamepad is a player, up to four, and the keyboard is player 1. Other players can share the keyboard too: set their controller to Keyboard and give them keys of their own.

| | |
|---|---|
| ![The controls screen, with separate bindings for courses, the world map, menus and the options menu](docs/images/controls.jpg) | ![Mario and Luigi riding a skeleton platform over lava](docs/images/volcano.jpg) |

### Play as any character
After choosing the number of players, every player, player 1 included, picks Mario, Luigi, Blue Toad or Yellow Toad. To switch later, open **Add/Drop Players** in the world-map menu, pick on player 1's card, then press OK. The choice is kept in your save file.

![Four players choosing their characters, with Luigi as player 1](docs/images/character-select.webp)

### Small changes to the game
- **Restart** in the pause menu (see [Assists and practice tools](#assists-and-practice-tools)).
- **Exit** in the pause menu works in any course, even one you haven't cleared yet.
- **Save** on the world map always saves fully and keeps playing. The original only offers Quick Save until the final boss is beaten.
- The Wii Remote strap and "hold the remote sideways" screens are skipped.
- The opening cutscene and hint movies can be skipped: press **-** once to show the prompt, then again to skip.
- The options menu pauses the whole game, sound and hint-movie replays included.
- **Optional: no power-up freeze.** The game stops everything for about a second while a player grows, shrinks or changes power-up, and while another player dies. Turn off **Power-up freeze** in the options menu (Gameplay) and the level keeps moving. On by default.
- **Save backups.** Your save is copied to a `SaveBackups` folder each time you start the game; the last 10 copies are kept.

### Screenshots

| | |
|---|---|
| ![The World 4 map in 21:9](docs/images/world4-map-21x9.webp) | ![The World 5 map in 21:9](docs/images/world5-map-21x9.webp) |
| ![Mario and Luigi playing together](docs/images/coop.jpg) | ![Course clear with two players](docs/images/course-clear.jpg) |
| ![The World 4 map](docs/images/world-map.jpg) | ![A forest level](docs/images/forest.jpg) |

## Controls

Defaults; change them in **Options → Input**.

| Action | Gamepad | Keyboard |
|---|---|---|
| Jump / confirm | A (Cross) | Z or Space; Enter in menus |
| Run, fireball / back | X / B (Square / Circle) | X; Backspace in menus |
| Spin jump | Shoulder buttons | C |
| Pause | Start | = or Esc |
| Move | D-pad, left stick | Arrow keys |
| Tilt (tilting platforms) | Right stick left / right | A / D |
| Skip cutscene / hint movie (press twice) | Back (-) | - |
| Options menu | Back + Start (- and +) | F10 |
| Switch options tab | LB / RB | Q / E |

## Future Plans
Next:
- Rumble on controllers that have it
- Game speed and hold-to-fast-forward
- An input display for practice
- Mouse support on the remaining menus (Add/Drop Players, character select)

Later:
- The other game versions (Japan, Korea, Taiwan, PAL and USA revision 2) in the download. They can already be built from source as experimental builds ([docs/BUILDING.md](docs/BUILDING.md#experimental-versions-usa-rev-2-pal-rev-2-japan-korea-taiwan), by HodgkinsStudios)
- Full-screen 4:3 and 16:10
- Extended levels in ultrawide (so narrow rooms show more instead of zooming in)
- A **released** native Linux [AppImage](https://github.com/ral1009/NSMBWiicompiled/pull/7) (by RivierGrullon). The experimental launcher and AppImage can already be built from source ([docs/BUILDING.md](docs/BUILDING.md#native-linux--appimage-experimental)) and reached level 1-1 on Bazzite, but releases are Windows-only for now; use Proton in the meantime (see [FAQ](#faq))
- Android and Mac

## Known issues
- **Riivolution mods that change the game's code don't fully work.** Their files and data load, but code patches can't take effect here, so such a mod may crash. The game warns you before starting with one.
- **Brief stutters the first time you see a new area.** The game ships with about 600 prepared shaders collected from playing through the worlds, but not every area is covered yet; anything missing is compiled on first visit, saved, and does not stutter again.
- **21:9 is experimental.** It shows more of each level and of the world map, with the HUD at the screen edges and the world unstretched. Rooms narrower than the 21:9 view (most bonus rooms and some pipe rooms) are zoomed in so their walls reach the screen edges; the camera scrolls up and down in them, so a little of the ceiling is off screen until you climb. Aspect ratio changes apply after a restart. 16:10 is not supported (it uses 16:9 with thin bars); 4:3 is the game's own mode, with black bars above and below.
- **5K and 6K are not available with frame interpolation on**, because they ran badly on the hardware tested.
- **No Wii Remote support.** Use a keyboard or gamepad.
- **The mouse doesn't work in every game menu yet.** Add/Drop Players, character select and continue / game over still need the keyboard or a gamepad. To turn the mouse off in menus, start the game with the environment variable `NSMBW_MENU_MOUSE=0`.
- Only the PAL and USA discs, revision 1, are supported by the download. Other versions build from source as experimental builds, untested by this project.
- **v0.3.0 and earlier deleted a disc image kept inside the game's `disc` folder** when you picked it (issue #10, fixed in 0.3.1). If you used one of those versions that way, re-copy the image.
- **With an HD texture pack, text is only in HD in English.** Each language has its own font files, and packs are made for the English ones.
- **The USA version is newer and less tested than PAL.** Please report anything that differs from the PAL version.
- **The compatibility build for CPUs without AVX2 has not been tested on such a CPU yet.** It is chosen automatically; please report how it runs.

## FAQ

#### Is this an emulator?
No. The game's code was translated ahead of time into a normal Windows program (static recompilation), the same approach as [WiiCompiled](https://github.com/patchzyy/Wiicompiled) for Mario Kart Wii. The game's assets still come from your disc.

#### Which versions of the game work?
The PAL release (SMNP01) and the USA release (SMNE01), both revision 1. The game's code differs slightly between versions, so each has its own translated program in the zip, and the game picks the one that matches your disc. Revision 2 of the PAL and USA discs, both Japanese revisions, and the Korean and Taiwanese releases can be built from source as experimental builds ([docs/BUILDING.md](docs/BUILDING.md#experimental-versions-usa-rev-2-pal-rev-2-japan-korea-taiwan)); their contributor reports playing each one through, but they are not in the download.

#### I updated in RecompLauncher and my save is gone
It isn't deleted. Started from RecompLauncher, version 0.4.0 and later keep saves and settings in the game's own folder there (`recompdata`), so RecompLauncher can back them up. Your earlier save is still in `%LOCALAPPDATA%\WiiCompiled\`. To bring it over, close the game and copy the `NAND` folder from there into `recompdata`. Starting `NSMBWCompiled.exe` yourself still uses `%LOCALAPPDATA%\WiiCompiled\`.

#### Where are my saves and settings?
In `%LOCALAPPDATA%\WiiCompiled\`: settings in `Config.toml`, controls in `nsmbw_controls.ini`, and the save in `NAND\title\00010004\534d4e50\wiimj2d.sav` (PAL) or `...\534d4e45\wiimj2d.sav` (USA); the two versions keep separate saves. To keep everything inside the game folder instead, put an empty file named `portable.txt` next to `NSMBWCompiled.exe`. Saves and settings then go to a `UserData` folder there.

#### It runs slowly on my laptop. What should I change?
Lower the resolution first. On an Intel Iris Xe laptop (measured before the presets were renamed), 528p and 792p held 180 fps with frame interpolation, 1056p held 120 and 2112p held 60; pick the preset at or below the height that suits you. Keep the game window in front, since a covered window can run noticeably slower.

#### Does it run on Linux or the Steam Deck?
Run the Windows version through Proton or Wine; it uses Vulkan there by default. It has not been tested on a Steam Deck. An experimental native Linux launcher and AppImage can be built from source ([docs/BUILDING.md](docs/BUILDING.md#native-linux--appimage-experimental)); RivierGrullon got it to the title, world map and level 1-1 on Bazzite with the USA disc, and LeRatierBretonnien got a PAL rev 1 build to a level. No Linux release is shipped yet, and the compatibility build and the Steam Deck are still untested.

#### Something broke. Where is the log?
When the game crashes, a window says what went wrong and can show you the log: `nsmbw_data\NSMBWCompiled.log` next to the game. Include it if you [open an issue](https://github.com/ral1009/NSMBWiicompiled/issues).

## Building from source
You don't need to build anything to play. To build the port yourself or work on it, see [docs/BUILDING.md](docs/BUILDING.md).

## Credits
- [WiiCompiled](https://github.com/patchzyy/Wiicompiled), the Mario Kart Wii recompilation this port is built on
- [aurora](https://github.com/encounter/aurora), which draws the game's graphics on modern GPUs
- [Dolphin](https://github.com/dolphin-emu/dolphin)'s `DolphinTool`, which extracts your disc image (GPLv2+)
- Button prompt art: [Kenney's Input Prompts](https://kenney.nl/assets/input-prompts) (CC0)
- Contributors: RivierGrullon (native Linux launcher, [#7](https://github.com/ral1009/NSMBWiicompiled/pull/7)), ElAmine01 (language option, [#11](https://github.com/ral1009/NSMBWiicompiled/pull/11)), LeRatierBretonnien (Linux config check, smoke-test script and boot crash fix, [#17](https://github.com/ral1009/NSMBWiicompiled/pull/17)), HodgkinsStudios (experimental USA/PAL rev 2, Japan, Korea and Taiwan builds, disc import that never replaces your disc, Linux launcher improvements, audio DMA and first-launch menu sound fixes, [#25](https://github.com/ral1009/NSMBWiicompiled/pull/25)-[#33](https://github.com/ral1009/NSMBWiicompiled/pull/33))
- Repository art (Will be added to game): [POOTERMAN](https://www.deviantart.com/pooterman)

This is a student project, made with AI assistance. Licensed under [GPL-3.0](LICENSE); third-party licenses are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
