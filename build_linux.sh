#!/bin/sh
set -eu
version=${OPENBHD_VERSION:-v0.1.0}
printf '%s\n' "$version" | grep -Exq 'v[0-9]+\.[0-9]+\.[0-9]+' || exit 1
report_flags=
report_libs=
if [ "${OPENBHD_REPORTS:-1}" = 0 ]; then
    report_flags=-DOPENBHD_NO_REPORTS
else
    report_libs=-lcurl
    if [ -n "${SENTRY_NATIVE_DIR:-}" ]; then
        report_flags="-DOPENBHD_NATIVE_SDK -DSENTRY_BUILD_STATIC"
        export CPLUS_INCLUDE_PATH="$SENTRY_NATIVE_DIR/include${CPLUS_INCLUDE_PATH:+:$CPLUS_INCLUDE_PATH}"
        export LIBRARY_PATH="$SENTRY_NATIVE_DIR/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
        report_libs="$report_libs -lsentry -lunwind -ldl"
    fi
fi
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
export CXX="${CXX:-g++}"
export CXXFLAGS="-std=c++17 -O2 -fPIE -Wall -Wextra -Werror -D_FORTIFY_SOURCE=2 -fstack-protector-strong -pthread ${CXXFLAGS:-}"
deps="x11 wayland-client wayland-cursor xkbcommon libsystemd libpng freetype2 fontconfig json-c"
flags=$(pkg-config --cflags $deps)
libs="$(pkg-config --libs $deps) $report_libs"
CXXFLAGS="$CXXFLAGS $report_flags"
sh linux/platform.sh "$out"
for name in core canvas desktop retail wine menu actions input main;do
    "$CXX" $CXXFLAGS $flags "-DOPENBHD_VERSION=\"$version\"" -c "linux/$name.cpp" -o "$out/$name.o"
done
"$CXX" $CXXFLAGS -pie -Wl,-z,relro,-z,now -s "$out"/*.o $libs -o "$out/OpenBHD"
install -m 755 "$out/OpenBHD" ./OpenBHD
if [ "${1:-}" = --test ];then
    for name in core retail desktop;do
        "$CXX" $CXXFLAGS $flags "linux/test_$name.cpp" "$out/$name.o" $libs -o "$out/test_$name"
    done
    "$CXX" $CXXFLAGS "-DOPENBHD_VERSION=\"$version\"" launcher/test_updates.cpp -o "$out/test_updates"
    GH_HOST=invalid GH_CONFIG_DIR=untrusted GH_TOKEN=fixture "$out/test_updates"
    "$out/test_core"
    "$out/test_retail"
    dbus-run-session -- "$out/test_desktop"
    sh linux/test_shortcuts.sh "$PWD/OpenBHD"
    sh linux/test_wine.sh "$PWD/OpenBHD"
fi
