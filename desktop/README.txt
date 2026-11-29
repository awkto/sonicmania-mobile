Mania Mobile - desktop build (Windows / Linux)
https://github.com/awkto/sonicmania-mobile

You need your own copy of Sonic Mania. This download contains no game assets.

1. Copy Data.rsdk from your copy of the game (Steam: the Sonic Mania install folder)
   into this folder, next to the SonicMania program.
2. Run SonicMania (SonicMania.exe on Windows, ./SonicMania on Linux).

Plus content (Encore Mode, Mighty & Ray) is off by default. If you own Sonic Mania Plus,
open Settings.ini and set plusContent=y. This needs Data.rsdk from v1.06 or later.

Keyboard: arrow keys move, A / S / D = jump, Enter = start.
Extras (same as the web version; the window title shows the current settings):
  Z          zoom out (3 levels, applies in levels straight away)
  W          switch the screen between 16:9 and 4:3
  L          loose camera (the view follows Sonic less tightly up and down)
  Tab or F   hold to fast-forward
  Alt+Enter  fullscreen
Game controllers work too. Keys, window size and fullscreen are in Settings.ini
(the game adds every option to it the first time you change a setting in-game).

Linux: needs SDL2, libogg and libtheora, e.g. on Debian/Ubuntu:
  sudo apt install libsdl2-2.0-0 libogg0 libtheora0

Saves, Settings.ini and logs are kept in this folder.

Licences: the game and engine code is from the Sonic Mania and RSDKv5 decompilations
(non-commercial, see LICENSE.md and LICENSE-RSDKv5.md). Fork-specific code is MIT (LICENSE-MIT).
