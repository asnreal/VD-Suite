<p align="center">
  <img src="assets/Unishade.png" width="104" alt="VD Suite's icon"/>
</p>

<h1 align="center">VD Suite</h1>

<p align="center">
  Shaders, map callouts and a 1v1 timer for the Roblox game <b>Violence District</b>, in one app.
</p>

<p align="center">
  <a href="https://github.com/asnreal/VD-Suite/releases/latest"><img src="https://img.shields.io/github/v/release/asnreal/VD-Suite?label=version&color=a8121f" alt="Latest version"/></a>
  <a href="https://github.com/asnreal/VD-Suite/releases"><img src="https://img.shields.io/github/downloads/asnreal/VD-Suite/total?color=a8121f" alt="Downloads"/></a>
  <img src="https://img.shields.io/badge/platform-Windows-a8121f" alt="Windows"/>
</p>

<p align="center">
  <a href="https://github.com/asnreal/VD-Suite/releases/latest/download/VD-Suite-Setup.exe"><img src="https://img.shields.io/badge/Download_for_Windows-a8121f?style=for-the-badge&logo=windows&logoColor=white" alt="Download for Windows" height="44"/></a>
  <br/><sub><a href="https://github.com/asnreal/VD-Suite/releases">All versions</a></sub>
</p>

> [!IMPORTANT]
> **THIS APP HAS BEEN PERMITTED BY THE MODERATION TEAM OF VIOLENCE DISTRICT**

It draws over the game and only reads the screen. It doesn't change the game.

<p align="center">
  <img src="docs/overview.jpg" alt="The 1v1 timer at the top left and the Ashwood Farm callouts at the top right, over the Violence District lobby"/>
  <br/><sub>The 1v1 timer and the callouts over the game</sub>
</p>

## What's in it

| | |
|---|---|
| 🌗 **VD Shaders** | Makes dark and foggy maps easier to see, with a preset for each map. |
| 🗺️ **VD Callouts** | The map's callouts in a window over the game. Add your own maps and versions of maps. |
| 🔍 **Map detection** | When a round starts, it reads the map's name from the game and switches the callouts and the preset to it. |
| ⏱️ **VD 1v1s** | Times chases in 1v1s from the survivor's portrait: in chase, off chase and after the first hit. |

## Before and after

<table>
  <tr>
    <td><img src="docs/effects-off.jpg" alt="The Bay Harbor without effects"/></td>
    <td><img src="docs/effects-on.jpg" alt="The Bay Harbor with effects"/></td>
  </tr>
  <tr>
    <td align="center">Effects off</td>
    <td align="center">Effects on</td>
  </tr>
</table>

## How to install

1. Click **[Download for Windows](https://github.com/asnreal/VD-Suite/releases/latest/download/VD-Suite-Setup.exe)** and open `VD-Suite-Setup.exe`.
2. If Windows warns you, click **More info**, then **Run anyway**. Setup isn't code-signed.
3. Click **Install**, then **Open**.

To remove it, open Windows' **Settings > Apps > Installed apps** and uninstall **VD Suite**.

## How to use

1. Start VD Suite, then the game in windowed or borderless mode.
2. Press **Home** in the game for the menu.

The menu has **Callouts** and **1v1 Timer** buttons next to **Hold to compare**: click one to turn it on or off. **Settings > General** has the same switches, and **Detect the map** too.

<details>
<summary><b>Callouts</b></summary>

- When a round starts, the callouts switch to the map by themselves.
- Ashwood Farm and Mercy Hospital Rooftop have more than one version. When one of them starts, click its number under the map. If you don't pick one within 15 seconds, it stays on the usual version.
- Drag the window to move it. Scroll over it to make it more or less see-through.
- **‹ ›** switch maps, **− +** change the size, and **×** hides the callouts.
- **⋯** adds your own pictures. **Add a map…** adds a new map, named after the picture's file, so name it as the game's banner writes it, such as `Haddonfield.png`, and detection finds it too. **Add a version of…** adds another version of the map you're on, which then shows in the picker. Pictures you added can be removed from the same menu.

</details>

<details>
<summary><b>1v1 timer</b></summary>

1. In a match, click **Area** on the timer and drag a box around the survivor's portrait in the bottom left.
2. Press **F6** to start. It stops by itself when the survivor goes down.
3. Press **F6** for the next round, or **F7** to reset.

It's [VD 1v1 Timer](https://github.com/asnreal/VD-1v1-Timer), packaged in. Its README explains everything it shows.

</details>

<details>
<summary><b>Shortcuts</b></summary>

| Key | Does |
|---|---|
| Home | Opens or closes the menu |
| Ctrl+PageUp, Ctrl+PageDown | Switch presets |
| Ctrl+Shift+Left, Ctrl+Shift+Right | Switch the callouts' map |
| Ctrl+F7 | Hold to see the game without effects |
| F6, F7, F8 | The 1v1 timer's start, reset and chase keys |

Change them in **Settings > Shortcuts**, or the timer's in its **⚙**.

</details>

<details>
<summary><b>Updates</b></summary>

VD Suite tells you when a newer version is out: **Messages** in its window shows it with a **Download** button. Updating keeps your presets, settings and added maps. Turn this off with **Check for updates** in **Settings > General**.

</details>

Tournaments can have rules of their own, so check them before you compete.

## The apps on their own

| App | What it is |
|---|---|
| [VD Shaders](https://github.com/asnreal/VD-Shaders) | Just the effects |
| [VD 1v1 Timer](https://github.com/asnreal/VD-1v1-Timer) | Just the timer |
| [ImageOverlay](https://github.com/asnreal/ImageOverlay) | Just the callouts, without map detection |

Don't run VD Suite and VD Shaders at the same time. VD Suite tells you if VD Shaders is open.

## Credits

Made by **asnreal**.

The effects part is a small, modified version of [Unishade](https://github.com/OMouta/Unishade) by OMouta, under the [MIT license](LICENSE-Unishade.txt), which still applies to those parts. It isn't made or supported by the Unishade project. The effects are by their own authors, listed in [package/licenses](package/licenses/README.txt). [CREDITS.txt](CREDITS.txt) lists everything VD Suite is built with, and the app shows it in **Settings > About**.

## Building

`build.ps1` builds the app, the timer and Setup into `dist`. It needs Visual Studio 2022 Build Tools with C++, CMake, and Python with the packages in `vd1v1s/requirements.txt` and PyInstaller.

## License

VD Suite is free to use, but you may not republish or redistribute it. Share the link to this page instead. See [LICENSE](LICENSE) for the details. Unishade's parts and the effects keep their own licenses.
