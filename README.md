# VD Suite

Everything for the Roblox game Violence District in one app: brighter maps, map callouts and a 1v1 timer. It draws over the game and only reads the screen. It doesn't change the game.

## [Download for Windows](https://github.com/asnreal/VD-Suite/releases/latest/download/VD-Suite-Setup.exe)

Every version is on the [releases page](https://github.com/asnreal/VD-Suite/releases).

## What's in it

- **VD Shaders**: makes dark and foggy maps easier to see, with a preset for each map.
- **VD Callouts**: the map's callouts in a window over the game.
- **Map detection**: when a round starts, it reads the map's name from the game and switches the callouts and the preset to it.
- **VD 1v1s**: times chases in 1v1s from the survivor's portrait.

## How to install

1. Click **Download for Windows** above and open `VD-Suite-Setup.exe`.
2. If Windows warns you, click **More info**, then **Run anyway**. Setup isn't code-signed.
3. Click **Install**, then **Open**.

To remove it, open Windows' **Settings > Apps > Installed apps** and uninstall **VD Suite**.

## How to use

1. Start VD Suite, then the game in windowed or borderless mode.
2. Press **Home** in the game for the menu.

The menu has **Callouts** and **1v1 Timer** buttons next to **Hold to compare**: click one to turn it on or off. **Settings > General** has the same switches, and **Detect the map** too.

### Callouts

- When a round starts, the callouts switch to the map by themselves.
- Ashwood Farm and Mercy Hospital Rooftop have more than one version. When one of them starts, click its number under the map. If you don't pick one within 15 seconds, it stays on the usual version.
- Drag the window to move it. Scroll over it to make it more or less see-through.
- **‹ ›** switch maps, **− +** change the size, and **×** hides the callouts.
- **⋯** adds your own pictures. **Add a map…** adds a new map, named after the picture's file, so name it as the game's banner writes it, such as `Haddonfield.png`, and detection finds it too. **Add a version of…** adds another version of the map you're on, which then shows in the picker. Pictures you added can be removed from the same menu.

### 1v1 timer

1. In a match, click **Area** on the timer and drag a box around the survivor's portrait in the bottom left.
2. Press **F6** to start. It stops by itself when the survivor goes down.
3. Press **F6** for the next round, or **F7** to reset.

It's [VD 1v1 Timer](https://github.com/asnreal/VD-1v1-Timer), packaged in. Its README explains everything it shows.

### Shortcuts

| Key | Does |
|---|---|
| Home | Opens or closes the menu |
| Ctrl+PageUp, Ctrl+PageDown | Switch presets |
| Ctrl+Shift+Left, Ctrl+Shift+Right | Switch the callouts' map |
| Ctrl+F7 | Hold to see the game without effects |
| F6, F7, F8 | The 1v1 timer's start, reset and chase keys |

Change them in **Settings > Shortcuts**, or the timer's in its **⚙**.

VD Suite tells you when a newer version is out: **Messages** in its window shows it with a **Download** button. Turn this off with **Check for updates** in **Settings > General**.

Some tournaments don't allow visual filters or tools like these, so check the rules first.

## The apps on their own

- [VD Shaders](https://github.com/asnreal/VD-Shaders): just the effects
- [VD 1v1 Timer](https://github.com/asnreal/VD-1v1-Timer): just the timer
- [ImageOverlay](https://github.com/asnreal/ImageOverlay): just the callouts, without map detection

Don't run VD Suite and VD Shaders at the same time. VD Suite tells you if VD Shaders is open.

## Building

`build.ps1` builds the app, the timer and Setup into `dist`. It needs Visual Studio 2022 Build Tools with C++, CMake, and Python with the packages in `vd1v1s/requirements.txt` and PyInstaller.

## Credits

The effects part is a small, modified version of [Unishade](https://github.com/OMouta/Unishade) by OMouta, under the [MIT license](LICENSE-Unishade.txt), which still applies to those parts. It isn't made or supported by the Unishade project. The effects are by their own authors, listed in [package/licenses](package/licenses/README.txt).

## License

VD Suite is free to use, but you may not republish or redistribute it. Share the link to this page instead. See [LICENSE](LICENSE) for the details. Unishade's parts and the effects keep their own licenses.
