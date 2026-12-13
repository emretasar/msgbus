#!/usr/bin/env bash
# Linux/macOS version of rename.ps1.
# Usage (from inside a fresh copy of the template): ./scripts/rename.sh msgbus
set -euo pipefail

name="${1:-}"
placeholder="my_project"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [[ ! "$name" =~ ^[a-z][a-z0-9_]*$ ]]; then
    echo "Usage: $0 <name>   (lowercase letters, digits and _ ; must start with a letter)" >&2
    exit 1
fi
if [[ "$name" == "$placeholder" ]]; then
    echo "Pick a name other than '$placeholder'." >&2
    exit 1
fi
if [[ ! -d "$root/include/$placeholder" ]]; then
    echo "include/$placeholder not found. Has this copy already been renamed?" >&2
    exit 1
fi

rm -rf "$root/build" "$root/out" "$root/.vs"

title="$(echo "$name" | tr '_' ' ' | awk '{for(i=1;i<=NF;i++) $i=toupper(substr($i,1,1)) substr($i,2)} 1')"
find "$root" -type f \( -name '*.txt' -o -name '*.cmake' -o -name '*.json' -o -name '*.h' \
        -o -name '*.hpp' -o -name '*.cpp' -o -name '*.md' \) -not -path '*/.git/*' -print0 |
    xargs -0 sed -i.bak -e "s/$placeholder/$name/g" -e "s/My Project/$title/g"
find "$root" -name '*.bak' -type f -delete

mv "$root/include/$placeholder" "$root/include/$name"
echo "Done. Next: cmake --preset ninja-debug && cmake --build --preset ninja-debug && ctest --preset ninja-debug"
