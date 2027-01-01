# Contributing to OpenBHD Launcher

## Pick an issue

Check [open issues](https://github.com/OpenBHD/OpenBHD-Launcher/issues) and [pull requests](https://github.com/OpenBHD/OpenBHD-Launcher/pulls) for related work. Comment on the issue before starting so others can coordinate. If nothing matches, [open a report](https://github.com/OpenBHD/OpenBHD-Launcher/issues/new/choose). Report security problems privately through [security advisories](https://github.com/OpenBHD/OpenBHD-Launcher/security/advisories/new).

## Submit a change

1. Create a branch from the latest `master` in your fork. Include the issue number in the branch name.
2. Keep the change focused. Record the operating system, display backend, package and launch target where relevant.
3. Open a pull request against `master`. Include the checks you ran and anything you could not verify. Use `Closes #123` for a complete fix or `Refs #123` for partial progress. Replace 123 with the issue number.

## Project checks

Pick one issue and describe how to reproduce it. Include the operating system, display backend and client type. Native OpenBHD and the original game have separate launch commands.

## Where to start

| Task | Files | Check |
| --- | --- | --- |
| Check paths containing spaces and non-ASCII text | `linux/core.cpp`, `linux/test_core.cpp` | Inspect the exact argument vector for play, host and join |
| Fix a keyboard or focus problem | `linux/input.cpp`, `linux/menu.cpp` | Try Tab, Enter and Esc with the mouse untouched |
| Test desktop integration | `linux/desktop.cpp`, `linux/test_desktop.cpp` | Verify restore and exit with and without a tray |
| Check Windows behaviour | `launcher/launcher.cpp`, `launcher/tray_test.cpp` | Minimize and restore the same window twice |

## Local checks

Install the [Linux dependencies](README.md#native-linux) first. These commands run from the repository root on Ubuntu 26.04. They need no game data.

```sh
sudo apt install dbus-daemon xvfb xauth
sh build_linux.sh --test
dbus-run-session -- xvfb-run -a ./OpenBHD --smoke-test --x11
```

For Windows changes, install the [MinGW and Wine dependencies](README.md#build-the-windows-launcher) and run the tests in an isolated prefix.

```sh
export WINEPREFIX="$(mktemp -d)"
CXX=x86_64-w64-mingw32-g++-posix xvfb-run -a sh build.sh --test
```

For UI changes, include before and after captures at the same window size. State whether you tested Windows, Wine, Wayland or X11. The X11 smoke test does not exercise Wayland or verify gameplay.

## Pull requests and agent work

Keep the change focused. Agents should use temporary settings, mock game paths and a private display. Keep crash reporting disabled with `OPENBHD_CRASH_REPORTS=0` during unrelated tests. Never submit a real report as part of a test. Keep credentials, personal paths, game files and generated packages out of Git.

Review `git diff --check` and the changed files. Use a short Conventional Commit title. List commands, results and any skipped checks. Follow [SECURITY.md](SECURITY.md) for private reports.
