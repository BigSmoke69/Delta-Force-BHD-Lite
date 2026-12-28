# Delta Force BHD Lite

Delta Force: Black Hawk Down (2003) as it was, with sharp menus and settings for today's screens.

![The main menu](screenshots/main-menu.jpg)

## Download

Go to **Releases** on the right side of this page and download `Delta-Force-BHD-Lite-1.1.zip`.

You need the game itself. Lite is made for the Steam version (1.5.0.5) on Windows 10 and 11.

## How to play

1. Unpack the whole zip. `Delta Force BHD Lite.exe`, `Menus.pff` and the folder `Mod` have to stay together.
2. Start `Delta Force BHD Lite.exe`. It finds the Steam version by itself. If your game is somewhere else, click **Change folder** and choose `dfbhd.exe`.
3. Choose your settings on the **Graphics** page, or leave them as they are.
4. Click **Play**.

![The launcher](screenshots/launcher.jpg)

## What you get

- Sharp menus, letters and loading screens
- A new pause menu, with save, load and options
- Any resolution, borderless, fullscreen or in a window
- Field of view from 60 to 120
- An optional frame limit
- All quality settings of the game in one place
- An optional larger view distance (off to start with)

The game itself looks and plays as it did in 2003: no new graphics, plants, textures or weapons. It's single player only, so the multiplayer button is gone.

| Settings | Options in the game |
| --- | --- |
| ![Settings](screenshots/settings.jpg) | ![Options](screenshots/options.jpg) |

| Pause menu | In the game |
| --- | --- |
| ![Pause menu](screenshots/pause-menu.jpg) | ![In the game](screenshots/in-game.jpg) |

## What it changes in your game folder

| File | What it is |
| --- | --- |
| `d3d8.dll` | The mod, a copy of `Mod\d3d8.dll`. The game loads it when it starts |
| `exp4.pff` | The menus, a copy of `Menus.pff` |
| `bhdmod.ini`, `bhdmod.log` | The settings and a log |
| `_VIDTEST.TXT` | Skips the old video card test of the game |
| `dfv.cfg` | The game's own settings file. The old one is kept as `dfv.cfg.before-launcher` |

The other files of the game stay as they are.

**Remove it:** open the Graphics page and click **Undo everything and remove the mod**.

## Good to know

- Windows can warn that it doesn't know the program, because it isn't signed.
- Another mod that brings its own `dinput8.dll` can change the resolution too. The launcher tells you and offers to switch it off. Nothing gets deleted.
- If the game doesn't start, look in `bhdmod.log` in your game folder. Please add that file when you report a problem.
- Not tested with the Team Sabre missions yet.

## My virus scanner complains

A few scanners can call the launcher or the mod suspicious. In version 1.0 that was 5 of the 68 scanners on VirusTotal. The others, such as Microsoft, Kaspersky, ESET, Bitdefender and Malwarebytes, found nothing.

Why it can happen: the program is new, it isn't signed, and the mod changes the game in memory while it starts. Many game mods work like that, but some malware does too.

What it does: it looks up where Steam is, copies its files to the game folder, saves your settings and starts the game. It doesn't use the internet. You can read all the code here and build it yourself. If you don't trust it, don't use it.

## Building it yourself

- **Launcher:** run `source/launcher/build.bat` on Windows. It uses the C# compiler that comes with Windows, and puts the mod (`bhdmod.dll`) next to the launcher as `Mod\d3d8.dll`. You also need `Menus.pff` from the release.
- **Mod:** run `source/mod/build.sh` with 32-bit mingw-w64, then copy `d3d8.dll` to `source/launcher/bhdmod.dll`.

The `gfx` folder holds new graphics for a bigger version of this project. They stay switched off in Lite.

## Credits

This is a fan project. It isn't made or approved by the makers or owners of Delta Force: Black Hawk Down. The game, its name and its original art belong to their owners. The menu pictures are based on the game's own art and were made sharper with AI.
