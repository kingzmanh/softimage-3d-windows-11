# Softimage|3D 3.7 on Windows 11

Softimage|3D 3.7 for Windows NT (1997), the 3D animation package behind many
1990s films and games, running natively on Windows 11: full screen with a normal
title bar, all toolbars drawn, every module (Model, Motion, Actor, Matter, Tools)
laid out for your screen, and the Windows clipboard in its text fields.

No Softimage files are included: you supply your own Softimage|3D 3.7 NT
installation, with its own licence.

![Softimage|3D 3.7 full screen on Windows 11](docs/softimage3d.png)

## What it fixes

On modern Windows the original program starts at a fixed small size, its toolbars
stay black, menus open in the wrong place and the views don't fill the window.
This project adds a small layer (`version.dll`, loaded by `soft.exe`) and a
launcher:

- **Full screen layout:** Softimage's UI fills a maximised window with a title bar
  (minimise / maximise / close). Its built-in 1280×1024 / 1600×1200 layouts are
  stretched to your real resolution; the perspective view keeps the right shape.
- **Toolbars and menus:** drawn and placed correctly (Softimage assumed its window
  sits at the top-left corner of the screen).
- **Clipboard:** Ctrl+C, Ctrl+V, Ctrl+X and Ctrl+A work in Softimage's text fields
  and share text with other Windows programs.
- **OpenGL:** Microsoft's software OpenGL like Windows XP used (default), or your
  graphics card.
- **Start-up:** the launcher does what the original `SISOFT.BAT` and the licence
  service did: sets Softimage's environment, starts its own FLEXlm licence manager
  hidden (local only, nothing online) and stops it when you quit.

The licence check itself is unchanged: Softimage needs its own valid licence file.

## Install

Copy the whole `SOFT3D_3.7` folder from the Windows NT/2000/XP computer (or
virtual machine) where Softimage|3D 3.7 is installed, then run
`Softimage3D-Win11-Setup.exe` and point it at that folder.

Setup copies it to `C:\SOFT3D_3.7` (the path Softimage's own files use; it can be
somewhere else, then the launcher links `C:\SOFT3D_3.7` to it) and adds the
Windows 11 layer. Start **Softimage 3D** from the Start menu or the desktop; the
launcher and its shortcuts show Softimage's own icon, taken from your `soft.exe`
during setup.

Your scenes and settings go to `C:\SOFT3D_3.7\home`. Uninstalling removes what
setup copied but leaves `home`.

## Settings

`C:\SOFT3D_3.7\3D\bin\si3dhk.ini`:

| Key | Values |
|---|---|
| `[Display] Mode` | `fill` (default): maximised window, UI fills it. `1024x768`, `1280x1024` or `1600x1200`: a window of exactly that size |
| `[Display] Renderer` | `software` (default): Microsoft OpenGL. `gpu`: graphics card |
| `[Debug] Log` | `1` writes `si3dhk.log` |

## Build

Needs MSYS2 with the 32-bit MinGW toolchain (`C:\msys64\mingw32`), Python 3 and,
for the installer, Inno Setup 6.

```
python build.py            # build\version.dll, build\Softimage 3D.exe
python build.py installer  # + installer\Output\Softimage3D-Win11-Setup.exe
```

`src/si3dhk.c` is the layer: it forwards the real `version.dll`, patches
`soft.exe`'s imports (window coordinates, OpenGL, input) and a few layout values
in memory at start-up. `src/launcher.c` is `Softimage 3D.exe`.

## Credits

Softimage|3D © Softimage Inc. / Microsoft / Avid / Autodesk. This project contains
none of Softimage's code or data.
