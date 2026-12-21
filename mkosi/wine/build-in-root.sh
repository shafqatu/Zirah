#!/bin/bash
# Compiles the Windows apps runtime inside the compile root (vm-build.sh
# binds /work/src, /work/build, /work/dest, /work/zirah in). Two jobs (the
# build VM is shared). The second run reuses /work/build: after a patch only
# what it touched is compiled again.
#   build-in-root.sh arm64|x86-64
set -Eeuo pipefail
ARCH="$1"
. /work/zirah/sources.sh
JOBS=2
export CFLAGS="-O2" CXXFLAGS="-O2"
# Wine's Windows half: no debug information (half the size), same optimisation
export CROSSCFLAGS="-O2"
# What Zirah leaves out: packet capture, OpenCL, Samba's netapi, cameras
# over gphoto, ISDN, OSS, scanners through SANE (Zirah scans in Zirah PDF)
WITHOUT="--without-pcap --without-opencl --without-netapi --without-gphoto --without-capi --without-oss --without-sane --without-ldap"
COMMON="--prefix=$PREFIX --disable-tests --with-mingw=clang $WITHOUT"
mkdir -p /work/build /work/dest
echo "--- $(date '+%T') compile $ARCH"

# Wine builds its install folder (PREFIX) into a few parts: the loader,
# wineserver and ntdll's Unix side. make doesn't compile them again when only
# the folder changes (the rename from Ferrix, 21 Dec 2026, left the old one in
# them), so parts that hold another install folder are removed and made again.
drop_other_prefix() {   # in a Wine build folder
    grep -rlaE --include='*.o' '/usr/lib/[^/]+/windows' . 2>/dev/null | while IFS= read -r o; do
        grep -qaF "$PREFIX" "$o" || { echo "made again (built for another install folder): $o"; rm -f "$o"; }
    done
}

if [ "$ARCH" = arm64 ]; then
    export PATH=/opt/llvm-mingw/bin:$PATH
    mkdir -p /work/build/wine && cd /work/build/wine
    # configure each time (cheap; a patched Makefile.in is picked up)
    /work/src/wine/configure $COMMON --enable-archs=arm64ec,aarch64,i386 > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
    grep -E '^configure: (WARNING|error)' configure.log || true
    drop_other_prefix
    make -j$JOBS > make.log 2>&1 || { tail -60 make.log; exit 1; }
    echo "--- $(date '+%T') wine done"

    # FEX: x86_64 Windows programs (ARM64EC) and, as the other choice, 32-bit ones
    for t in arm64ec:arm64ecfex aarch64:wow64fex; do
        triple=${t%%:*}-w64-mingw32; target=${t#*:}
        b=/work/build/fex-${t%%:*}
        if [ ! -f "$b/Bin/lib$target.dll" ] || [ -n "$(find /work/src/fex -newer "$b/Bin/lib$target.dll" -name '*.cpp' -print -quit)" ]; then
            PATH=/opt/bylaws-mingw/bin:$PATH cmake -S /work/src/fex -B "$b" -G Ninja \
                -DCMAKE_BUILD_TYPE=Release -DENABLE_JEMALLOC_GLIBC_ALLOC=False -DENABLE_ASSERTIONS=False \
                -DCMAKE_TOOLCHAIN_FILE=/work/src/fex/Data/CMake/toolchain_mingw.cmake -DENABLE_LTO=False \
                -DMINGW_TRIPLE=$triple -DTUNE_CPU=none -DBUILD_TESTING=False > "$b.cmake.log" 2>&1 || { tail -30 "$b.cmake.log"; exit 1; }
            PATH=/opt/bylaws-mingw/bin:$PATH ninja -C "$b" -j$JOBS $target > "$b.log" 2>&1 || { tail -40 "$b.log"; exit 1; }
        fi
        echo "--- $(date '+%T') FEX $target done"
    done

    # Box64: 32-bit x86 Windows programs (Hangover's default for them)
    b=/work/build/box64
    cmake -S /work/src/box64 -B $b -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
        -DARM_DYNAREC=ON -DWOW64=ON > $b.cmake.log 2>&1 || { tail -30 $b.cmake.log; exit 1; }
    make -C $b -j$JOBS wowbox64 > $b.log 2>&1 || { tail -40 $b.log; exit 1; }
    echo "--- $(date '+%T') Box64 done"
else
    export PATH=/opt/llvm-mingw/bin:$PATH
    # Wine's own build tools, for this (arm64) computer
    mkdir -p /work/build/tools && cd /work/build/tools
    if [ ! -x tools/winebuild/winebuild ] || [ /work/src/wine/configure -nt Makefile ]; then
        # (FreeType stays: sfnt2fon makes Wine's bitmap fonts with it)
        /work/src/wine/configure --without-x --without-wayland --without-gstreamer \
            --without-vulkan --without-pulse --without-alsa --without-cups --without-dbus --without-sdl \
            --without-udev --without-usb --without-v4l2 --without-krb5 --without-gnutls --without-ffmpeg \
            --disable-tests > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
    fi
    make -j$JOBS __tooldeps__ > make.log 2>&1 || { tail -40 make.log; exit 1; }
    make -C nls >> make.log 2>&1 || { tail -40 make.log; exit 1; }
    echo "--- $(date '+%T') tools done"
    # Wine for x86-64: 64-bit Linux side, 32- and 64-bit Windows side (new WoW64)
    mkdir -p /work/build/wine && cd /work/build/wine
    /work/src/wine/configure $COMMON --enable-archs=i386,x86_64 \
        --host=x86_64-linux-gnu --with-wine-tools=/work/build/tools \
        CC=x86_64-linux-gnu-gcc CXX=x86_64-linux-gnu-g++ PKG_CONFIG=pkg-config \
        PKG_CONFIG_LIBDIR=/usr/lib/x86_64-linux-gnu/pkgconfig:/usr/share/pkgconfig \
        > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
    grep -E '^configure: (WARNING|error)' configure.log || true
    drop_other_prefix
    make -j$JOBS > make.log 2>&1 || { tail -60 make.log; exit 1; }
    echo "--- $(date '+%T') wine done"
fi
echo "--- $(date '+%T') compile finished"
