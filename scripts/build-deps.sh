#!/usr/bin/env bash
set -euo pipefail

# Cross-compiles dependencies (zlib, mbedtls, freetype, fribidi, harfbuzz, libass, ffmpeg)
# as static libraries into DEPS_PREFIX for arm-webos-linux-gnueabi.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-/opt/webos-sdk}"
SYSROOT="${SYSROOT:-$(find "$TOOLCHAIN_ROOT" -name sysroot -type d | head -n 1)}"
TOOLCHAIN_FILE="${TOOLCHAIN_FILE:-$(find "$TOOLCHAIN_ROOT" -name toolchainfile.cmake | head -n 1)}"

DEPS_BUILD="${DEPS_BUILD:-$ROOT_DIR/deps-build}"
DEPS_PREFIX="${DEPS_PREFIX:-$ROOT_DIR/deps-prefix}"

HOST_TRIPLE="arm-webos-linux-gnueabi"
JOBS="${JOBS:-$(nproc)}"

if [ -z "$SYSROOT" ] || [ -z "$TOOLCHAIN_FILE" ]; then
    echo "ERROR: Could not locate sysroot or toolchainfile.cmake under $TOOLCHAIN_ROOT" >&2
    exit 1
fi

export PATH="$TOOLCHAIN_ROOT/bin:$PATH"
export CC="${HOST_TRIPLE}-gcc"
export CXX="${HOST_TRIPLE}-g++"
export AR="${HOST_TRIPLE}-ar"
export RANLIB="${HOST_TRIPLE}-ranlib"
export STRIP="${HOST_TRIPLE}-strip"
export PKG_CONFIG_PATH="$DEPS_PREFIX/lib/pkgconfig"
export PKG_CONFIG_LIBDIR="$DEPS_PREFIX/lib/pkgconfig"
unset PKG_CONFIG_SYSROOT_DIR || true

mkdir -p "$DEPS_BUILD" "$DEPS_PREFIX/lib/pkgconfig" "$DEPS_PREFIX/include"

echo "==> Using TOOLCHAIN_ROOT=$TOOLCHAIN_ROOT"
echo "==> Using SYSROOT=$SYSROOT"
echo "==> Building deps into $DEPS_PREFIX (jobs=$JOBS)"

download_extract() {
    local url="$1"
    local dir="$2"
    local archive="$DEPS_BUILD/$(basename "$url")"
    if [ ! -d "$DEPS_BUILD/$dir" ]; then
        echo "==> Downloading $url"
        curl -fL "$url" -o "$archive"
        tar -xf "$archive" -C "$DEPS_BUILD"
    fi
}

# 1. zlib
if [ ! -f "$DEPS_PREFIX/lib/libz.a" ]; then
    download_extract "https://zlib.net/fossils/zlib-1.3.1.tar.gz" "zlib-1.3.1"
    pushd "$DEPS_BUILD/zlib-1.3.1"
    CHOST="$HOST_TRIPLE" ./configure --prefix="$DEPS_PREFIX" --static
    make -j"$JOBS"
    make install
    popd
fi

# 2. mbedTLS 2.28 LTS (for HTTPS support in FFmpeg)
if [ ! -f "$DEPS_PREFIX/lib/libmbedtls.a" ]; then
    download_extract "https://github.com/Mbed-TLS/mbedtls/archive/refs/tags/v2.28.9.tar.gz" "mbedtls-2.28.9"
    cmake -S "$DEPS_BUILD/mbedtls-2.28.9" -B "$DEPS_BUILD/mbedtls-build" \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
        -DCMAKE_INSTALL_PREFIX="$DEPS_PREFIX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DENABLE_TESTING=OFF \
        -DENABLE_PROGRAMS=OFF \
        -DUSE_SHARED_MBEDTLS_LIBRARY=OFF \
        -DUSE_STATIC_MBEDTLS_LIBRARY=ON
    cmake --build "$DEPS_BUILD/mbedtls-build" -j"$JOBS"
    cmake --install "$DEPS_BUILD/mbedtls-build"
fi

# 3. FreeType
if [ ! -f "$DEPS_PREFIX/lib/libfreetype.a" ]; then
    download_extract "https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz" "freetype-2.13.3"
    pushd "$DEPS_BUILD/freetype-2.13.3"
    ./configure --host="$HOST_TRIPLE" --prefix="$DEPS_PREFIX" \
        --enable-static --disable-shared \
        --without-harfbuzz --without-bzip2 --without-png --without-brotli
    make -j"$JOBS"
    make install
    popd
fi

# 4. FriBidi
if [ ! -f "$DEPS_PREFIX/lib/libfribidi.a" ]; then
    download_extract "https://github.com/fribidi/fribidi/releases/download/v1.0.15/fribidi-1.0.15.tar.xz" "fribidi-1.0.15"
    pushd "$DEPS_BUILD/fribidi-1.0.15"
    ./configure --host="$HOST_TRIPLE" --prefix="$DEPS_PREFIX" \
        --enable-static --disable-shared --disable-docs
    make -j"$JOBS"
    make install
    popd
fi

# 5. HarfBuzz
if [ ! -f "$DEPS_PREFIX/lib/libharfbuzz.a" ]; then
    download_extract "https://github.com/harfbuzz/harfbuzz/releases/download/9.0.0/harfbuzz-9.0.0.tar.xz" "harfbuzz-9.0.0"
    cmake -S "$DEPS_BUILD/harfbuzz-9.0.0" -B "$DEPS_BUILD/harfbuzz-build" \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
        -DCMAKE_INSTALL_PREFIX="$DEPS_PREFIX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" \
        -DCMAKE_FIND_ROOT_PATH="$DEPS_PREFIX;$SYSROOT" \
        -DFREETYPE_INCLUDE_DIRS="$DEPS_PREFIX/include/freetype2" \
        -DFREETYPE_LIBRARY="$DEPS_PREFIX/lib/libfreetype.a" \
        -DBUILD_SHARED_LIBS=OFF \
        -DHB_HAVE_FREETYPE=ON \
        -DHB_HAVE_GLIB=OFF \
        -DHB_HAVE_ICU=OFF \
        -DHB_BUILD_SUBSET=OFF
    cmake --build "$DEPS_BUILD/harfbuzz-build" -j"$JOBS"
    cmake --install "$DEPS_BUILD/harfbuzz-build"
fi

# 6. libass (disable fontconfig so it relies on our explicit fallback font on webOS)
if [ ! -f "$DEPS_PREFIX/lib/libass.a" ]; then
    download_extract "https://github.com/libass/libass/releases/download/0.17.3/libass-0.17.3.tar.xz" "libass-0.17.3"
    pushd "$DEPS_BUILD/libass-0.17.3"
    ./configure --host="$HOST_TRIPLE" --prefix="$DEPS_PREFIX" \
        --enable-static --disable-shared \
        --disable-fontconfig --disable-asm
    make -j"$JOBS"
    make install
    popd
fi

# 7. FFmpeg 6.1.2 (demuxers, bitstreams, network, audio/sub decoders; video decoded by NDL HW)
if [ ! -f "$DEPS_PREFIX/lib/libavformat.a" ]; then
    download_extract "https://ffmpeg.org/releases/ffmpeg-6.1.2.tar.xz" "ffmpeg-6.1.2"
    pushd "$DEPS_BUILD/ffmpeg-6.1.2"
    ./configure \
        --prefix="$DEPS_PREFIX" \
        --enable-cross-compile \
        --cross-prefix="${HOST_TRIPLE}-" \
        --arch=arm \
        --target-os=linux \
        --enable-pic \
        --enable-static \
        --disable-shared \
        --disable-programs \
        --disable-doc \
        --disable-debug \
        --disable-avdevice \
        --disable-swscale \
        --disable-postproc \
        --disable-avfilter \
        --disable-encoders \
        --disable-muxers \
        --disable-devices \
        --disable-indevs \
        --disable-outdevs \
        --enable-network \
        --enable-mbedtls \
        --enable-version3 \
        --enable-zlib \
        --enable-protocol=file,http,https,tcp,tls,hls \
        --enable-demuxer=matroska,mov,mpegts,flv,avi,ogg,hls,mp3,aac,flac,wav,srt,ass,webvtt \
        --enable-parser=h264,hevc,vp9,av1,aac,ac3,eac3,dca,opus,vorbis,flac,mpegaudio \
        --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc \
        --enable-decoder=aac,aac_latm,ac3,eac3,dca,mp3,mp2,opus,vorbis,flac,alac,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_f32le,subrip,ass,ssa,srt,webvtt,text \
        --extra-cflags="-I$DEPS_PREFIX/include -O2" \
        --extra-ldflags="-L$DEPS_PREFIX/lib"
    make -j"$JOBS"
    make install
    popd
fi

echo "==> All dependencies built successfully in $DEPS_PREFIX"
