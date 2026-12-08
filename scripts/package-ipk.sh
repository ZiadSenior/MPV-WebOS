#!/usr/bin/env bash
set -euo pipefail

# Packages build/mpv-webos and webos/ assets into a valid webOS .ipk
# using standard ar + tar (no Node.js / ares-package required).

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

BUILD_DIR="${BUILD_DIR:-$ROOT_DIR/build}"
DIST_DIR="${DIST_DIR:-$ROOT_DIR/dist}"
STAGING_DIR="$BUILD_DIR/ipk-staging"

APP_ID="org.webosbrew.mpv"
APP_VERSION="0.1.0"
ARCH="arm"
IPK_NAME="${APP_ID}_${APP_VERSION}_${ARCH}.ipk"
APP_INSTALL_DIR="usr/palm/applications/${APP_ID}"

if [ ! -f "$BUILD_DIR/mpv-webos" ]; then
    echo "ERROR: $BUILD_DIR/mpv-webos not found. Build the project first." >&2
    exit 1
fi

rm -rf "$STAGING_DIR"
mkdir -p "$STAGING_DIR/data/$APP_INSTALL_DIR/lib" "$STAGING_DIR/control" "$DIST_DIR"

# Copy main binary and strip if cross-strip is available
cp "$BUILD_DIR/mpv-webos" "$STAGING_DIR/data/$APP_INSTALL_DIR/mpv-webos"
if command -v arm-webos-linux-gnueabi-strip >/dev/null 2>&1; then
    arm-webos-linux-gnueabi-strip "$STAGING_DIR/data/$APP_INSTALL_DIR/mpv-webos" || true
fi
chmod 755 "$STAGING_DIR/data/$APP_INSTALL_DIR/mpv-webos"

# Copy webOS metadata, launcher, playlists, and icons
cp "$ROOT_DIR/webos/appinfo.json" "$STAGING_DIR/data/$APP_INSTALL_DIR/"
cp "$ROOT_DIR/webos/launch.sh" "$STAGING_DIR/data/$APP_INSTALL_DIR/"
cp "$ROOT_DIR/webos/streams.m3u" "$STAGING_DIR/data/$APP_INSTALL_DIR/"
cp "$ROOT_DIR/webos/icon.png" "$STAGING_DIR/data/$APP_INSTALL_DIR/"
cp "$ROOT_DIR/webos/largeIcon.png" "$STAGING_DIR/data/$APP_INSTALL_DIR/"
chmod 755 "$STAGING_DIR/data/$APP_INSTALL_DIR/launch.sh"

# Bundle any shared libs placed in deps-prefix/lib if present
if [ -d "$ROOT_DIR/deps-prefix/lib" ]; then
    find "$ROOT_DIR/deps-prefix/lib" -maxdepth 1 -name "*.so*" -exec cp -a {} "$STAGING_DIR/data/$APP_INSTALL_DIR/lib/" \; || true
fi

# Create IPK control metadata
INSTALLED_SIZE=$(du -sk "$STAGING_DIR/data" | awk '{print $1}')
cat > "$STAGING_DIR/control/control" <<EOF
Package: ${APP_ID}
Version: ${APP_VERSION}
Section: misc
Priority: optional
Architecture: ${ARCH}
Installed-Size: ${INSTALLED_SIZE}
Maintainer: MPV-WebOS Contributors
Description: Hardware-accelerated native media player for LG webOS 4.4.0+ using FFmpeg, NDL DirectMedia, and libass
webOS-Package-Format-Version: 2
EOF

echo "2.0" > "$STAGING_DIR/debian-binary"

# Create tarballs and assemble .ipk archive
tar --numeric-owner --owner=0 --group=0 -czf "$STAGING_DIR/control.tar.gz" -C "$STAGING_DIR/control" .
tar --numeric-owner --owner=0 --group=0 -czf "$STAGING_DIR/data.tar.gz" -C "$STAGING_DIR/data" .

rm -f "$DIST_DIR/$IPK_NAME"
(cd "$STAGING_DIR" && ar rcs "$DIST_DIR/$IPK_NAME" debian-binary control.tar.gz data.tar.gz)

echo "==> Packaged $DIST_DIR/$IPK_NAME ($(du -h "$DIST_DIR/$IPK_NAME" | awk '{print $1}'))"
