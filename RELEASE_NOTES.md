# SkyRoad 0.5.9: Crimson Skies: High Road to Revenge for PC

[![Get it on RecompLauncher](https://recomplauncher.com/assets/press/launcher/badge-dark.svg)](https://recomplauncher.com)

A native PC port of the original Xbox game, made by statically recompiling the game's own
code. No emulator. You need your own copy of the game: the Japanese, US or European Xbox disc.

## New in 0.5.9

- **Xbox impulse triggers work (#4)**: with "Xbox impulse triggers" on (Controls), Xbox One and Series controllers
  connect through Windows.Gaming.Input, the only way Windows lets a game use the trigger motors. The right trigger
  buzzes while you fire the guns, and the left kicks with the game's rumble while you hold it (rockets). With it on,
  the controller may stop while the game isn't in front, and an older controller (such as an Xbox 360 wireless one)
  may not be found: turn it off for those.

## New in 0.5.8

- **Capturing a frame for bug reports (Direct3D 12)**: when something is drawn wrong, press the screenshot key (\\).
  Besides the screenshot, the next frame's draws and shaders are written to a CAPTURE folder beside it (up to 3 a
  run), and Report a problem adds the newest one to the zip.

## New in 0.5.7

- **More of SkyRoad in RecompLauncher**: its game page now has SkyRoad's main settings (display, frame rate, camera
  sway, graphics, DLSS and FSR, sound), its setup screen installs your disc with a progress bar, and an Open Mods
  Folder button. SkyRoad's own launcher still starts the game, and your settings are the same file in both.

## New in 0.5.6

- **No more black screen with DLSS when the window is smaller than the screen**: a borderless window at a lower
  resolution than the screen (for example 1920x1080 on a 4K screen) gave DLSS sizes its quality mode doesn't take, and
  it drew nothing. DLSS now uses the mode that fits the real sizes, and if NVIDIA's driver still refuses it, the game
  shows the normal picture instead of a black screen.
- **More DLSS models**: E and F, the older and lighter CNN models, join Default, K, J, M and L. They are faster and
  work on older drivers.

## New in 0.5.5

- **Report a problem goes to GitHub**: once the report is made, Open GitHub shows the zip in its folder, puts the
  issue's details on the clipboard and opens a new SkyRoad issue: paste, drag the zip in, submit. If the crash file
  would make the zip bigger than GitHub takes (25 MB), it is left out and the report says so.
- **Backups and reports you can trust**: a save backup or a report counts as made only once it has its name and
  reads back whole; Restore saves stops if the backup of your current saves couldn't be made.
- **Easy Setup checks the disc itself**: a copy picked in RecompLauncher that isn't the one installed (a European disc
  where the US one is, or a different copy) is offered as a replacement instead of being taken as the same.
- **Camera sway setting**: Display has Camera sway, 100% (the original, at any frame rate) down to Off. It can be
  changed in the game's menu too.
- **Frame generation says what it is doing**: with the frame rate counter on, a line under it shows whether frame
  generation is on, paused (menus, films, loading) or unavailable and why.
- **Vulkan**: a lost window surface (a display change) is made again instead of stopping the picture, and a lost
  device is said plainly, as on Direct3D 12.
- **For bug reports**: the log now notes each other player in a match (when first heard, quiet for 10 s, back, and a
  traffic summary each minute), the game's view box at wide screens for pop-in reports, and with Vulkan a
  screenshot (\\) also writes the next frame's draws to a text file beside it, for the bright floors.

## New in 0.5.4

- **Less wobble at high frame rates** (#1): the chase camera's sway was pushed into the camera once per frame, so
  at 144 FPS it got almost five times the push it gets at the console's 30. It is now scaled to the frame's time, so
  the sway is the same at any frame rate. 30 FPS is unchanged.
- **AZERTY and other keyboard layouts** (#2): rebinding a key in the launcher saves the letter the key types in
  your layout, so Z on a French keyboard is Z, not W. Holding a key while rebinding no longer counts as extra presses.
  Keys bound before 0.5.4 on a non-US layout may need binding again.
- **Safer updates**: an update stops and is put back if its record can't be written to the disk, and a failed read
  of that record no longer undoes an update that had finished.
- **Safer installs**: a disc copy that can't read the whole disc, or can't write every file in full, stops before
  your installed game is touched.
- **Graphics and sound**: a failed GPU signal or wait is handled as a lost device instead of reusing memory the GPU
  may still be using; a sound output that refuses audio is reopened. Textures unused for ten seconds are let go after
  ten real seconds at any frame rate (it was frame-counted: 20 s at 30 FPS, under a second uncapped).

## New in 0.5.3

- Installing shows a big progress bar, how much is copied of how much, and the file being copied.
- The launcher's prompts no longer darken the window behind them.

## New in 0.5.2

- **An install screen first**: with no game installed yet, the launcher opens on "Drop your game here to install it"
  (drag your disc's folder or .iso onto the window, or choose one) before any settings.
- **No extra folder**: the download's files are at the top of the .7z, so they unpack straight into your folder.

## New in 0.5.1

- **Easy Setup in RecompLauncher**: pick your disc (its folder or an .iso) in RecompLauncher and the game is set
  up for you; Play then opens this launcher as before. Nothing changes when you start it yourself.

## Getting started

1. Unpack `SkyRoad-v0.5.4-Windows-x64.7z` anywhere.
2. Start `CrimsonSkiesLauncher.exe` and drag your disc's folder or disc image (.iso) onto its install screen.
3. Pick your settings and press **PLAY**.

`README.txt` in the download explains everything else.

## In this release

**Picture**
- Any resolution; widescreen and ultrawide up to 32:9, with the HUD at the screen's edges or in the middle 4:3.
- Frame rates above 30, V-Sync on or off, field of view, draw distance.
- Direct3D 12 (recommended, the default) or Vulkan (experimental).
- DLSS (NVIDIA RTX, with a choice of DLSS model) or FSR upscaling (Direct3D 12; frame generation too, experimental, on the launcher's Graphics page), MSAA, SMAA, anisotropic filtering up to
  16x, sharpening, colour looks, HDR.
- An optional AI upscaler for the menus, HUD and text (Real-ESRGAN, downloaded only if you turn it on).
- Low latency: NVIDIA Reflex or AMD Anti-Lag 2.
- Presets: Original (the console's picture: 4:3, 30 frames a second), Balanced, High, Ultra, or "For this PC".

**Controls**
- Xbox, PlayStation 4 and 5 and Switch Pro controllers, in the game and the launcher, with each controller's own
  button pictures (Kenney's Input Prompts, drawn sharp from their vector versions).
- The eight action buttons (A, B, X, Y, the bumpers and the triggers) can be changed; DualSense adaptive triggers and Xbox impulse triggers (off by default).
- Keyboard and mouse with every key changeable, including roll; the keyboard can be player 2 for split screen.
- Flight sticks and HOTAS.
- Tilt steering on a DualSense, DualShock 4, Switch Pro or Joy-Con (experimental).

**Sound and more**
- 5.1 surround (experimental), or stereo.
- Colour-blind help for red-, green- or blue-weak colour vision.
- Alt+Enter switches between a window and the screen while you play.
- "Add to Steam" puts the game in your Steam library.

**Playing together**
- System link over the internet with no server and no account: Host gives a join code, friends Join with it.
- The router's ports are opened (UPnP) only for a game started that way, and closed when it ends normally.
- Japanese and US copies can play together.

**Languages**
- The launcher and the in-game menu in English, Japanese, French, German, Spanish (Spain and Latin America),
  Italian, Brazilian Portuguese, Polish, Russian, Simplified and Traditional Chinese, Korean and Turkish.
- The game's own English, French, German, Korean and Traditional Chinese text (both discs), Japanese (Japanese disc),
  and its French and German voices.
- The game's text translated into Spanish, Latin American Spanish, Italian, Brazilian Portuguese, Polish, Russian
  and Turkish for this project (by machine; please report mistakes).

**More**
- A launcher in the in-game menu's look (SDL3 and Dear ImGui, as Athelas and COGBox), on five pages: Display,
  Graphics, Controls, System link (with Online play) and More. It starts on the disc you give it.
- Mods and texture packs, put together in memory: your game files are never changed.
- Fixed: a freeze as a mission starts.
- Gameplay switches for single player: the game's own cheats and how much damage planes take; slow
  motion, and (in the in-game menu) money and upgrade tokens.
- The in-game menu (F10, or Back + Start) for most settings while you play.
- Updates from the launcher: it looks at start and offers a newer release, checked against its published checksum;
  your settings, saves and game files are kept, and an update stopped part way is undone at the next start.
- "Report a problem" makes one zip with the logs, with your names and addresses taken out.

## Known issues and untested

- The Steam Deck and Linux (Proton) setup is prepared but not yet tested on a real Deck. Under Proton, DLSS, Reflex
  and Anti-Lag 2 aren't available: choose FSR.
- Split screen (several controllers, or the keyboard as player 2) is not yet tested.
- On the keyboard, the right stick click (for stunts) has no key at first: set one on the Controls page
  ("Stunts: right stick click").
- The Switch Pro controller's buttons in the launcher follow published reports, not yet a test on a real pad.
- Vulkan has no upscalers or frame generation (Direct3D 12 only), and some shiny metal floors look too bright on it:
  use Direct3D 12 (the default) for now.
- In the game's own menus the controller buttons look softer than in play: the game paints them into its 640x480
  menu pictures itself.
- The Spanish, Latin American Spanish, Italian, Brazilian Portuguese, Polish, Russian and Turkish game text was
  made by machine and not yet checked by native speakers.
- The game's own Korean and Chinese text, and its French and German on the US disc, are not yet tested in play.
- The in-game menu takes its Japanese, Chinese and Korean letters from Windows' fonts; under Proton these may be
  missing (shown as boxes).
- On a Mac, CrossOver should run it, but it is not tested.

## Checksum

The `.sha256` file beside the download holds the archive's SHA-256; the launcher's updater checks it the same way.

## Thanks

Built on the XboxXBE-Recomp SDK by TGP482. Thanks to sp00nznet for the public Crimson Skies analysis, and to the
xemu, Cxbx-Reloaded and XbSymbolDatabase projects. This product uses NVIDIA DLSS and AMD FSR. Button pictures by
Kenney.

Crimson Skies is a trademark of Microsoft. This is an unaffiliated fan preservation project: no game files are
included.
