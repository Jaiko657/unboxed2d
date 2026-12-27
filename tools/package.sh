#!/bin/sh
# Packs a release: tools/package.sh v0.1.0
# Stops if the tag, UB_VERSION and the changelog do not agree.
set -eu
cd "$(dirname "$0")/.."
version=${1#v}
grep -q "#define UB_VERSION \"$version\"" unboxed2d.h || { echo "UB_VERSION in unboxed2d.h is not $version" >&2; exit 1; }
out=build/release
rm -rf "$out"
mkdir -p "$out/unboxed2d-$version"
awk -v v="## $version" '$0 == v { on = 1; next } /^## / { on = 0 } on' CHANGELOG.md > "$out/notes.md"
grep -q '[a-z]' "$out/notes.md" || { echo "CHANGELOG.md has nothing about $version" >&2; exit 1; }
cp unboxed2d.h unboxed2d.c box2d_math.inl LICENSE README.md CHANGELOG.md "$out/unboxed2d-$version/"
(cd "$out" && zip -qr "unboxed2d-$version.zip" "unboxed2d-$version")
echo "$out/unboxed2d-$version.zip"
