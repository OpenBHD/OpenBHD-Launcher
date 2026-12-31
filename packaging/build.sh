#!/bin/sh
# Usage: sh packaging/build.sh BUILD_DIRECTORY EMPTY_OUTPUT_DIRECTORY
set -eu
src=$(realpath "${1:?Pass the build directory}")
mkdir -p "${2:?Pass an empty destination directory}"
out=$(realpath "$2")
test -z "$(ls -A "$out")" || { echo "Output directory must be empty." >&2; exit 1; }
cd "$(dirname "$0")/.."
for tool in file zip unzip curl sha256sum makensis mksquashfs flatpak ostree desktop-file-validate pkg-config; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
file "$src/OpenBHD" | grep 'ELF 64-bit.*x86-64'
test -x "$src/OpenBHD"
for exe in OpenBHD.exe Borderless.exe; do file "$src/$exe" | grep 'PE32+.*x86-64'; done
for asset in openbhd.svg menu.png LICENSE README.md; do test -s "$src/$asset"; done
id=org.openbhd.Launcher
desktop-file-validate "packaging/$id.desktop"
tmp=$(mktemp -d "${TMPDIR:-/var/tmp}/obhd-pack.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT

# Share the portable layout with the installer, without including the checkout.
mkdir "$tmp/OpenBHD-Launcher"
cp "$src/OpenBHD.exe" "$src/Borderless.exe" LICENSE README.md PACKAGING.md "$tmp/OpenBHD-Launcher/"
cp packaging/launcher.nsi "$tmp/"
(
    cd "$tmp"
    zip -Xqr "$out/OpenBHD-Portable-x64.zip" OpenBHD-Launcher
    unzip -tq "$out/OpenBHD-Portable-x64.zip"
    makensis -V2 launcher.nsi
    mv OpenBHD-Setup-x64.exe "$out/"
)

# Freedesktop supplies the graphics and desktop libraries but lacks json-c.
app="$tmp/app"
mkdir -p "$app/files/bin" "$app/files/lib" "$app/files/share/doc/$id" \
    "$app/files/share/applications" "$app/files/share/icons/hicolor/scalable/apps"
cp packaging/metadata "$app/"
cp "packaging/$id.desktop" "$app/files/share/applications/"
cp "$src/openbhd.svg" "$app/files/share/icons/hicolor/scalable/apps/$id.svg"
cp "$src/OpenBHD" "$src/menu.png" "$src/openbhd.svg" "$app/files/bin/"
cp LICENSE README.md PACKAGING.md "$app/files/share/doc/$id/"
json=$(pkg-config --variable=libdir json-c)/libjson-c.so.5
cp -L "$json" "$app/files/lib/"
copyright=/usr/share/doc/libjson-c5/copyright
if [ ! -s "$copyright" ]; then copyright=/usr/share/licenses/json-c/COPYING; fi
cp "$copyright" "$app/files/share/doc/$id/json-c.txt"

# Keep companion applications and game directories outside the image.
dir="$tmp/AppDir"
mkdir "$dir"
cp -r "$app/files" "$dir/usr"
cp "$src/OpenBHD.exe" "$src/Borderless.exe" "$dir/usr/bin/"
cp "packaging/$id.desktop" "$dir/"
cp "$src/openbhd.svg" "$dir/$id.svg"
install -m755 packaging/AppRun "$dir/"
runtime="$tmp/runtime"
if [ -n "${OPENBHD_RUNTIME:-}" ]; then
    cp "$OPENBHD_RUNTIME" "$runtime"
else
    curl --proto '=https' --proto-redir '=https' --retry 3 -fsSL \
        https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 -o "$runtime"
fi
echo "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d  $runtime" | sha256sum -c -
mksquashfs "$dir" "$tmp/payload" -comp zstd -all-root -noappend -no-xattrs -no-progress -quiet
image="$out/OpenBHD-Launcher-x86_64.AppImage"
cat "$runtime" "$tmp/payload" > "$image"
chmod 755 "$image"
"$image" --appimage-extract-and-run --help

flatpak build-finish --command=OpenBHD --share=network --share=ipc --socket=wayland \
    --socket=fallback-x11 --socket=pulseaudio --device=dri --talk-name=org.kde.StatusNotifierWatcher \
    --env=OPENBHD_ROOT="/var/data/OpenBHD" --env=OPENBHD_SERVER="/var/data/OpenBHD-Server" "$app"
flatpak build-export "$tmp/repo" "$app" stable
flatpak build-bundle "$tmp/repo" "$out/$id.flatpak" "$id" stable
ostree --repo="$tmp/check" init --mode=archive-z2
flatpak build-import-bundle "$tmp/check" "$out/$id.flatpak"
(
    cd "$out"
    sha256sum *.AppImage *.flatpak *.exe *.zip > SHA256SUMS
    sha256sum -c SHA256SUMS
)
