"""Manage the Windows launcher's retail mod settings from a native Linux desktop."""
from dataclasses import dataclass
from functools import lru_cache
import mmap
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
BRIDGE = HERE / "OpenBHD.exe"
COOP = "Campaign Co-op"
VULKAN = "Vulkan Renderer"
MODES = ("desktop", "game", "1280x720", "1600x900", "1920x1080", "2560x1440",
         "3840x2160", "2560x1080", "3440x1440", "3840x1600", "5120x1440")
ACTIONS = ("play", "join", "install")
EXTENSIONS = frozenset((".pff .sbf .bms .mis .wac .bin .ain .dbf .lwf .pcx .til .end "
                        ".tga .dds .bmp .wav .3di .def .txt .scrpt .adm .trn .raw .pal .env").split())


@dataclass(frozen=True)
class Mod:
    name: str
    enabled: bool
    status: str


def _check(path, directory=True):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return False
    if not (stat.S_ISDIR(info.st_mode) if directory else stat.S_ISREG(info.st_mode)):
        raise ValueError(f"Unsupported file type or link: {path.name}")
    return True


def _home(folder):
    game = Path(folder)
    if not game.is_absolute() or not _check(game / 'dfbhd.exe', False):
        raise ValueError("Choose a folder containing dfbhd.exe.")
    home = game / 'BHDMods'
    _check(home)
    return home


def mod_folder(folder):
    home = _home(folder)
    for path in (home, home / 'Mods'):
        path.mkdir(exist_ok=True)
        _check(path)
    return home / 'Mods'


def _read(file):
    if not _check(file, False):
        return None
    fd = os.open(file, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, 'rb') as stream:
        if not stat.S_ISREG(os.fstat(fd).st_mode):
            raise ValueError("Invalid settings file")
        data = stream.read(65537)
    if len(data) > 65536:
        raise ValueError("Mod settings exceed 64 KiB")
    return data.decode("utf-8")


def _write(file, text):
    file.parent.mkdir(exist_ok=True)
    _check(file.parent)
    _check(file, False)
    data = text.encode("utf-8")
    if len(data) > 65536:
        raise ValueError("Mod settings exceed 64 KiB")
    with tempfile.NamedTemporaryFile(dir=file.parent, delete=False) as stream:
        try:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
            os.replace(stream.name, file)
        finally:
            Path(stream.name).unlink(missing_ok=True)


def get_resolution(folder):
    key = (_read(_home(folder) / 'resolution.txt') or '').strip()
    return key if key in MODES else 'desktop'


def set_resolution(folder, key):
    if key not in MODES:
        raise ValueError("Unsupported resolution")
    _write(_home(folder) / 'resolution.txt', key + '\n')


@lru_cache(maxsize=2)
def _renderer(bridge, stamp):
    # The Windows launcher validates the actual embedded resources before use.
    with bridge.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as image:
        return image.find(b'BhdWorker\0') >= 0 and image.find(b'Direct3DCreate8\0') >= 0


def _installed(game):
    base = game / 'CampaignCoop'
    return (_check(base) and _check(base/'LAN') and _check(base/'LAN/dfbhd.exe', False))


def _names(root):
    if not _check(root):
        return []
    names = []
    reserved = {COOP.casefold(), VULKAN.casefold()}
    for path in root.iterdir():
        if path.is_symlink():
            raise ValueError("Mod folders cannot be links.")
        if not path.is_dir() or not _check(path/'Files'):
            continue
        name = path.name
        if (name.casefold() in reserved or name.endswith((' ', '.')) or
                any(ord(c) < 32 or c in '<>:"/\\|?*' for c in name)):
            raise ValueError(f"Rename invalid or duplicate mod: {name!r}")
        reserved.add(name.casefold())
        names.append(name)
    return sorted(names)


def catalog(folder):
    home = _home(folder)
    renderer = _check(BRIDGE, False) and BRIDGE.stat().st_size and _renderer(BRIDGE, BRIDGE.stat().st_mtime_ns)
    text = _read(home / 'enabled.txt')
    if text is not None and not text.startswith('BHD Mods 1\n'):
        raise ValueError("Unknown enabled.txt format")
    enabled = {COOP, VULKAN} if text is None else set(text.split('\n')[1:])
    result = [Mod(COOP, COOP in enabled, "Installed" if _installed(home.parent) else "Install required"),
              Mod(VULKAN, bool(renderer and VULKAN in enabled), "Vulkan x64" if renderer else "Bridge unavailable")]
    for name in _names(home / 'Mods'):
        result.append(Mod(name, name in enabled, "Local files"))
    return result


def _validate(home, enabled):
    used = set()
    for name in enabled - {COOP, VULKAN}:
        files = home/'Mods'/name/'Files'
        count = 0
        for path in files.iterdir():
            key = path.name.casefold()
            if (not _check(path, False) or path.suffix.casefold() not in EXTENSIONS or
                    any(ord(c) < 32 or c in '<>:"/\\|?*' for c in key)):
                raise ValueError(f"Unsupported mod file: {path.name!r}")
            if (key in used or (COOP in enabled and key.startswith(('ccbh','ccts'))) or
                    (VULKAN in enabled and key == 'dxvk-license.txt')):
                raise ValueError(f"Conflicting mod file: {path.name}")
            used.add(key)
            count += 1
        if not count:
            raise ValueError(f"No files in {name}")


def toggle(folder, name):
    items = catalog(folder)
    if name not in {item.name for item in items}:
        raise ValueError("Refresh the mod list")
    if name == VULKAN and items[1].status != "Vulkan x64":
        raise ValueError("Use a Windows launcher built with the renderer")
    home = _home(folder)
    enabled = {item.name for item in items if item.enabled}
    if name in enabled:
        enabled.remove(name)
    else:
        enabled.add(name)
        _validate(home, enabled)
    _write(home/'enabled.txt', 'BHD Mods 1\n' + ''.join(item.name + '\n' for item in items if item.name in enabled))
    return catalog(folder)


def command(folder, action):
    home = _home(folder)
    game = home.parent
    if action == 'spectator':
        base = game/'CampaignCoop'
        if _check(base):
            paths = [base/'Spectator.html']
            if _check(base/'spectator'):
                paths.insert(0, base/'spectator/Spectator.html')
            for path in paths:
                if _check(path, False):
                    return ['xdg-open', path.as_uri()]
        raise ValueError("Install Campaign Co-op first.")
    if action not in ACTIONS:
        raise ValueError("Unknown retail action")
    if not _check(BRIDGE, False):
        raise ValueError("Build OpenBHD.exe first.")
    enabled = {item.name for item in catalog(game) if item.enabled}
    if action != 'install':
        if action == 'join' and COOP not in enabled:
            raise ValueError("Enable Campaign Co-op to join.")
        if COOP in enabled and not _installed(game):
            raise ValueError("Install Campaign Co-op first.")
        _validate(home, enabled)
    return [sys.executable, str(Path(__file__).resolve()), action, str(game)]


if __name__ == '__main__':
    operation, directory = sys.argv[1:]
    command(directory, operation)
    winpath = subprocess.check_output(["winepath", "-w", directory], text=True).rstrip("\n")
    os.execvp("wine", ["wine", str(BRIDGE), "--retail", operation, winpath])
