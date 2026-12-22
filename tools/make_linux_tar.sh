#!/bin/sh
# Pack the Linux binary and the documents into the Linux download.
# Run from the source root after "make".
set -eu
VERSION=$(sed -n 's/^#define DP_VERSION "\(.*\)"/\1/p' digipan_next_ui_stream.c)
NAME=digipan-next-$VERSION-linux-x86_64
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$TMP/$NAME" dist
install -m755 digipan "$TMP/$NAME/digipan"
cp README.md README.hu.md INSTALL.md CHANGELOG.md TESTING.md PSKDX_SPEC.md LICENSE "$TMP/$NAME/"
tar -C "$TMP" --owner=0 --group=0 -czf "dist/$NAME.tar.gz" "$NAME"
echo "dist/$NAME.tar.gz"
