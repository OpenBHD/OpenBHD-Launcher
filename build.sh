#!/bin/sh
set -eu
version=${OPENBHD_VERSION:-v0.1.0}
printf '%s\n' "$version" | grep -Exq 'v[0-9]+\.[0-9]+\.[0-9]+' || exit 1
root=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
src=$root/launcher
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=''
if [ -n "${BHD_DXVK:-}" ]; then
    for file in d3d8.dll d3d9.dll DXVK-LICENSE.txt BHDRender64.exe BHDRender64.dll; do
        test -s "$BHD_DXVK/$file" || { echo "Missing $file" >&2; exit 1; }
        cp "$BHD_DXVK/$file" "$out/"
    done
    flags=-DRENDERER
fi
cd "$out"
cp "$src/recipe.h" "$root"/spectator/* .
"${HOST_CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -O2 "$src/resources.cpp" -lcrypto -o resources
mkdir mods
./resources mods "$src/mods.hpp"
x86_64-w64-mingw32-windres $flags "$src/launcher.rc" -I . -O coff -o resources.o
report_flags=
report_libs=-lwinhttp
if [ "${OPENBHD_REPORTS:-1}" = 0 ]; then
    report_flags=-DOPENBHD_NO_REPORTS
    report_libs=
fi
compile() {
    "${CXX:-x86_64-w64-mingw32-g++}" -std=c++17 -Wall -Wextra -Werror -O2 -s -static \
        -DUNICODE -D_UNICODE "-DOPENBHD_VERSION=\"$version\"" -I . -Wl,--no-insert-timestamp,--dynamicbase,--high-entropy-va,--nxcompat \
        "$@" -lbcrypt -lcomdlg32 -lshell32 -lgdi32 -ladvapi32 -lws2_32
}
compile "$src/borderless.cpp" -o "$out/Borderless.exe"
compile -municode -mwindows $report_flags "$src/launcher.cpp" resources.o $report_libs -o OpenBHD.exe
if [ "${1:-}" = "--test" ]; then
    # Resource tests only use a signature marker, never execute the fixtures.
    for file in d3d8.dll d3d9.dll DXVK-LICENSE.txt BHDRender64.exe BHDRender64.dll; do
        printf 'MZfixture' > "$file"
    done
    mkdir -p fixtures/BuiltIn/Files
    printf 'embedded' >fixtures/BuiltIn/Files/briefing.txt
    ./resources fixtures "$src/mods.hpp"
    x86_64-w64-mingw32-windres -DRENDERER "$src/launcher.rc" -I . -O coff -o fixture.o
    compile "$src/test.cpp" fixture.o -o test.exe
    compile "$src/test_updates.cpp" -o test_updates.exe
    GH_HOST=invalid GH_CONFIG_DIR=untrusted GH_TOKEN=fixture wine test_updates.exe
    wine test.exe
    wine Borderless.exe --test
    # This test starts a real launcher. Use only on a private display.
    if [ "${OPENBHD_TRAY_TEST:-0}" = 1 ]; then
        compile "$src/tray_test.cpp" -o tray_test.exe
        timeout 60 wine tray_test.exe
    fi
fi
cp OpenBHD.exe Borderless.exe "$root/"
