#!/usr/bin/env bash
# Packs a Linux build as an AppImage: the launcher, and infinity-updater beside it in usr/bin (the launcher copies it
# out of the AppImage to install its own updates).
#
#   packaging/linux/make-appimage.sh <bin folder> <out.AppImage>
#
# APPIMAGETOOL: appimagetool's AppImage (default: appimagetool on PATH). APPIMAGE_RUNTIME: the type2 runtime it packs
# in (default: the one appimagetool downloads). CI passes both pinned and checked.
set -euo pipefail

BIN=$1
OUT=$2
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TOOL=${APPIMAGETOOL:-appimagetool}

for program in infinity-launcher infinity-updater; do
    test -x "$BIN/$program" || { echo "make-appimage: $BIN/$program is missing" >&2; exit 1; }
done

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
APPDIR="$WORK/AppDir"
mkdir -p "$APPDIR/usr/bin"
for program in infinity-launcher infinity-updater; do
    cp "$BIN/$program" "$APPDIR/usr/bin/$program"
    strip "$APPDIR/usr/bin/$program" || true
done
cp "$ROOT/data/brand/icons/launcher.png" "$APPDIR/infinity-launcher.png"
cat > "$APPDIR/infinity-launcher.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Infinity Launcher
Exec=infinity-launcher
Icon=infinity-launcher
Categories=Game;
EOF
cat > "$APPDIR/AppRun" <<'EOF'
#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
exec "$HERE/usr/bin/infinity-launcher" "$@"
EOF
chmod +x "$APPDIR/AppRun"

runtime=()
[ -n "${APPIMAGE_RUNTIME:-}" ] && runtime=(--runtime-file "$APPIMAGE_RUNTIME")
# no FUSE needed (CI has none): appimagetool runs unpacked
ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$TOOL" --no-appstream "${runtime[@]}" "$APPDIR" "$OUT"
chmod 755 "$OUT"
ls -la "$OUT"
