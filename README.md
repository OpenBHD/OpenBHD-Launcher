# OpenBHD Launcher

[![Build and test](https://github.com/OpenBHD/OpenBHD-Launcher/actions/workflows/build.yml/badge.svg)](https://github.com/OpenBHD/OpenBHD-Launcher/actions/workflows/build.yml)
[![Nightly](https://github.com/OpenBHD/OpenBHD-Launcher/actions/workflows/nightly.yml/badge.svg)](https://github.com/OpenBHD/OpenBHD-Launcher/actions/workflows/nightly.yml)

A Linux and Windows launcher for *Delta Force: Black Hawk Down*, *Team Sabre* and [OpenBHD](https://github.com/OpenBHD/OpenBHD). You need an installed copy of the game.

![Launcher with the optional Vulkan renderer](screenshots/launcher.webp)

## Features

- Install verified releases of the launcher, game, mission editor and dedicated server.
- Start Classic or Enhanced, select a campaign mission and host or join native LAN co-op.
- Open the mission editor or dedicated server console from the same window.
- Manage loose retail mods in a separate game copy and find retail co-op hosts on the LAN.
- Use the Windows notification area or Linux desktop integration with X11 and Wayland.

[Contribute](CONTRIBUTING.md) · [Crash reports](CRASHES.md) · [Report a security issue](SECURITY.md)

## Updates

1. Install [GitHub CLI](https://cli.github.com/) with support for [release signatures](https://cli.github.com/manual/gh_release_verify-asset) and [build provenance](https://cli.github.com/manual/gh_attestation_verify). Use the standard Windows installation in Program Files or install `gh` in `/usr/bin` or `/usr/local/bin`.
2. Run `gh auth login` for github.com. The launcher uses your CLI login. Environment tokens and custom GitHub hosts are ignored.
3. Open **Updates** and select **Launcher**, **Game**, **Mission editor** or **Dedicated server**. Restart the launcher after updating it. Choose **Reinstall latest release** to repair a damaged copy.

Updates run only on request. Each component needs a stable, immutable GitHub release for your platform. Nightly builds and prereleases are excluded. If there is no eligible release yet, follow the build instructions below.

The launcher verifies the ZIP against the signed release and the exact repository, workflow, tag and commit. Each verified installation gets a new folder in `%LOCALAPPDATA%\OpenBHD\releases` on Windows or `$XDG_DATA_HOME/openbhd/releases` on Linux, normally `~/.local/share/openbhd/releases`. Failed updates leave the previous version active. Older files remain available until you remove them.

The original shortcut loads the newest installed launcher. Run the original binary with `--original-launcher` to skip that step. Explicit `OPENBHD_ROOT`, `OPENBHD_EDITOR` and `OPENBHD_SERVER` paths take priority over managed installations. Server bans and reports remain in `~/.openbhd-server`.

The game still needs an owned installation. The server console requires Python 3.10 or newer with Tk. The Linux client requires SDL 3.2 or newer. Use Flatpak to update the sandboxed launcher and install companions outside the sandbox. The in-app updater does not replace system packages, AppImages or Flatpaks.

## Docker and nightly builds

See [installation and packaging](PACKAGING.md) for AppImage, Flatpak, Windows portable and the Windows installer.

[Build with Docker](DOCKER.md) or download a [nightly build](https://github.com/OpenBHD/OpenBHD-Launcher/actions/workflows/nightly.yml). Sign in to GitHub, open the latest run with a successful **build** job and download the artifact.

The nightly job checks `master` daily. Changes to the build container or nightly workflow trigger an immediate check. A commit that already built successfully is skipped. Failed builds retry on the next check. Artifacts expire after 14 days.

### Verify a nightly

Choose a run where **build** and **attest** both succeeded. Extract the outer GitHub artifact ZIP into an empty directory. From there, use the [GitHub CLI](https://cli.github.com/manual/gh_attestation_verify) to verify SLSA build provenance for the checksum list and each package you intend to use. The workflow covers individual files inside the download. Leave the packages intact until verification succeeds.

```sh
gh attestation verify SHA256SUMS --repo OpenBHD/OpenBHD-Launcher
gh attestation verify OpenBHD-Launcher-x86_64.AppImage --repo OpenBHD/OpenBHD-Launcher
gh attestation verify org.openbhd.Launcher.flatpak --repo OpenBHD/OpenBHD-Launcher
gh attestation verify OpenBHD-Portable-x64.zip --repo OpenBHD/OpenBHD-Launcher
gh attestation verify OpenBHD-Setup-x64.exe --repo OpenBHD/OpenBHD-Launcher
```

Check that the workflow and commit match the run you selected. Stop if verification fails. On Linux, run `sha256sum -c SHA256SUMS` to check the complete set.

## Native Linux

![Native Linux launcher with mission selection](screenshots/linux.webp)

The C++ launcher draws its own controls and connects directly to Wayland or X11. Windows uses Win32. Both launchers work without Python or a GUI toolkit.

For a nightly build, follow the [AppImage or Flatpak instructions](PACKAGING.md#appimage). For a local build, keep `menu.png` and `openbhd.svg` alongside the executable.

To build from source on Ubuntu 26.04, run these commands in the launcher checkout.

```sh
sudo apt install g++ pkg-config libx11-dev libwayland-dev wayland-protocols libxkbcommon-dev \
  libfontconfig-dev libfreetype-dev libpng-dev libsystemd-dev libjson-c-dev libcurl4-openssl-dev fonts-liberation
sh build_linux.sh
./OpenBHD
```

Select the game folder. **Play Classic** and **Play Enhanced** open the main menu. Check **Start selected mission** to skip straight to the highlighted map, or double-click a mission for a quick Classic start. **Host co-op** starts a two to four player session. To join, enter the host's LAN IPv4 address and click **Join LAN**. Use matching builds on a trusted network.

Choose **Desktop** for fullscreen or select a window size. F11 switches between the two. **Mods** uses the same settings as the Windows launcher. **LAN servers** lists retail co-op sessions. To join, select a server, choose **Join retail** and finish in the game's LAN menu. The retail actions need Wine and a matching build of OpenBHD.exe. Native OpenBHD games use **Missions**.

Run `./OpenBHD --install` to register the desktop icon and application menu entry. Repeat after moving the folder. Use `./OpenBHD --remove` to unregister. Settings stay in `~/.config/openbhd/launcher.json`.

The launcher prefers Wayland when available. Use `--x11` or `--wayland` to choose a backend. **Browse** uses the desktop file chooser when available and a built-in folder list otherwise. **Hide to tray** requires a desktop with a status icon host. Restore from the tray or start the launcher again.

Use **Tab** to move between controls. **Up**, **Down**, **Page Up** and **Page Down** select missions. **Enter** activates the selection and **F5** refreshes the list. **Ctrl+A** and **Ctrl+V** work in text fields.

## Build the Windows launcher

On Ubuntu 26.04, run

```sh
sudo apt install git g++ libssl-dev g++-mingw-w64-x86-64-posix wine wine64
git clone https://github.com/OpenBHD/OpenBHD-Launcher.git
cd OpenBHD-Launcher
CXX=x86_64-w64-mingw32-g++-posix sh build.sh
```

For Vulkan support, build [OpenBHD Renderer](https://github.com/OpenBHD/OpenBHD-Renderer) separately and rebuild the launcher with its output folder.

```sh
BHD_DXVK="$PWD/../OpenBHD-Renderer/dist" CXX=x86_64-w64-mingw32-g++-posix sh build.sh
```

## Start

On Windows, open `OpenBHD.exe`. Use **Hide to tray** to keep it in the notification area. Restore it from the tray menu or launch it again. The editor runs as a native executable. For retail mods on Linux, build the Windows launcher and run `./OpenBHD --wine`. Select the original `dfbhd.exe` with **Browse**.

For development builds without managed updates, keep the following checkouts next to each other. Each companion needs its own build and dependencies.

| Folder | Purpose |
| --- | --- |
| OpenBHD-Launcher | Native launcher binaries and menu artwork |
| [OpenBHD](https://github.com/OpenBHD/OpenBHD) | Classic and enhanced 64-bit client |
| [OpenBHD-Editor](https://github.com/OpenBHD/OpenBHD-Editor) | Native mission editor |
| [OpenBHD-Server](https://github.com/OpenBHD/OpenBHD-Server) | Dedicated server and administration console |

For other layouts, set `OPENBHD_ROOT`, `OPENBHD_EDITOR` and `OPENBHD_SERVER` to the absolute paths of the respective checkouts. Windows users can set `OPENBHD_PY` to the full path of a trusted Python executable.

**Play Classic** and **Play Enhanced** start the 64-bit client. The optional Wine wrapper prefers an executable `OpenBHD/dist/native/BHD64` for both play buttons. If that file is absent or lacks execute permission, it uses `BHD64.exe` with Wine. The native Linux interface requires the Linux client for gameplay.

**Mission Editor** opens the selected mission on Linux. Windows and Wine open BH01. **Dedicated Server** opens the console with your selected installation. Configure and start hosting from there.

## Retail game

The left panel manages the original game. **Campaign Co-op** targets Team Sabre 1.4.0.20. Install it to a separate working copy with **Install Co-op**. Uncheck it to play normally. **LAN Servers** searches for retail co-op sessions over UDP port 17479. Finish joining from the game's LAN menu. Native OpenBHD multiplayer uses a different protocol.

To install a data mod, open **Mod Folder**, create a folder such as `Desert Maps/Files`, add loose data files and click **Refresh**. Click a row to enable or disable it. Avoid duplicate filenames. Executables, DLLs, links and nested folders are rejected. See [supported extensions](launcher/mods.hpp).

Allow 3 GB of free space for a modified session. Modified sessions keep their own settings and saves under `BHDMods`. If a session crashes, check any remaining `Run-` directory for unsaved profiles before removing it.

## Tests

Run `sh build_linux.sh --test` with `dbus-daemon` installed for launch commands, settings, retail mods, LAN discovery, tray integration and Wine dispatch. Run `sh build.sh --test` under Wine on a private display for the Windows tests. Neither suite needs game files.

The Linux menu uses the same procedural backdrop as Win32. To refresh it after changing `launcher/menu.hpp`, compile `tools/menu_art.cpp` with MinGW and link `gdi32`. Pipe the binary PPM directly into ImageMagick from Command Prompt with `menu_art.exe | magick ppm:- -resize 952x610 -strip -colors 256 PNG8:menu.png`. Copy only menu.png into the launcher source directory.

## Credits and legal notice

OpenBHD is an independent community project with no affiliation with or endorsement from the game's rights holders. Game names, trademarks and artwork belong to their respective owners. Supply your own game files and keep them out of contributions.

The helicopter drawing follows the [U.S. Army UH-60A three-view](https://commons.wikimedia.org/wiki/File:Sikorsky_UH-60A_Black_Hawk_3-view_line_drawing.png). The [MIT license](LICENSE) covers this project's code. Game content and third-party components retain their own licenses.

## Borderless window helper

For the original Land Warrior, Task Force Dagger or Black Hawk Down game, start one copy in windowed mode. Run `Borderless.exe` in a console. With Wine use `wine Borderless.exe` in the same prefix. Press Enter in the console to restore the original frame and placement.

The helper recognizes visible windows belonging to `dflw.exe`, `dftfd.exe` or `dfbhd.exe`. It fits the existing window to its monitor. Select a matching aspect ratio in the game first. The helper cannot convert an exclusive fullscreen session or change an internal rendering resolution. Its automated test checks window styles and restoration using a disposable window. Individual game builds still need verification.
