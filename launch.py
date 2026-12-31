"""Start the Linux launcher or its optional Wine bridge."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent


def winepath(mode, path):
    return subprocess.check_output(["winepath", mode, str(path)], text=True).rstrip("\n")


def native_client(engine):
    # Never resolve executables supplied in a bridge message or a game directory.
    path = engine / "dist/native/BHD64"
    return path if path.is_file() and os.access(path, os.X_OK) else None


def dispatch(request, engine, server):
    if request == "server":
        return [sys.executable, str(server / "server.py")]
    action, sep, game = request.partition("\n")
    if action in ("editor", "server", "classic", "enhanced") and sep and len(game) >= 3 and game[1:3] == ":\\" and "\n" not in game:
        folder = Path(winepath("-u", game))
        if folder.is_absolute() and (folder / "dfbhd.exe").is_file():
            if action in ("classic", "enhanced"):
                client = native_client(engine)
                if not client:
                    raise ValueError("The Linux client is missing or not executable")
                flags = ["--enhanced"] if action == "enhanced" else []
                return [str(client), *flags, str(folder)]
            if action == "server":
                return [sys.executable, str(server / "server.py"), "--game", str(folder)]
            client = native_client(engine)
            args = ["--client", str(client)] if client else []
            return [sys.executable, str(engine / "editor/editor.py"), str(folder), *args]
    raise ValueError("Invalid launcher request")


def wine_main():
    engine = Path(os.getenv("OPENBHD_ROOT", HERE.parent / "OpenBHD")).resolve()
    server = Path(os.getenv("OPENBHD_SERVER", HERE.parent / "OpenBHD-Server")).resolve()
    with TemporaryDirectory(prefix="openbhd-") as tmp:
        bridge = Path(tmp) / "request"
        env = dict(os.environ, OPENBHD_BRIDGE=winepath("-w", bridge),
                   OPENBHD_ROOT=winepath("-w", engine))
        env.pop("OPENBHD_LINUX_CLIENT", None)
        client = native_client(engine)
        if client:
            env["OPENBHD_LINUX_CLIENT"] = winepath("-w", client)
        args = ["wine", str(HERE / "OpenBHD.exe")]
        if len(sys.argv) > 1:
            args.append(winepath("-w", Path(sys.argv[1]).resolve()))
        process = subprocess.Popen(args, env=env)
        children = []
        while process.poll() is None or bridge.is_file():
            children = [p for p in children if p.poll() is None]
            if bridge.is_file():
                try:
                    request = bridge.read_text(encoding="utf-8")
                    bridge.unlink()
                    command = dispatch(request, engine, server)
                    entry = command[1] if command[0] == sys.executable else command[0]
                    children.append(subprocess.Popen(command, cwd=Path(entry).parent))
                except (ValueError, OSError, subprocess.SubprocessError) as error:
                    print(error, file=sys.stderr)
            time.sleep(0.15)
        return process.returncode


if __name__ == "__main__":
    if sys.argv[1:2] == ["--wine"]:
        del sys.argv[1]
        sys.exit(wine_main())
    from linux_launcher import run
    sys.exit(run())
