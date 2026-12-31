#!/bin/sh
# Isolate every install and removal from the user's real desktop.
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export HOME="$tmp/home" XDG_DATA_HOME="$tmp/data" XDG_CONFIG_HOME="$tmp/config"
apps=$XDG_DATA_HOME/applications
icon=$XDG_DATA_HOME/icons/hicolor/scalable/apps/openbhd.svg
entry=org.openbhd.Launcher.desktop
mkdir "$tmp/external" "$XDG_DATA_HOME"
echo untouched > "$tmp/external/$entry"
ln -s "$tmp/external" "$apps"
for op in --install --remove; do
    if "$1" "$op" 2>"$tmp/log"; then exit 1; fi
    grep -qx untouched "$tmp/external/$entry"
done
unlink "$apps"
"$1" --install
test -s "$apps/$entry"
test -s "$icon"
mv "$XDG_DATA_HOME/icons/hicolor" "$tmp/elsewhere"
ln -s "$tmp/elsewhere" "$XDG_DATA_HOME/icons/hicolor"
for op in --install --remove; do
    if "$1" "$op" 2>"$tmp/log"; then exit 1; fi
    test -s "$icon"
done
unlink "$XDG_DATA_HOME/icons/hicolor"
mv "$tmp/elsewhere" "$XDG_DATA_HOME/icons/hicolor"
echo 'Other desktop file' > "$apps/openbhd.desktop"
"$1" --remove
test ! -e "$icon"
test ! -e "$apps/$entry"
grep -qx 'Other desktop file' "$apps/openbhd.desktop"
printf '[Desktop Entry]\nName=OpenBHD\nExec=python3 "/tmp/openbhd/launch.py"\n' > "$apps/openbhd.desktop"
"$1" --install
test ! -e "$apps/openbhd.desktop"
"$1" --remove
echo 'Desktop shortcut tests passed'
