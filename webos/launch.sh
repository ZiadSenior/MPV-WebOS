#!/bin/sh
APP_DIR="$(cd "$(dirname "$0")" && pwd)"
export LD_LIBRARY_PATH="$APP_DIR/lib:$LD_LIBRARY_PATH"
export SDL_VIDEODRIVER=wayland
export SDL_HINT_VIDEO_WAYLAND_ALLOW_LIBDECOR=0
export HOME="${HOME:-/tmp}"

cd "$APP_DIR"
exec "$APP_DIR/mpv-webos" "$@" >/tmp/mpv-webos.log 2>&1
