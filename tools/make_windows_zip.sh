#!/bin/sh
# Pack digipan.exe, Hamlib and the documents into the Windows download.
# Run from the source root after "make windows". Needs curl, zip and unzip.
set -eu
HAMLIB=4.6.5
SHA256=2a7bfae280ec8aef1d42558b73eaef7f5f0d1dfa9fd8463c15adde5fdec63851
VERSION=$(sed -n 's/^#define DP_VERSION "\(.*\)"/\1/p' digipan_next_ui_stream.c)
NAME=digipan-next-$VERSION-windows
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

curl -fsSL -o "$TMP/hamlib.zip" \
  "https://github.com/Hamlib/Hamlib/releases/download/$HAMLIB/hamlib-w64-$HAMLIB.zip"
echo "$SHA256  $TMP/hamlib.zip" | sha256sum -c -
unzip -q "$TMP/hamlib.zip" -d "$TMP"
SRC=$TMP/hamlib-w64-$HAMLIB
OUT=$TMP/$NAME

mkdir -p "$OUT/hamlib/bin" dist
cp digipan.exe README.md WINDOWS.md CHANGELOG.md TESTING.md PSKDX_SPEC.md LICENSE "$OUT/"
cp windows/HAMLIB.txt "$SRC/COPYING.LIB.txt" "$SRC/LICENSE.txt" "$SRC/AUTHORS.txt" \
   "$SRC/README.w64-bin.txt" "$OUT/hamlib/"
for f in rigctl.exe rigctld.exe libhamlib-4.dll libusb-1.0.dll libgcc_s_seh-1.dll libwinpthread-1.dll; do
  cp "$SRC/bin/$f" "$OUT/hamlib/bin/"
done
rm -f "dist/$NAME.zip"
(cd "$TMP" && zip -qr "$OLDPWD/dist/$NAME.zip" "$NAME")
echo "dist/$NAME.zip"
