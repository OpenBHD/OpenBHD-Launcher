#!/bin/sh
# Run on Linux after verifying provenance. The extracted programs are never executed.
set -eu
if [ "$#" -eq 0 ]; then
    echo "Usage: sh tools/check_update_packages.sh COMPONENT-OS-x64.zip [...]" >&2
    exit 2
fi
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -O2 "$(dirname "$0")/check_update_packages.cpp" -o "$dir/check"
"$dir/check" "$dir" "$@"
