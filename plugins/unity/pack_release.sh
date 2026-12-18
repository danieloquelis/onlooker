#!/bin/sh
# Puts the package as a developer installs it into an empty folder: this
# folder without what only its own development needs (the test app, this
# script and the native build script), with the core library built by
# build_native.sh. The release workflow (.github/workflows/release.yml)
# commits that folder to the `upm` branch.
#
#   plugins/unity/pack_release.sh <out folder> <version>
#
# The version is the release's tag without the v. It is written into the
# packed package.json; the one in this folder says 0.0.0-dev and is never
# changed by hand.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
version=$2
[ -n "$out" ] && [ -n "$version" ] || { echo "usage: $0 <out folder> <version>" >&2; exit 2; }

library="$here/Runtime/Plugins/Android/arm64-v8a/libonlooker.so"
[ -f "$library" ] || { echo "no core library: run build_native.sh first" >&2; exit 1; }

echo "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' ||
    { echo "version '$version' is not major.minor.patch" >&2; exit 1; }
# The library says its version (onlooker_version()), taken from the tag it
# was built at: it must be this one.
strings "$library" | grep -qx "$version" ||
    { echo "the core library was not built at version $version" >&2; exit 1; }

mkdir -p "$out"
[ -z "$(ls -A "$out")" ] || { echo "$out is not empty" >&2; exit 1; }

# Copy everything, then take out the development files with their .meta.
(cd "$here" && tar -cf - --exclude 'TestApp~' --exclude 'build_native.sh' \
    --exclude 'build_native.sh.meta' --exclude 'pack_release.sh' \
    --exclude 'pack_release.sh.meta' .) | (cd "$out" && tar -xf -)

# Write the version into the packed package.json, and stop if it is not there.
sed -i.bak 's/^\( *"version": *"\)[^"]*"/\1'"$version"'"/' "$out/package.json"
rm "$out/package.json.bak"
grep -q "\"version\": \"$version\"" "$out/package.json" ||
    { echo "could not write version $version into package.json" >&2; exit 1; }

echo "packed $version into $out"
