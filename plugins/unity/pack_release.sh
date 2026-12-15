#!/bin/sh
# Puts the package as a developer installs it into an empty folder: this
# folder without what only its own development needs (the test app, this
# script and the native build script), with the core library built by
# build_native.sh. The release workflow (.github/workflows/release.yml)
# commits that folder to the `upm` branch.
#
#   plugins/unity/pack_release.sh <out folder> [version]
#
# With a version, it must be package.json's: a tag that says otherwise
# stops the release.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
version=$2
[ -n "$out" ] || { echo "usage: $0 <out folder> [version]" >&2; exit 2; }

library="$here/Runtime/Plugins/Android/arm64-v8a/libonlooker.so"
[ -f "$library" ] || { echo "no core library: run build_native.sh first" >&2; exit 1; }

declared=$(sed -n 's/^ *"version": *"\([^"]*\)".*/\1/p' "$here/package.json")
if [ -n "$version" ] && [ "$version" != "$declared" ]; then
    echo "version $version is not package.json's $declared" >&2
    exit 1
fi

mkdir -p "$out"
[ -z "$(ls -A "$out")" ] || { echo "$out is not empty" >&2; exit 1; }

# Copy everything, then take out the development files with their .meta.
(cd "$here" && tar -cf - --exclude 'TestApp~' --exclude 'build_native.sh' \
    --exclude 'build_native.sh.meta' --exclude 'pack_release.sh' \
    --exclude 'pack_release.sh.meta' .) | (cd "$out" && tar -xf -)

echo "packed $declared into $out"
