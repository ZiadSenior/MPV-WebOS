FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    ca-certificates \
    cmake \
    ninja-build \
    pkg-config \
    autoconf \
    automake \
    libtool \
    nasm \
    yasm \
    curl \
    git \
    binutils \
    python3 \
    xz-utils \
    bzip2 \
    file \
    && rm -rf /var/lib/apt/lists/*

# Download and relocate webosbrew native toolchain (arm-webos-linux-gnueabi)
RUN mkdir -p /opt/webos-sdk && \
    curl -fL "https://github.com/webosbrew/native-toolchain/releases/latest/download/arm-webos-linux-gnueabi_sdk-buildroot.tar.gz" \
    | tar -xz --strip-components=1 -C /opt/webos-sdk && \
    cd /opt/webos-sdk && ./relocate-sdk.sh

WORKDIR /workspace
COPY . /workspace

ENV TOOLCHAIN_ROOT=/opt/webos-sdk
RUN chmod +x scripts/build-deps.sh scripts/package-ipk.sh webos/launch.sh && \
    ./scripts/build-deps.sh

RUN TOOLCHAIN_FILE="$(find /opt/webos-sdk -name toolchainfile.cmake | head -n 1)" && \
    PKG_CONFIG_PATH="/workspace/deps-prefix/lib/pkgconfig" \
    cmake -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
        -DWEBOS=ON && \
    cmake --build build

RUN ./scripts/package-ipk.sh
