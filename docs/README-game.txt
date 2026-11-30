SKYROAD - CRIMSON SKIES: HIGH ROAD TO REVENGE FOR PC (static recompilation)
==========================================================================

A native PC port of the original Xbox game, made from the game's own code. No emulator.
By Shagg, with Claude (Anthropic). This project's own code is free and open source (MIT licence):
https://github.com/Shagg88/SkyRoad

You need your own copy of the game. Nothing from the game is included here.


1. GETTING STARTED
------------------
1. Unpack this folder anywhere you like (not inside Program Files).
2. Start CrimsonSkiesLauncher.exe.
3. Drag your disc's folder, or its disc image (.iso), onto the launcher's window. The launcher sees which disc it
   is and copies it into the right folder. Your original is not changed.
   Or copy the disc's files yourself:
     game-jp   the Japanese disc. The newest version of the game, with Japanese too.
     game-us   the US disc, or the European disc (the same version).
4. Pick your settings and press PLAY.

Always start the game with CrimsonSkiesLauncher.exe. Started on its own, the game asks for the launcher and closes.

What your PC needs:
- Windows 10 or 11 (64-bit), or Linux / Steam Deck with Proton (see section 7).
- A graphics card with Direct3D 12 or Vulkan 1.2.
- A processor with SSE4.2: Intel Core i3/i5/i7 or newer (2008 on), AMD from 2011 (not Phenom II or Athlon II).
- For the AI upscaler only: Microsoft's Visual C++ runtime. Most PCs have it; if not, the launcher offers
  Microsoft's download.


2. THE LAUNCHER
---------------
Point at any setting to see what it does. Press Save to keep your settings, PLAY to start.
The launcher works with a controller: the D-pad or left stick moves, the bottom button (A, Cross) chooses, the
right button (B, Circle) goes back, the bumpers change page.

DISPLAY
  Game version (it starts on the disc you gave it), Language (the launcher's and, where possible, the game's),
  Aspect ratio, Resolution, Display mode (window, borderless, full screen), V-Sync, Frame rate, Field of view, Draw
  distance, Cutscene display, Frame rate counter, Low latency (NVIDIA Reflex or AMD Anti-Lag 2), HUD on wide
  screens.
  Presets: Original (the console's picture: 4:3, 30 frames a second, no smoothing), Balanced, High, Ultra, or
  "For this PC" (picked from your graphics card and screen).
  Sound: stereo or 5.1 surround (experimental). Cutscenes: movie subtitles, sharper cutscenes. Window: skip intro
  films, pause or mute when in the background.

GRAPHICS
  Render scale, Anti-aliasing (MSAA), SMAA edge smoothing, Anisotropic filtering, Texture detail, Graphics API
  (Direct3D 12 or Vulkan), Upscaler (DLSS on NVIDIA RTX cards, or FSR), its quality,
  the DLSS model and Frame generation.
  Picture: brightness, colour look and its strength, colour-blind help, sharpening, smooth menus and HUD, HDR (for
  HDR screens with Windows HDR on), the sharper AI HUD and text.

CONTROLS
  - Controller: what each button does, each shown with its picture and its name on your controller; Button
    pictures (Automatic, the game's own, Xbox, PlayStation or Nintendo), vibration, stick and trigger dead zones,
    DualSense adaptive triggers and Xbox impulse triggers (both off by default), Tilt to steer and its range
    (controllers with motion sensors; Back + left stick click centres it; experimental), Controller works in the
    background.
  - Flight stick: which player it is, and which axis steers, rolls and throttles.
  - Keyboard and mouse: turn it on, mouse sensitivity, invert mouse up/down, mouse in the menus, which player
    the keyboard is (player 2 for split screen), and every key. Click a row, then press the new key or mouse
    button; click the row again for the left mouse button. Mouse buttons: Mouse1 left, Mouse2 right, Mouse3
    middle.

SYSTEM LINK
  Players on your network or a VPN, Host upload (for hosting over the internet), Play with the US version, and
  Online play (see section 4).

MORE
  Gameplay switches (single player only: Invincible, Super guns, All planes, Ultra Hard difficulty, damage your
  plane takes, damage the other planes take, Slow motion; in the in-game menu also Add $5,000 and Add 10 upgrade
  tokens), Fast forward speed, Save game textures (for making texture packs), Mods, Back up saves, Restore saves,
  Report a problem, Open logs, What's new, Check for updates, Check this PC, Desktop shortcut, Add to Steam (close
  Steam first), Clear shaders, and whether to check for updates at start.


3. PLAYING
----------
Default controls (change them on the Controls page):

  What it does                 Controller               Keyboard and mouse
  Steer                        left stick               W A S D (hold Left Alt to steer gently)
  Roll                         right stick left/right   Z / C
  Right stick up / down        right stick              R / F
  Stunts                       right stick click + a    no key at first: set "Stunts: right stick click"
                               direction                on the Controls page
  Use / accept                 A                        Enter, or the left mouse button
  Brake                        B                        Left Ctrl, or Backspace
  Steal a plane                X                        Q
  Turbo boost                  Y                        the right mouse button
  Fire secondary weapon        left trigger             Left Shift (the mouse steers while it is held)
  Fire guns                    right trigger            Space, or the middle mouse button
  Camera lock                  right bumper             E
  Broadcast (online)           left bumper              Tab
  View / menus                 D-pad                    the arrow keys
  Pause menu                   Start                    Esc
  Back                         Back                     the key under Esc (`)
  Left stick click             left stick click         F5

While playing:
  F10, or Back + Start on a controller    the in-game menu (most settings, changed while you play)
  \  (above Enter on a US keyboard)        a screenshot, in the Screenshots folder
  [                                       sharpening off and on, to compare (when Sharpening is on)
  ]                                       the next colour look
  F9 (hold)                               fast forward
  Alt+Enter                               a window and back to the screen
  F8 / F7                                 texture packs off and on / a pair of screenshots with and without them


4. ONLINE PLAY (no server, no account, free)
--------------------------------------------
On the launcher, open the System link page: Online play is at the bottom.
- Host: shows your join code (like ABCD-EFGH). Give it to your friends, then start the game and host a system link
  game.
- Join: type a friend's code, then start the game and look for system link games.
- If a friend can't see your game, swap codes both ways: the host also types the friend's code.
- Test connection: says how your router passes the game's traffic and what to do if it doesn't.
- "Open ports on my router automatically" (on by default): for a game started with Host or Join, the game asks
  your router to let your friends in (UPnP), and closes it again when the game ends normally (after a crash the
  router closes it within 2 hours). Single player opens nothing.
- If your router won't do it: open UDP ports 1000-1003 and 1016-1019 to your PC, or use a VPN such as Radmin VPN
  or ZeroTier and put your friends' VPN addresses on the System link page.
- Your join code is your internet address written as letters. Give it only to people you play with.
- Japanese and US copies can play together: tick "Play with the US version" on the System link page with the Japanese
  copy.
- Mods: a friend whose mods differ from the host's is warned before joining.


5. CONTROLLERS
--------------
- Xbox, PlayStation 4 and 5 and Switch Pro controllers work as they are, in the game and in the launcher.
- PS3 controllers on Windows need a driver first: the free DsHidMini (its DualShock 4 mode shows PlayStation
  buttons), or start the game from Steam with Steam Input on. On a Steam Deck or Linux they work as they are.
- Up to four controllers. The keyboard can be player 2 for split screen.
- Flight sticks and HOTAS: set them up on the Controls page (Flight stick).


6. MODS AND TEXTURE PACKS
-------------------------
- On the More page: "Add a mod (.zip)", tick the ones to use, and set their order (a lower one wins).
- A mod is laid out like the game's files. A folder named as one of the game's zips (data.zip\...) holds files
  for inside that zip.
- Mods are put together in memory as the game reads: your game files are never changed, and programs in a mod are
  never run.
- A mod can have a mod.ini ([Mod] with Name, Version, Author, Description, Requires, Enabled).
- "Save game textures" saves every picture the game uses as a PNG in textures\dump, for making texture packs.


7. STEAM DECK AND LINUX (PROTON)
--------------------------------
Prepared for Proton but not yet tested on a real Deck: reports are welcome.
1. Unpack this folder in your home folder and put your game in game-jp or game-us, as on Windows.
2. In Steam (desktop mode on a Deck): Games > Add a Non-Steam Game, and pick CrimsonSkiesLauncher.exe.
3. In its Properties > Compatibility, tick "Force the use of a specific Steam Play compatibility tool" and pick
   Proton Experimental (or Proton 9 or newer). No launch options are needed.
4. Start it from Steam. The first start takes a little longer.
Tips: Resolution "1280 x 800 (Steam Deck)"; frame rates of 40 and 45 are offered; Steam + X opens the Deck's
keyboard for typing a join code. Under Proton, DLSS, Reflex and Anti-Lag 2 aren't available (choose FSR).
The in-game menu takes its Japanese, Chinese and Korean letters from Windows' fonts, which Proton may not have
(they show as boxes).


8. IF SOMETHING GOES WRONG
--------------------------
- The picture looks wrong after a graphics driver update: More > Clear shaders.
- The game closes or crashes: the launcher comes back and says how. More > Report a problem makes one zip with the
  logs (your user and PC names and addresses are taken out) to attach to a report on the GitHub page.
- The game won't start: More > Check this PC.
- Your saves: More > Back up saves / Restore saves. Updates never touch them.


9. UPDATES
----------
The launcher asks the GitHub page for a newer version when it starts (nothing about you is sent) and offers it:
Update installs it and opens the launcher again. If an update stops part way, the launcher puts the old files back
the next time it starts. Your settings, saves and game files are kept; replaced files are moved to
_old-files. A download is checked against its published checksum. To turn the check off: "Check for updates at
start" on the More page (check_updates under [launcher] in settings.toml).
Started from RecompLauncher, the launcher doesn't check: RecompLauncher keeps the game up to date.


10. LICENCES AND CREDITS
------------------------
This project's own code: MIT licence (LICENSE). Everything else is under its own licence: THIRD_PARTY.txt and the
licenses folder.

This product uses NVIDIA DLSS. NVIDIA, NVIDIA RTX, GeForce RTX and DLSS are trademarks and/or registered
trademarks of NVIDIA Corporation in the U.S. and other countries. AMD FidelityFX Super Resolution (FSR) is by AMD.
Button pictures by Kenney (kenney.nl). Built on the XboxXBE-Recomp SDK by TGP482.

The Spanish, Latin American Spanish, Italian, Brazilian Portuguese, Polish, Russian and Turkish translations were
made by machine (Claude) and are not yet checked by native speakers: please report mistakes.

Crimson Skies is a trademark of Microsoft. This is an unaffiliated fan preservation project.
