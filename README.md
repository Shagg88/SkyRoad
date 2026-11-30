# SkyRoad

*Crimson Skies: High Road to Revenge*, statically recompiled for PC.

A native PC port of the original Xbox game *Crimson Skies: High Road to Revenge* (FASA Studio, 2003). The game's own
code was translated ahead of time into a Windows program: no emulator. Built on the XboxXBE-Recomp SDK by TGP482.

By Shagg, with Claude (Anthropic). MIT licence. An unaffiliated fan preservation project.

**[Download the latest release](https://github.com/Shagg88/SkyRoad/releases/latest)** - you need your own copy of
the game (the Japanese, US or European Xbox disc).

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## What you get

- **Any resolution and frame rate.** Widescreen and ultrawide up to 32:9 (the world and the HUD fit your screen;
  the films keep their own shape), high frame rates, field of view and draw distance.
- **Sharper picture.** DLSS (with a choice of model) or FSR upscaling (frame generation too, experimental, on the launcher's Graphics page), SMAA, anisotropic filtering up to 16x, and an
  optional AI upscaler for the menus, HUD and text.
- **One renderer, two graphics APIs.** Direct3D 12 (the default, with every option) and Vulkan.
- **Controllers.** Xbox, PlayStation, Switch Pro and flight sticks, with each controller's own button pictures in
  the game and the launcher. DualSense adaptive triggers and Xbox impulse triggers (both off by default), and tilt
  steering on controllers with motion sensors (experimental).
- **Keyboard and mouse,** every key and mouse button changeable, including roll (stunts once you give the right
  stick click a key). The keyboard can be player 2 for split screen.
- **Online play with no server and no account.** System link over the internet: Host shows a join code, your
  friend types it in. Japanese and US copies can play together.
- **14 languages** for the launcher and the in-game menu. The game's own text is in English, French, German,
  Korean and Traditional Chinese (both discs) and Japanese (Japanese disc); this project adds Spanish (Spain and
  Latin America), Italian, Brazilian Portuguese, Polish, Russian and Turkish. Simplified Chinese players get the
  launcher and menu in Simplified Chinese and the game's own Traditional Chinese text.
- **5.1 surround sound** (experimental), as the Xbox gave it with Dolby Digital.
- **Colour-blind help** for red-, green- or blue-weak colour vision.
- **Mods and texture packs,** put together in memory: your game files are never changed.
- **Steam Deck and Linux** through Proton (prepared, not yet tested on a real Deck), and "Add to Steam" in the
  launcher.
- **A launcher** for all settings, with presets (Original, Balanced, High, Ultra, or "For this PC"), updates from
  this page, and "Report a problem".

The Original preset sets the picture back to the console's: 4:3, 30 frames a second, the console's textures, no
smoothing or upscaling.

## What you need

- Windows 10 or 11, 64-bit. Or Linux / Steam Deck with Proton 9 or newer.
- A graphics card with Direct3D 12 or Vulkan 1.2.
- A 64-bit processor with SSE4.2 and POPCNT: Intel from 2008 (Core i7 "Nehalem") or AMD from 2011 (FX "Bulldozer");
  older AMD Phenom II and Athlon II don't have them.
- Your own copy of the game: the files from your disc, or a disc image (.iso).

## Install and play

1. Download `SkyRoad-v0.5.0-Windows-x64.7z` from the
   [releases](https://github.com/Shagg88/SkyRoad/releases) and unpack it anywhere (7-Zip, or Windows 11's own
   unpacker).
2. Start `CrimsonSkiesLauncher.exe`.
3. Drag your disc's folder or disc image onto the launcher's window. It sees which disc it is and copies it into
   the right folder (`game-jp` for the Japanese disc, `game-us` for the US or European one); your original stays
   as it is.
4. Pick your settings and press **PLAY**. The game always starts through the launcher.

The included `README.txt` explains every page of the launcher, online play, controllers, the Steam Deck and what
to do if something goes wrong.

### Which disc?

- **Japanese** (`game-jp`): the newest build Microsoft shipped (version 4, April 2004), with English, French,
  German, Korean, Traditional Chinese and Japanese. English is the default.
- **US or European** (`game-us`): version 1. For the US version, the game's disc check is answered in memory while
  it runs, so it starts from your copied files. Nothing on your disc or in your files is changed, and no
  encryption is broken.

## Online play

The **Online play** part of the launcher's System link page: **Host** shows your join code (like `ABCD-EFGH`); friends press **Join** and type
it in. The game asks your router to open its ports (UPnP) only for a game started this way, and closes them when
the game ends normally (after a crash, the router closes them within 2 hours). **Test connection** says how your router passes the game's traffic. If a router won't, open UDP
ports 1000-1003 and 1016-1019, or use a VPN such as Radmin VPN or ZeroTier. Your join code is your internet
address written as letters: give it only to people you play with.

## Building

Windows, with Visual Studio 2022 (C++ tools, with its Clang and CMake components) and Git.

1. Put your Japanese disc's files (with `default.xbe`) in `assets\`. For the US version as well, put the US disc's
   files in `games\xbox-us\crimson-skies\`.
2. Run `build.bat`. The first build downloads the libraries it needs (see THIRD_PARTY.txt) and recompiles the
   game's code: 30 to 90 minutes.
3. `release.bat -Version 0.5.0` makes the release, `SkyRoad-v0.5.0-Windows-x64.7z` and its `.sha256`,
   in `out\package` (7-Zip must be installed).

The recompiler reads your own `default.xbe`. Game data and generated code are never kept in git or put in a
release.

## True static recompilation: the rules

1. Nothing runs in an interpreter, a JIT or an emulated CPU. All game code is translated ahead of time, and so is
   the library code that is plain CPU work (D3DX, DirectMusic, most of the C runtime).
2. The platform is replaced at the API the game calls: the Xbox kernel, Direct3D 8, DirectSound, input (XAPI),
   networking (XNet, Xbox Live), Bink video and a few C runtime calls. Never inside game code.
3. No hand-written stand-ins for game logic: no scaffolded menus, render loops, mission scripts or boot sequences.
   If the game doesn't reach a screen through its own code, it doesn't reach it.
4. A missing function fails loudly with its address. No fallback runs it some other way.
5. Generated code is never edited by hand; it is regenerated from the player's XBE. Fixes and enhancements are
   documented hooks on weak functions. Each enhancement can be turned off.
6. Console code that reads hardware is fed what it expects (clocks, status values), not rewritten.
7. Game data is read from the player's disc and never changed on disk. A few documented hooks change what is read,
   in memory: "Game Demos" becomes "Exit Game", the intro films can be skipped, the button pictures follow your
   controller, and the game's text and fonts take a language it lacks (`src/common/`).

## Development history

This project was written from the game's own executable, starting on **1 November 2026**. It uses no code from any
other Crimson Skies recompilation. The [commit history](https://github.com/Shagg88/SkyRoad/commits/main) keeps
every commit's real date. Before publishing on 28 November 2026, a few private notes and test tools, and two lines
naming private folders on the author's PC, were taken out of the old commits; nothing else was changed.

| Date (2026) | What was done |
|---|---|
| 1 Nov | Project started; the first full build from the Japanese disc; true widescreen (Hor+ 3D, HUD kept 4:3 and pinned to the corners, up to 32:9); texture pack dumping; system link over a VPN or the internet; the US version; the launcher |
| 5 Nov | Draw distance; Japanese and US copies playing system link together; skip intro films; "Game Demos" no longer freezes the game |
| 6 Nov | Field of view; the live AI upscaler for the HUD, menus and text |
| 12 Nov | Online play: router ports (UPnP), join codes, hole punching, Test connection; MIT licence; release packaging; DLSS with FSR as the fallback |
| 14 Nov | SDK refresh; host upload; Report a problem; save backups; controller navigation in the launcher |
| 15 Nov | Vulkan with every Direct3D 12 option but the upscalers; PlayStation and Nintendo button pictures; the launcher in nine languages; the game's text in five more; presets; mods; play time |
| 19 Nov | No crash at quitting with the live AI upscaler on |
| 26 Nov | Install by dropping the disc on the launcher; Low latency; DualSense and Xbox impulse triggers; "For this PC"; What's new; review fixes for 0.5.0 |
| 27 Nov | A full code sweep and its fixes; the game starts only through the launcher; keyboard and mouse controls with every key changeable; one Controls page |
| 28 Nov | Button pictures in the launcher; fixes from an independent review; Latin American Spanish, Simplified and Traditional Chinese, Korean and Turkish; the first release, 0.5.0 |

## Licence

This project's own code is under the MIT licence (LICENSE). Everything else is under its own licence; the full
texts are in THIRD_PARTY.txt and the `licenses` folder.

| Component | Used for | Licence |
|---|---|---|
| XboxXBE-Recomp SDK (TGP482) | the recompiler and runtime | MIT |
| SDL 3.4.20 | windows, controllers | zlib |
| Dear ImGui 1.93.0 | the in-game menu | MIT |
| toml++ 3.4.0 | settings files | MIT |
| stb_image 2.30, stb_image_write 1.16 | PNG pictures | MIT / public domain |
| glslang 16.6.0 | Vulkan shader compiler | BSD-3-Clause, BSD-2-Clause, MIT, Apache 2.0 |
| Vulkan-Headers 1.4.368 | Vulkan interface | Apache 2.0 or MIT |
| SMAA | the SMAA option | MIT |
| AMD FidelityFX / FSR 2.3.0 (DLLs), SDK 2.4.0 headers | FSR upscaling and frame generation | AMD's FidelityFX licence; headers MIT |
| AMD Anti-Lag 2 SDK header | Low latency on AMD cards | MIT |
| NVIDIA Streamline 2.14.16 and DLSS | DLSS upscaling and frame generation, Reflex | NVIDIA RTX SDKs licence; Streamline headers MIT |
| Intel XeSS SDK 3.0.2 headers | compiled into the SDK's XeSS support (not offered; no XeSS files shipped) | Intel Simplified Software License |
| miniupnpc 2.3.3 | opening ports on your router | BSD-3-Clause |
| ncnn 20261020 | the built-in AI upscaler | BSD-3-Clause |
| Real-ESRGAN ncnn Vulkan 0.2.5.0 (downloaded if turned on) | the AI upscaler program and model | MIT, BSD-3-Clause |
| Microsoft vcomp140.dll (downloaded with Real-ESRGAN) | the AI upscaler's OpenMP runtime | Visual C++ Redistributable terms |
| 7-Zip 7zr 26.06 (downloaded when updating) | unpacking updates | LGPL 2.1+ |
| Microsoft D3DCompiler (d3dcompiler_47.dll) | the shader compiler under Proton | Windows SDK redistribution terms |
| Liberation Sans 2.1.5 | in-game menu text | SIL OFL 1.1 |
| Racing Sans One, Archivo Black, Arimo, Saira Condensed | in-game menu fonts | SIL OFL 1.1 |
| Arimo, Oswald, PT Sans Narrow (letters drawn into the game's fonts) | Polish, Russian and Turkish letters in the game's own text | SIL OFL 1.1 |
| Kenney's Input Prompts 1.5A | PlayStation, Nintendo and Xbox button pictures | CC0 (public domain) |
| Windows' own Japanese, Chinese and Korean fonts (read from your PC) | those languages in the in-game settings menu | not shipped |

## Credits

This product uses NVIDIA DLSS. NVIDIA, NVIDIA RTX, GeForce RTX and DLSS are trademarks and/or registered trademarks
of NVIDIA Corporation in the U.S. and other countries. AMD FidelityFX Super Resolution (FSR) is by AMD. Button
pictures by Kenney (kenney.nl).

Thanks to sp00nznet for the public Crimson Skies analysis and the teardown of Microsoft's recompiler in xboxrecomp,
and to the xemu, Cxbx-Reloaded and XbSymbolDatabase projects. Built on the XboxXBE-Recomp SDK by TGP482.

Crimson Skies is a trademark of Microsoft. This is an unaffiliated preservation project: it contains none of the
game's files, pictures or sounds, and none of its English text but two short menu lines the code looks for. The
exes carry this project's own Spanish, Latin American Spanish, Italian, Portuguese, Polish, Russian and Turkish
translations of the game's text.
