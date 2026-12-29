# User cores (first stage)

A core module is a `.suprx` made from a libretro core's Vita static library.
The test app **Retro Adhoc Core Test** (`RADC00001`) loads modules and runs
them. It is separate from Retro Adhoc until modules are proven on the console.

RetroArch's own Vita cores (`*.self`) and cores for other machines cannot be
used: they are whole programs or other formats.

## On the Vita

| Path under `ux0:data/RetroAdhoc/cores/` | What goes there |
| --- | --- |
| `<name>.suprx` | your core modules |
| `roms/<name>/` | games of that core (not zipped) |
| `system/` | BIOS files |
| `saves/` | battery saves (`.srm`) |
| `log.txt` | the last run's log |

Unsafe homebrew has to be allowed (HENkaku settings). Cross: B, Circle: A.
START + SELECT leaves the game.

## Building a module

```
# in the core's source tree
make -f Makefile.libretro platform=vita
# here
make -C usercores/module NAME=mycore CORE_LIB=/path/mycore_libretro_vita.a
```

A static build often leaves out `libretro-common` because RetroArch provides
it. When the link reports missing `filestream_*`, `path_*` or similar, pass
those sources in `EXTRA_SRCS` and their headers in `EXTRA_INC`. For a C++ core
pass `LD_DRIVER=arm-vita-eabi-g++`. `HEAP_MB` (default 64) is the module's
heap.

A core keeps its own licence. Check it before passing a module on.

## Not there yet

Save states, settings of a core, zipped games, hardware-rendered (OpenGL)
cores, cores with threads of their own (untested), and the entry in Retro
Adhoc's game list.

## The clean build

`make -C gpsp/vita vpk CLEAN_BUILD=1` (the workflow *Retro Adhoc clean build*)
makes Retro Adhoc without Snes9x and Genesis Plus GX (non-commercial licences)
and without Gambatte (GPL-2.0 only). GBA, Game Boy (TGB Dual), NES and
WonderSwan stay; SNES and Sega games do not start. What is left is
GPL-2.0-or-later, so GPL-3.0 shaders of your own can be used with it. Its
in-app update looks for `RetroAdhoc-clean.vpk` in a release.
