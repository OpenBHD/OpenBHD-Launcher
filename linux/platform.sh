#!/bin/sh
set -eu
out=$1
mkdir -p "$out"
protocols=$(pkg-config --variable=pkgdatadir wayland-protocols)
for protocol in xdg-shell viewporter; do
    xml="$protocols/stable/$protocol/$protocol.xml"
    wayland-scanner client-header "$xml" "$out/$protocol.h"
    wayland-scanner private-code "$xml" "$out/$protocol.c"
    # shellcheck disable=SC2046,SC2086
    "${CC:-cc}" ${CFLAGS:--O2} -fPIC -c "$out/$protocol.c" $(pkg-config --cflags wayland-client) -o "$out/platform-$protocol.o"
done
for backend in x11 wayland; do
    # shellcheck disable=SC2046,SC2086
    "${CXX:-c++}" ${CXXFLAGS:--O2} -std=c++17 -I"$out" \
        $(pkg-config --cflags x11 wayland-client wayland-cursor xkbcommon) \
        -c "linux/$backend.cpp" -o "$out/platform-$backend.o"
done
