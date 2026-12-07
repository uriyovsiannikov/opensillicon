#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
base="$root/src/build/xfce4-dev-tools"
archive="$base/download/xfce4-dev-tools-4.20.0.tar.bz2"
mkdir -p "$base/download" "$base/source" "$root/src/build/host-tools/bin"
if [ ! -f "$archive" ]; then
 curl --fail --location --retry 3 https://archive.xfce.org/src/xfce/xfce4-dev-tools/4.20/xfce4-dev-tools-4.20.0.tar.bz2 -o "$archive.tmp"
 mv "$archive.tmp" "$archive"
fi
printf '%s  %s\n' 1fba39a08a0ecc771eaa3a3b6e4272a4f0b9e7c67d0f66e780cd6090cd4466aa "$archive" | sha256sum -c -
if [ ! -f "$base/source/scripts/xdt-gen-visibility" ]; then
 tar -xjf "$archive" -C "$base/source" --strip-components=1
fi
cp "$base/source/scripts/xdt-gen-visibility" "$root/src/build/host-tools/bin/"
chmod +x "$root/src/build/host-tools/bin/xdt-gen-visibility"
