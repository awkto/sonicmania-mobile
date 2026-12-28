# Mania Mods · Android arm64

This branch builds a separate **Mania Mods** APK with its own private game folder and saves. It keeps the portrait menus, 4:3 play area and touch pad with upstream game logic. The regular build's play setup, character and Encore changes, camera and zoom options, flight and shield assists, act resume, jump volume, map, speed controls, skips and boss fixes are absent.

Import your own `Data.rsdk`, then open **Mods → Add mod**. The game can also be left for the Mods page from the gear menu.

- **Formats:** zip, 7z, rar (4 and 5), tar, tar.gz, tar.xz, tar.bz2, a folder, or loose files. "Open with" and "Share" from a browser or file manager work too. The mod is found wherever it is in the archive, and one archive can hold several.
- **Managing:** a switch, the order (a higher mod wins when two change the same file), details and delete. A new mod is on, unless something about it does not work on Android.
- **Problems:** a mod that cannot work or does not load is switched off with the reason. If the game crashes or hangs while it starts, the next start says so, with the likely mod already off.
- **What works:** art, sound and level mods, and code mods with an Android arm64 library built for upstream revision 3, mod loader 2. For `LogicFile=Example`, put `libExample.so` or `Example.so` beside `mod.ini`, or under `arm64-v8a/`, `lib/arm64-v8a/` or `libs/arm64-v8a/`. Windows code (`.dll`) cannot run; the other files of such a mod still load.
- **Limits:** 4 GB and 40,000 files for one import, no password-protected or multi-part archives.

**Use only mods you trust.** Native code has the app's rights and can change its saves.

Archives are read with [libarchive](https://www.libarchive.org), [XZ Utils](https://tukaani.org/xz/) and [bzip2](https://sourceware.org/bzip2/); their licences are on the Mods page.

The documentation below describes the regular build.

---

# Mania Mobile

An unofficial fork of the [Sonic Mania decompilation](https://github.com/RSDKModding/Sonic-Mania-Decompilation) and the [RSDKv5 engine decompilation](https://github.com/RSDKModding/RSDKv5-Decompilation) that adds:

- **an Android app** with on-screen touch controls, made for portrait phones (game on top, controls below);
- **a WebAssembly build** that runs in the browser, on desktop (keyboard or gamepad) and on phones (touch);
- **Windows and Linux builds**: a single program with the game built in, ready to run next to your `Data.rsdk`;
- **a level map**: a full-act map with the player's live position, plus a standalone map viewer for every act.

It is not affiliated with or endorsed by SEGA, Headcannon, Evening Star or the RSDKModding team.

> **You need your own copy of Sonic Mania.** This repository contains no game assets. Both the app and
> the web build ask for the `Data.rsdk` file from a copy of the game you own (the Steam version's
> `Data.rsdk`, for example). See [Support the official release](#support-the-official-release-of-sonic-mania-plus) below.

## What it adds

### Android app

- Touch controls laid out below a 4:3 game view in portrait, or over the game in landscape. They are configurable: layout, button size, opacity and vibration.
- Fast-forward while a button is held, at a speed you choose.
- **Zoom**: Default, Zoom 1 or Zoom 2 shows more of each level. It changes straight away; menus and special stages stay at the original size.
- **Pocket shield** (optional, off by default): when you have a shield and break a box with another one, the first goes into your pocket (shown under the ring count). The POCKET button, `E` or a gamepad's right bumper swaps the two. It stays through the acts of a zone, or in the next zones too if you choose so.
- **Loose camera** (optional): the screen moves less up and down, and more so the further you zoom out.
- **In-game map**: the whole act with the player's position. Pan, zoom, then close it to carry on playing.
- **Faster start**: no boot logos, the title skips to the menu with one press, and menu transitions run faster after you press a button.
- **Save resume**: a save made in Act 2 or Act 3 starts you in that act rather than Act 1. It works in Mania Mode and Encore Mode, and is stored in the game's own save file.
- Import `Data.rsdk` from the device's storage on first launch.

### Web build

- Plays in the browser. Game data and saves are kept in the browser's own storage (IndexedDB) once you have picked your `Data.rsdk`.
- 4:3 or 16:9, plus the same three zoom levels.
- Settings, kept between visits and applied right away: zoom out in boss fights (off by default: the view goes back to the original size for a boss), music, effects and jump volume, sidekick flight assist (on by default), flight cancel (off by default: Down + Jump drops a flying Tails).
- Desktop keys: arrows to move, `A` `S` `D` and `Q` `W` `E` for the game buttons (A B C, X Y Z; `W` = Y = swap), `Enter` for start, and these extras:
  - `Tab` or `F` (hold): fast-forward
  - `Z`: cycle zoom
  - `V`: switch 4:3 / 16:9
  - `M`: level map
- Touch layout at `/mobile/` (phones are sent there automatically), with buttons for settings, the level map, zoom (tap to cycle 3 levels) and fast-forward.
- A **map viewer** (`map.html`) for every act: tile layers, objects drawn by the game's own code, object filters and search.
- A GitHub Pages build of this repo, where you pick your own `Data.rsdk`: <https://awkto.github.io/sonicmania-mobile/>.

## Building

### Web (Emscripten)

Requires [emsdk](https://emscripten.org/docs/getting_started/downloads.html) 3.1.74, CMake and Ninja.

```sh
source /path/to/emsdk/emsdk_env.sh
DATA_URL='' ./tools/build-web.sh     # output in dist-web/; serve it over HTTP(S)
```

`DATA_URL` is the address the page downloads `Data.rsdk` from. Leave it empty and players pick their own file.
Only point it at a copy you are allowed to share.

### Android

Requires JDK 17, Android SDK 34 and NDK 26.3.11579264.

```sh
cd dependencies/RSDKv5/android
echo "sdk.dir=$ANDROID_HOME" > local.properties
./gradlew assembleRelease
```

### Embedding the engine in another app

Another app can build the engine and the game from its own CMake project (`add_subdirectory` of this repository's root),
for example next to other RSDK engines in one Android app. These CMake options leave the usual build unchanged by default:

| Option | Default | What it does |
|---|---|---|
| `RETRO_TARGET` | `RetroEngine` | the engine's CMake target; on Android also the library name (`lib<RETRO_TARGET>.so`) |
| `RETRO_DEP_PREFIX` | `lib` | prefix of the ogg / theora targets built from source (`<prefix>ogg`, `<prefix>theora`) |
| `RETRO_EXTRA_SOURCES` | (none) | more sources built into the engine, such as the app's own JNI bridge; defines `RETRO_EMBED_HOOKS=1` |
| `RETRO_ANDROID_JNI_CLASS` | `org.rems.rsdkv5.RSDK` | Android: the Java class with the engine's `native` methods and callbacks |
| `RETRO_ANDROID_FINISH_ON_EXIT` | `OFF` | Android: finish the activity when the engine's loop ends (the game's Exit) |

**Direct start** (any platform): a launcher with its own save select can have the game skip its menus and start a save slot
at once. Before starting the engine it writes `DirectStart.bin` into the game's user folder: eight little-endian `int32`s.
On the first logos the game reads it, clears it, and does what its save select does for that slot. Without the file nothing changes.

| Index | Field | Meaning |
|---|---|---|
| 0 | magic | `0x54525344` ("DSRT") |
| 1 | version | `1` or `2` |
| 2 | slot | Mania Mode slot 0-7, or -1 for a game without saving (Encore: see `mode word`) |
| 3 | new game | 1 = start the slot over (a blank slot always starts new) |
| 4 | character | new game, no setup word: 0 Sonic & Tails, 1 Sonic, 2 Tails, 3 Knuckles, 4 Mighty, 5 Ray (4 and 5 only with Plus) |
| 5 | zone | a finished save: the zone to play (0-11), -1 = its own |
| 6 | mode word (v2) | bits 0-7: 0 = Mania Mode, 1 = Encore Mode (Plus only, else Mania); bits 8-15: the Encore save bank 0-7 (wraps modulo 8; see Encore save banks). Version 1: 0 |
| 7 | setup word (v2) | same layout as the save's own play setup: `0x5E000000 \| lead \| buddy << 8 \| swap << 16`, with the character bits `1` Sonic, `2` Tails, `4` Knuckles, `8` Mighty, `16` Ray and swap `0` none, `1` free, `2` Encore. Option bits 21-23 are below. Version 1: 0 |

Version 2 behaves like the menus:
- **Mania mode**: a new game with a setup word uses that lead and buddy and swap style (stored in the save); without one it is the character of field 4.
- **Encore mode**: bank 0-7 is the Encore save (banks 0-2: the game's records 10-12 of `SaveData.bin`; banks 3-7: `SaveDataEncore.bin`, below). Swap `2` (or no setup word) is Encore's own rules and characters; swap `0` or `1` plays the Encore levels under Mania rules with the chosen lead and buddy.
- **No save** (slot -1) works in both modes.
- The setup word is applied to new games and no-save games only. A continued save keeps the setup and rules it was started with (an Encore save keeps its Encore or Mania rules).
- An invalid combination is corrected the way the menus would: Mighty and Ray need Plus, the buddy cannot be the lead, free swapping needs a buddy, and Encore swapping is only for Encore mode (otherwise it becomes none).
- **Option bits** (setup word, with the magic byte; they apply to every start and are never saved): bit 21 = sidekick flight assist off. A Tails the player controls flies and carries as usual; an AI sidekick Tails does not fly or carry the leader during play (it still flies back in the usual way after being left behind). Bits 22-23 are reserved.

**Encore save banks** (the Encore save select shows 8 cards, like Mania Mode's 8 slots). Banks 0-2 are records 10-12 of `SaveData.bin`,
exactly as in the original game, so existing save files load unchanged and `SaveData.bin` keeps its size and format (it still
works with the PC and console versions). Banks 3-7 are in a second file next to it, `SaveDataEncore.bin`: five records of 0x400 bytes,
bank 3 first, each with the same layout as a `SaveData.bin` record (the save state is the int at byte 0x58 of a record: 0 blank, 1 in progress,
2 complete). The file is only written once a bank above 2 has data, and a missing file means those banks are empty. A launcher
reading the saves takes record `10 + bank` of `SaveData.bin` for a bank 0-2, and record `bank - 3` of `SaveDataEncore.bin` for a bank 3-7.
An app that still sends bank 0-2 behaves exactly as before; a build from before this change wraps a bank above 2 modulo 3.

Settings that are not part of a start go through `Settings.ini` and the engine's live setters:
- `[Game] pocketShield` (0 off, 1 kept through a zone, 2 kept in the next zones too; default 0). Live: `nativeSetPocket(int)` / `_web_set_pocket(int)`; `nativePocketHeld()` / `_web_pocket_held()` say which shield is in it (0 none, 1 blue, 2 bubble, 3 fire, 4 lightning) and `nativeUsePocket()` / `_web_use_pocket()` is the button.
- `[Audio] jumpVolume` (percent, 0-100, default 100) scales the player's jump sound only (the sound `Global/Jump.wav`); other sounds are unchanged. Live setters: `RSDK.nativeSetJumpVolume(int)` on Android, `_web_set_jump_volume(int)` in the web build. Global volumes (percent 0-100, live, `[Audio] streamVolume` / `sfxVolume` at start-up): `nativeSetMusicVolume` / `nativeSetSfxVolume`, `_web_set_music_volume` / `_web_set_sfx_volume`; the jump volume is applied on top of the sound effect volume (the web settings panel has a select for 100 / 50 / 20 %).
- Web build only: `_web_set_boss_zoom(int)` (0: the level shows at 240 lines for a boss, whatever the zoom; the engine's default is 1, the page sends 0 unless the player allows it), `_web_boss_zoom_held()`, and `_web_get_option(int)`, which reads back what the engine plays with: 0 music volume, 1 effects volume, 2 jump volume (percent), 3 zoom allowed in boss fights, 4 no sidekick flight assist (-1 not set), 5 flight cancel.

**A page with menus of its own** (web build only; nothing changes without the call): call `_web_host_start()` before `callMain`. Start then never opens
the game's pause menu, and when the game goes to its title or menus the engine parks before that scene loads.
- `_web_host_state()`: JSON text with the scene, lives, rings, score, player (`ID_*` bit), emeralds, `buddy` and `swap` (a swap would work), `skip` (what `_web_skip()` would skip), `canSuper`, `paused`, and `ended` (1 back at the menus, 2 the start failed).
- `_web_map_pause(int)` freezes the game and its sound, `_web_restart_level()` restarts the act, `_web_flush_saves()` writes saves still waiting.
- More bits in the direct start's mode word: 16-23 = act + 1 with slot -1 (start in that act of the zone, not saved; zone 12 is Egg Reverie), 24 = a new game starts in Green Hill 1 without the intro, 25 = Encore's partner is Ray, not Mighty.

The embedding app provides the activity (a `GameActivity` with the methods `RSDK.java` has for the engine: `getFD`,
`writeLog`, the loading icon, `setPixSize`, the `fs*` file walk) and decides where the game folder is.

### Windows and Linux

One executable with the game linked in, using SDL2 (the same back end as the web build).

```sh
# Linux: sudo apt install cmake ninja-build libsdl2-dev libogg-dev libtheora-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DRETRO_SUBSYSTEM=SDL2 -DGAME_STATIC=ON
cmake --build build      # build/dependencies/RSDKv5/RSDKv5U
```

On Windows, install `sdl2 libogg libtheora` with vcpkg and add `-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`
(see the `windows` job in `.github/workflows/release.yml` for a fully static build).
Put `Data.rsdk` next to the program. Desktop builds have the web version's hotkeys (`Z` zoom, `V` 16:9 / 4:3, `L` loose camera, `Tab`/`F` held = fast-forward), saved in `Settings.ini`; the level map and recorder are web-only for now. Plus content is the `plusContent` switch in `Settings.ini`;
builds made with `-DRETRO_DISABLE_PLUS=ON` (as the releases are) default it to off.

### Releases

Pushing a `v*` tag runs `.github/workflows/release.yml`, which:
- builds the web version and deploys it to GitHub Pages;
- builds the APK, the Windows `.zip` and the Linux `.tar.gz` and attaches them to a GitHub release.

Other platforms from upstream still build as described in the [upstream README](#upstream-readme) below.

## Licensing

This is a fork, so two sets of terms apply:

- **The decompiled game and engine code, and everything modified from it, stay under the upstream licenses.** These are the
  [Sonic Mania Decompilation Source Code License](LICENSE.md) and the
  [RSDKv5(U) Decompilation Source Code License](dependencies/RSDKv5/LICENSE.md). Under their terms:
  - no commercial use;
  - the original authors must be credited;
  - no game assets may be distributed;
  - every fork keeps those licenses;
  - pre-built binaries must ship with DLC (Plus content) **off by default**.

  Built APKs, desktop and web builds are covered by those terms too.
- **New files written for this fork** are under the [MIT License](LICENSE-MIT) and carry an `SPDX-License-Identifier: MIT` header. These are the web front end, the touch layout, the build scripts, the release workflow, the map viewer and the Android settings, touch and map code (see `LICENSE-MIT` for the list). MIT applies only to that text; those files are only useful together with the upstream-licensed engine and game code.

### Credits

- **Sonic Mania**: SEGA, Headcannon, PagodaWest Games, Hyperkinetic Studios and Christian "Taxman" Whitehead.
- **RSDK (Retro Engine)**: Evening Star.
- **Decompilations**: Rubberduckycooly, chuliRMG and the [RSDKModding](https://github.com/RSDKModding) contributors.

---

# Upstream README

# **SUPPORT THE OFFICIAL RELEASE OF SONIC MANIA (PLUS)**
+ Without assets from the official releases, this decompilation will not run.

+ You can get the official release of Sonic Mania (Plus) from:
  * Windows
    * [Via Steam](https://store.steampowered.com/app/584400/Sonic_Mania/)
    * [Via The Epic Games Store](https://www.epicgames.com/store/en-US/p/sonic-mania)
  * [Switch, via the eShop](https://www.nintendo.com/games/detail/sonic-mania-switch/)
  * [PS4, via the Store](https://store.playstation.com/en-us/product/UP0177-CUSA07023_00-SONICMANIA000000)
  * [Xbox One, via the Store](https://www.xbox.com/en-US/games/store/sonic-mania/BXH46NQT9W4Q/0001)

Even if your platform isn't supported by the above official releases, you **must** buy it for the assets. The Netflix Games version is NOT supported.

## **DO NOT USE THIS DECOMPILATION PROJECT AS A MEANS TO PIRATE SONIC MANIA (PLUS)**
We do not condone using this project as a means for piracy in any form. This project was made with love and care for the source material and was created for purely educational purposes, and would not exist without the work of Sega, Headcannon, and Evening Star.

If you want to transfer your save from the official PC versions, you can just copy your savedata into the folder containing the decompilation!

# Additional Tweaks
* Added a built-in mod loader and API calls to enable a much smoother modding experience.
* Added support for targeting RSDKv5U rather than standalone RSDKv5
* Added support for building almost all released versions of the game. Including: 1.00 (Console initial release), 1.03 (PC initial release) & 1.06 (Plus update)

# How to Build

This project uses [CMake](https://cmake.org/), a versatile building system that supports many different compilers and platforms. You can download CMake [here](https://cmake.org/download/). **(Make sure to enable the feature to add CMake to the system PATH during the installation if you're on Windows!)**

## Get the source code

**DO NOT** download the source code ZIP archive from GitHub, as they do not include the submodules required to build the decompilation.

Instead, you will need to clone the repository using Git, which you can get [here](https://git-scm.com/downloads).

Clone the repo **recursively**, using:
`git clone --recursive https://github.com/RSDKModding/Sonic-Mania-Decompilation`

If you've already cloned the repo, run this command inside of the repository:
```git submodule update --init --recursive```

## Getting dependencies

This repo includes everything you need for Sonic Mania + RSDKv5(U). If you wish to compile only Sonic Mania, you can skip to the [compilation steps below](#compiling) and compile with the `WITH_RSDK` flag disabled.

### Windows
To handle dependencies, you'll need to install [Visual Studio Community](https://visualstudio.microsoft.com/downloads/) (make sure to install the `Desktop development with C++` package during the installation) and [vcpkg](https://learn.microsoft.com/en-us/vcpkg/get_started/get-started?pivots=shell-cmd#1---set-up-vcpkg) (You only need to follow `1 - Set up vcpkg`).

After installing those, run the following in Command Prompt (make sure to replace `[vcpkg root]` with the path to the vcpkg installation!):
- `[vcpkg root]/vcpkg.exe install libtheora libogg glew glfw3 sdl2 --triplet=x64-windows-static` (If you're compiling a 32-bit build, replace `x64-windows-static` with `x86-windows-static`.)

Finally, follow the [compilation steps below](#compiling) using `-DCMAKE_TOOLCHAIN_FILE=[vcpkg root]/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows-static` as arguments for `cmake -B build`.
  - Make sure to replace `[vcpkg root]` with the path to the vcpkg installation!
  - If you're compiling a 32-bit build, replace `x64-windows-static` with `x86-windows-static`.

### Linux
Install the following dependencies: then follow the [compilation steps below](#compiling):
- **pacman (Arch):** `sudo pacman -S base-devel cmake glew glfw libtheora`
- **apt (Debian/Ubuntu):** `sudo apt install build-essential cmake libglew-dev libglfw3-dev libtheora-dev`
- **rpm (Fedora):** `sudo dnf install make cmake gcc glew-devel glfw-devel libtheora-devel zlib-devel`
- **xbps (Void):** `sudo xbps-install make cmake gcc pkg-config glew-devel glfw-devel libtheora-devel zlib-devel`
- Your favorite package manager here, [make a pull request](https://github.com/RSDKModding/Sonic-Mania-Decompilation/fork) (also update [RSDKv5U](https://github.com/RSDKModding/RSDKv5-Decompilation)!)

#### (make sure to [install GL shaders!](#q-why-arent-videosfilters-working-while-using-gl))

### Switch
[Setup devKitPro](https://devkitpro.org/wiki/Getting_Started), then run the following:
- `(dkp-)pacman -Syuu switch-dev switch-libogg switch-libtheora switch-sdl2 switch-glad`

Finally, follow the [compilation steps below](#compiling) using `-DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake` as arguments for `cmake -B build`.

#### (make sure to [install GL shaders!](#q-why-arent-videosfilters-working-while-using-gl))

### Android
**Ensure you clone the repo recursively,** then follow the RSDK build instructions [here.](https://github.com/RSDKModding/RSDKv5-Decompilation/blob/master/dependencies/android/README.md)

## Compiling

Compiling is as simple as typing the following in the root repository directory:
```
cmake -B build
cmake --build build --config release
```

The resulting build for Mania will be located somewhere in `build/` depending on your system.
If building with RSDKv5(U), the resulting Mania and RSDK executable will likely be in `build/dependencies/RSDKv5/`.

The following cmake arguments are available when compiling:
- Use these by adding `-D[flag-name]=[value]` to the end of the `cmake -B build` command. For example, to build with `RETRO_DISABLE_PLUS` set to on, add `-DRETRO_DISABLE_PLUS=on` to the command.

### RSDKv5 flags
- `RETRO_REVISION`: What revision to compile for. Takes an integer, defaults to `3` (RSDKv5U).
- `RETRO_DISABLE_PLUS`: Whether or not to disable the Plus DLC. Takes a boolean (on/off): build with `on` when compiling for distribution. Defaults to `off`.
- `RETRO_MOD_LOADER`: Enables or disables the mod loader. Takes a boolean, defaults to `on`.
- `RETRO_MOD_LOADER_VER`: Manually sets the mod loader version. Takes an integer, defaults to the current latest version.
- `RETRO_SUBSYSTEM`: *Only change this if you know what you're doing.* Changes the subsystem that RSDKv5 will be built for. Defaults to the most standard subsystem for the platform.

### Sonic Mania flags
- `WITH_RSDK`: Whether or not RSDKv5 is built alongside Sonic Mania. Takes a boolean, defaults to `on`.
  - `GAME_STATIC`: Whether or not to build Sonic Mania into the resulting RSDKv5 executable. Takes a boolean, defaults change depending on the system.
- `MANIA_FIRST_RELEASE`: Whether or not to build the first console release of Sonic Mania. Takes a boolean, defaults to `off`.
- `MANIA_PRE_PLUS`: Whether or not to build a pre-plus version of Sonic Mania. Takes a boolean, defaults to `off`.
- `GAME_INCLUDE_EDITOR`: Whether or not to include functions for use in certain RSDKv5 scene editors. Takes a boolean, defaults to `on`.
- `GAME_VERSION`: Which release version of Sonic Mania to target for. Takes an integer, defaults to `3` when `MANIA_PRE_PLUS` is enabled, and `6` otherwise (last steam release).

### Other Platforms
The only directly supported platforms are those listed above. Since Mania is very easy to build, requiring no additional dependencies, virtually any platform that can run RSDKv5 can compile Mania easily.

However, there are a multitude of ports listed in the **[RSDKv5 repository.](https://github.com/RSDKModding/RSDKv5-Decompilation)**

# FAQ
### Q: Why aren't videos/filters working while using GL?
A: There's a mod for it that you have to make. Refer to the following directions:

Create the following directory structure inside your mods directory:
```
GLShaders/
| Data/
| | ...
| mod.ini
```

Inside `mods/GLShaders/Data/`, copy the `RSDKv5/Shaders` directory, and inside the `mod.ini`, paste this:
```
Name=GLShaders
Description=GL3 shaders
Author=Ducky
Version=1.0.0
TargetVersion=5
```

### Q: I found a bug!
A: Submit an issue in the Issues tab and we might look into it. Keep in mind that this is a decompilation, so bugs that exist in official releases will most likely not be fixed here.

### Q: Will you add support for the Netflix Games version of Mania?
A: No. There are several reasons for this: the APIs introduced in the port that we'd have to deal with, the pressure of having to maintain support for a version that's being frequently updated, concerns over piracy, and a general disinterest in the port. If you want to play the decomp on mobile with touch controls, there's a [mod](https://github.com/RSDKModding/RSDKv5-Example-Mods/tree/master/ManiaTouchControls) for that you can use instead.

### Q: Will you do a decompilation for Sonic CD (2011) and/or Sonic 1/2 (2013)?
A: I already have! You can find Sonic CD [here](https://github.com/RSDKModding/RSDKv3-Decompilation) and Sonic 1/2 [here](https://github.com/RSDKModding/RSDKv4-Decompilation).

### Q: Are there anymore decompilation projects in the works, such as Sonic Origins/Sonic 3 & Knuckles?
A: Absolutely not. This project took about 1 and a half years to do, and doing Sonic 3 & Knuckles would take equally as long, if not longer, as it's not only larger in scope, but Origins' hybrid codebase makes it harder to read. Between our other decompilation projects and this one, we're done with decompiling, at least for the time being. We would also like to expand our horizons beyond Sonic going forward, and we don't wish to spend forever just playing catchup with Sega's official releases. Please do not expect any more decompilations from us, Sonic or otherwise!

# Special Thanks
* [st×tic](https://github.com/stxticOVFL) for leading ModAPI development, porting to other platforms, general decompilation assistance, helping me fix bugs, tweaking up my sometimes sloppy code and generally being really helpful and fun to work with on this project
* Everyone in the [Retro Engine Modding Server](https://dc.railgun.works/retroengine) for being supportive of me and for giving me a place to show off these things that I've found

# Contact:
Join the [Retro Engine Modding Discord Server](https://dc.railgun.works/retroengine) for any extra questions you may need to know about the decompilation or modding it.
