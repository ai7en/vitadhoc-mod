Retro Adhoc 2.0.4.1 is the first release of this fork of [VitAdhoc](https://github.com/CBOC-Vita-Lab/vitadhoc), built on VitAdhoc 2.0.4.

**Install:** install `RetroAdhoc.vpk` with VitaShell. Unsafe homebrew must be enabled (HENkaku Settings). It is a separate app (`RADH00001`, data in `ux0:data/RetroAdhoc`) and does not replace VitAdhoc.

**Not yet confirmed on a console:** the in-app update and the GPU looks. Please report problems with `ux0:data/RetroAdhoc/log.txt`.

## New

- **Settings > About > Check for updates**: a newer release can be downloaded and installed from inside the app. Saves and settings stay.
- **Settings > Video > GPU look**: LCD, LCD RGB, LCD worn, CRT, CRT soft. Needs `ur0:data/libshacccg.suprx` and Image quality Off.
- **Home screen**: tab icons, larger game tiles; L / R switch consoles, Triangle scrapes the selected game.
- **Your own shaders**: copy them to `ux0:data/RetroAdhoc/shaders`, then step past "CRT soft" in the GPU look row. Taken: RetroArch Cg shaders of one pass (`.cg`, and `.cgp` presets with `shaders = 1`), loose or as a `.zip`. Not taken: GLSL (`.glsl`), presets of several passes, lookup textures. A shader that is too heavy switches itself off; one that crashed the app is off at the next start.

## Changed

- **ScreenScraper** works without extra setup (Triangle on a game). Your own ScreenScraper account is optional and raises the limits: Settings > Library > ScreenScraper.
- Everything new in VitAdhoc 2.0.3 and 2.0.4 is included.
