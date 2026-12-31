#!/bin/sh
# Exercise the Wine mailbox without Wine, game data or an active desktop.
set -eu
out=$(mktemp -d "${TMPDIR:-/var/tmp}/openbhd-wine.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cp "$1" "$out/launcher"
cd "$out"
export PATH="$out:$PATH" OPENBHD_ROOT="$out/engine" OPENBHD_SERVER="$out/server"
export FIXTURE="$out"
mkdir -p 'Game Folder' engine/dist/native engine/editor server
touch OpenBHD.exe engine/editor/editor.py server/server.py
cat >winepath <<'END'
#!/bin/sh
case $1 in
-w) printf '%s\n' "$2" ;;
-u) test "$2" = 'C:\Game Folder' || exit 1
    printf '%s\n' "$FIXTURE/Game Folder" ;;
*) exit 1 ;;
esac
END
cat >wine <<'END'
#!/bin/sh
set -eu
test "$1" = "$FIXTURE/OpenBHD.exe"
test "$2" = "$FIXTURE/Game Folder/dfbhd.exe"
test "$OPENBHD_ROOT" = "$FIXTURE/engine"
test -z "${OPENBHD_LINUX_CLIENT:-}"
printf '%s\n' "$OPENBHD_BRIDGE" >mailbox
send() {
    printf '%s' "$1" > "$OPENBHD_BRIDGE.tmp"
    mv "$OPENBHD_BRIDGE.tmp" "$OPENBHD_BRIDGE"
    for _ in $(seq 1 100); do
        test -e "$OPENBHD_BRIDGE" || return 0
        sleep .02
    done
    exit 5
}
await() {
    for _ in $(seq 1 100); do
        test -f "$1" && return 0
        sleep .02
    done
    exit 6
}
send 'server --help'
send 'editor
invalid'
send 'editor
C:\Game Folder
extra'
send 'editor
C:\Game Folder'
send server
await console
touch 'Game Folder/dfbhd.exe'
send 'editor
C:\Game Folder'
await editor
send 'server
C:\Game Folder'
await dedicated
send 'classic
C:\Game Folder'
send 'classic --help
C:\Game Folder'
send server
await console2
chmod +x engine/dist/native/BHD64
send 'classic
C:\Game Folder'
await classic
send 'enhanced
C:\Game Folder'
await enhanced
send 'editor
C:\Game Folder'
await editor_client
END
cat >python3 <<'END'
#!/bin/sh
set -eu
if test "$1" = "$FIXTURE/server/server.py"; then
    if test "$#" = 1; then
        if test -f "$FIXTURE/console";then touch "$FIXTURE/console2";else touch "$FIXTURE/console";fi
    else
        test "$2" = --game
        test "$3" = "$FIXTURE/Game Folder"
        touch "$FIXTURE/dedicated"
    fi
else
    test "$1" = "$FIXTURE/engine/editor/editor.py"
    test "$2" = "$FIXTURE/Game Folder"
    if test "$#" = 2;then touch "$FIXTURE/editor";else
        test "$3" = --client
        test "$4" = "$FIXTURE/engine/dist/native/BHD64"
        touch "$FIXTURE/editor_client"
    fi
fi
END
cat >engine/dist/native/BHD64 <<'END'
#!/bin/sh
set -eu
if test "$#" = 1;then
    test "$1" = "$FIXTURE/Game Folder"
    touch "$FIXTURE/classic"
else
    test "$#" = 2
    test "$1" = --enhanced
    test "$2" = "$FIXTURE/Game Folder"
    touch "$FIXTURE/enhanced"
fi
END
chmod +x launcher wine winepath python3
OPENBHD_LINUX_CLIENT=stale timeout 12 ./launcher --wine "$out/Game Folder/dfbhd.exe" 2>log || { cat log;exit 1; }
test "$(wc -l <log)" = 6 || { cat log; exit 1; }
test ! -d "$(dirname "$(cat mailbox)")"
echo "Wine dispatch checks passed"
