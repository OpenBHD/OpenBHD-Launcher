"""Register this checkout in the current user's application menu."""
import argparse
import os
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent


def quote(value):
    text = str(value)
    if any(c in text for c in "\n\r"):
        raise ValueError("Desktop paths cannot include line breaks")
    for c in ('\\', '"', '$', '`'):
        text = text.replace(c, '\\' + c)
    return '"' + text.replace('\\', '\\\\').replace('%', '%%') + '"'


def register(remove=False):
    root = Path(os.getenv('XDG_DATA_HOME') or Path.home()/'.local/share')
    entry = root/'applications/openbhd.desktop'
    icon = root/'icons/hicolor/scalable/apps/openbhd.svg'
    if remove:
        entry.unlink(missing_ok=True)
        icon.unlink(missing_ok=True)
        return
    entry.parent.mkdir(parents=True, exist_ok=True)
    icon.parent.mkdir(parents=True, exist_ok=True)
    icon.write_bytes((HERE/'openbhd.svg').read_bytes())
    entry.write_text(f"""[Desktop Entry]
Type=Application
Name=OpenBHD
Comment=Play Black Hawk Down, build missions and host LAN games
Exec={quote(sys.executable)} {quote(HERE/'launch.py')}
Icon=openbhd
Terminal=false
Categories=Game;ActionGame;
StartupWMClass=openbhd
""")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--remove', action='store_true')
    register(parser.parse_args().remove)
