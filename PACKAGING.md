# Launcher packages

The [nightly build](https://github.com/OpenBHD/OpenBHD-Launcher/actions/workflows/nightly.yml) produces these files for x86-64. Extract the workflow artifact first. The packages contain the launcher. The OpenBHD client, dedicated server, editor and original game data are separate.

| File | Use |
| --- | --- |
| `OpenBHD-Portable-x64.zip` | Run on Windows without installing |
| `OpenBHD-Setup-x64.exe` | Install on Windows for the current user |
| `OpenBHD-Launcher-x86_64.AppImage` | Run on Linux with FUSE 3 |
| `org.openbhd.Launcher.flatpak` | Install on Linux with a separate application sandbox |

On Linux, run `sha256sum -c SHA256SUMS` in the extracted folder. On Windows, compare the result of `Get-FileHash .\OpenBHD-Setup-x64.exe` with the corresponding checksum. Windows binaries have no Authenticode signature. [Verify the nightly provenance](README.md#verify-a-nightly) before opening a package.

## Windows

Extract the entire portable archive and start `OpenBHD.exe`. Keep `Borderless.exe` next to it. If you prefer a Start menu entry, run the installer instead. It installs in `%LOCALAPPDATA%\Programs\OpenBHD-Launcher` without requesting administrator access. Remove it from Installed apps. The uninstaller leaves game files and saves alone.

Place the built `OpenBHD` and `OpenBHD-Server` folders alongside `OpenBHD-Launcher`. For other layouts set `OPENBHD_ROOT` and `OPENBHD_SERVER` to their absolute locations.

## AppImage

The nightly build targets Ubuntu 26.04 with the standard desktop libraries. Install `fuse3` and a compatible font such as Liberation Sans. Place the AppImage beside the `OpenBHD` and `OpenBHD-Server` directories.

```sh
chmod +x OpenBHD-Launcher-x86_64.AppImage
./OpenBHD-Launcher-x86_64.AppImage
```

The image uses the static [Type 2 runtime](https://github.com/AppImage/type2-runtime/releases/tag/20251108). If mounting is unavailable, add `--appimage-extract-and-run`. Use Wine for the optional bundled Windows launcher. Native gameplay uses the Linux client.

## Flatpak

Install Flatpak and configure Flathub for the current user. Then run

```sh
flatpak install --user flathub org.freedesktop.Platform//26.08
flatpak install --user --bundle org.openbhd.Launcher.flatpak
flatpak run org.openbhd.Launcher
```

Put a built Linux client in `~/.var/app/org.openbhd.Launcher/data/OpenBHD/dist/native`, including `BHD64` and `finishes.bin`. Select the game directory with Browse. If your desktop portal cannot grant access to that folder, explicitly share just the necessary directories. For example, if your client is already in `~/Games/OpenBHD` and game data is in `~/Games/BHD`, use

```sh
flatpak run --filesystem="$HOME/Games/BHD:ro" \
  --filesystem="$HOME/Games/OpenBHD:ro" \
  --env=OPENBHD_ROOT="$HOME/Games/OpenBHD" org.openbhd.Launcher
```

The sandbox shares the display, network, GPU and audio devices with native games. It cannot launch Wine or desktop tools installed outside the sandbox. Use the AppImage for host-side tools or retail mods.

## Build all packages

Build both [launchers](README.md) or use the [Docker export](DOCKER.md). Install packaging tools on Ubuntu 26.04.

```sh
sudo apt install ca-certificates curl file flatpak ostree zip unzip squashfs-tools nsis \
  desktop-file-utils libjson-c-dev pkg-config libxkbcommon0 libwayland-client0 \
  libwayland-cursor0 libx11-6 libfontconfig1 libfreetype6 libpng16-16t64
sh packaging/build.sh . /tmp/openbhd-packages
```

Replace `.` with the export directory if you used Docker. Use an empty destination. For offline builds, set `OPENBHD_RUNTIME` to the downloaded `runtime-x86_64`. Both paths verify its SHA-256 before execution.

Packaging checks the binary formats, desktop entry, ZIP integrity, AppImage startup, Flatpak import and final checksums. To test the Windows installer in a disposable profile, use `OpenBHD-Setup-x64.exe /S`, then run the installed `Uninstall.exe /S`.
