#!/bin/bash
# The professor's pictures add-on's own program (scripts/build-addon.sh runs
# this inside a build root with BUILD_PACKAGES, the repository at /src, read
# only, and /out for what goes into the add-on): stable-diffusion.cpp's server
# as /usr/libexec/zirah/zirah-ai-paint, with its processor and Vulkan
# backends and no web page (SD_SERVER_BUILD_FRONTEND=OFF), and the two
# licences. The source is sources.sh's pinned tarballs: from
# out/ai/pictures-src/ when they're there and match, else fetched and checked.
#
# Processor: x86-64 needs AVX2, FMA and F16C (Intel since 2013, AMD since
# 2015); arm64 needs ARMv8.2 with dot product (Cortex-A75 and newer, Apple,
# Snapdragon X; dot product and half-precision arithmetic). zirah-aid checks
# /proc/cpuinfo before offering pictures.
set -euo pipefail
. /src/mkosi/addons/ai-pictures/sources.sh
W=/tmp/zirah-ai-paint
rm -rf "$W"
mkdir -p "$W/dl" "$W/src/ggml"
# (out/ai/pictures-src/ is only a cache: each file is checked against
# sources.sh's checksum, so it's not one of the add-on's inputs)
# inputs: not /src/out/ai/pictures-src/
fetch() { # NAME URL SHA256
    local have="/src/out/ai/pictures-src/$1"
    if [ -f "$have" ] && echo "$3  $have" | sha256sum -c --quiet; then
        cp "$have" "$W/dl/$1"
        echo "$1: from out/ai/pictures-src"
        return
    fi
    curl -fsSL --proto '=https' --retry 5 -o "$W/dl/$1" "$2"
    echo "$3  $W/dl/$1" | sha256sum -c --quiet || { echo "$1: wrong checksum" >&2; exit 1; }
    echo "$1: fetched, checked"
}
fetch sd-$SD_COMMIT.tar.gz "$SD_URL" "$SD_SHA256"
fetch ggml-$GGML_COMMIT.tar.gz "$GGML_URL" "$GGML_SHA256"
tar -xzf "$W/dl/sd-$SD_COMMIT.tar.gz" -C "$W/src" --strip-components=1 \
    --exclude='*/assets' --exclude='*/docs' --exclude='*/dgl-templates'
rm -rf "$W/src/ggml"
mkdir -p "$W/src/ggml"
tar -xzf "$W/dl/ggml-$GGML_COMMIT.tar.gz" -C "$W/src/ggml" --strip-components=1

case "${ZIRAH_ARCH:-}" in
    x86-64) CPU=(-DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON) ;;
    arm64)  CPU=(-DGGML_CPU_ARM_ARCH=armv8.2-a+dotprod+fp16) ;;
    *) echo "ZIRAH_ARCH ${ZIRAH_ARCH:-unset}?" >&2; exit 1 ;;
esac
# The same bytes from the same source: no build paths or times in the program
export SOURCE_DATE_EPOCH=1765929600
MAP="-ffile-prefix-map=$W=. -fdebug-prefix-map=$W=."
cmake -S "$W/src" -B "$W/b" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS="$MAP" -DCMAKE_CXX_FLAGS="$MAP" \
    -DSD_VULKAN=ON -DSD_WEBP=OFF -DSD_WEBM=OFF -DSD_OPENSSL=OFF -DSD_SERVER_BUILD_FRONTEND=OFF \
    -DSDCPP_BUILD_VERSION="zirah-${SD_COMMIT:0:7}" -DSDCPP_BUILD_COMMIT="${SD_COMMIT:0:7}" \
    -DSD_BUILD_SHARED_LIBS=OFF -DGGML_NATIVE=OFF -DGGML_CCACHE=OFF "${CPU[@]}" > "$W/cmake.log" 2>&1 \
    || { tail -n 40 "$W/cmake.log" >&2; exit 1; }
cmake --build "$W/b" --target sd-server -j "${ZIRAH_JOBS:-$(nproc)}" > "$W/build.log" 2>&1 \
    || { tail -n 40 "$W/build.log" >&2; exit 1; }
install -D -m 0755 "$W/b/bin/sd-server" /out/usr/libexec/zirah/zirah-ai-paint
strip --strip-unneeded /out/usr/libexec/zirah/zirah-ai-paint
install -D -m 0644 "$W/src/LICENSE" /out/usr/share/doc/zirah-ai-pictures/LICENSE.stable-diffusion.cpp
install -D -m 0644 "$W/src/ggml/LICENSE" /out/usr/share/doc/zirah-ai-pictures/LICENSE.ggml
echo "zirah-ai-paint: $(du -h /out/usr/libexec/zirah/zirah-ai-paint | cut -f1), stable-diffusion.cpp ${SD_COMMIT:0:7}, ggml ${GGML_COMMIT:0:8}"
