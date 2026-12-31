"""Build Win32 resources from distributable data mods only."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import sys

src = Path(__file__).resolve().parent
version = os.environ.get("BHD_VERSION", "development")
if not re.fullmatch(r"development|v\d+\.\d+\.\d+(?:-[a-zA-Z0-9.]+)?", version) or len(version) > 32:
    raise ValueError("Invalid release version")
revision = hashlib.sha256()
for file in ("recipe.h", "Spectator.html", "spectator.js"):
    revision.update(hashlib.sha256(Path(file).read_bytes()).digest())

def unique(paths):
    seen = set()
    for path in sorted(paths):
        key = path.name.lower()
        if (path.is_symlink() or not re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9 _.-]*", path.name)
                or key.endswith((" ", ".")) or key in seen
                or re.fullmatch(r"con|prn|aux|nul|com\d|lpt\d", key.split(".")[0])):
            raise ValueError(f"Unsafe or duplicate name: {path}")
        seen.add(key)
        yield path

root = Path(sys.argv[1])
extensions = set(re.findall(r'L"(\.\w+)"', (src / "mods.hpp").read_text().split("extensions = {")[1].split("};")[0]))
with open("bundle.h", "w") as header, open("bundle.rc", "w") as resources:
    print(f'constexpr wchar_t versionLabel[] = L"{version}";', file=header)
    print(f'constexpr char campaignRevision[] = "{revision.hexdigest()}";', file=header)
    print('struct Resource { const wchar_t *mod, *file; int id; };', file=header)
    print('static const vector<Resource> bundled = {', file=header)
    rid = 200
    for mod in unique(p for p in root.iterdir() if (p / "Files").exists()):
        folder = mod / "Files"
        if mod.name.lower() in {"campaign co-op", "weapons overhaul", "vulkan renderer"} or folder.is_symlink() or not any(folder.iterdir()):
            raise ValueError(f"Invalid mod: {mod}")
        for file in unique(folder.iterdir()):
            if not file.is_file() or file.suffix.lower() not in extensions or rid > 65535:
                raise ValueError(f"Unsupported resource: {file}")
            shutil.copyfile(file, f"data{rid}")
            print(f'{rid} RCDATA "data{rid}"', file=resources)
            print(f'    {{L"{mod.name}", L"{file.name}", {rid}}},', file=header)
            rid += 1
    print('};', file=header)
