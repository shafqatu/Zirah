#!/bin/bash
# Builds xwayland-satellite inside a Rocky Linux 9 root, for Linux boxes whose
# glibc is older than Debian 13's (2.34 to 2.38: Rocky and Alma 9, RHEL 9).
# The Debian 13 build (mkosi.build.chroot) needs glibc 2.39 only because of
# two functions Rust's standard library takes from it there (pidfd_spawnp,
# pidfd_getpid); built against Rocky 9's glibc 2.34 the same source needs
# nothing newer. Rocky's own Rust (rust-toolset) and libxcb, from Rocky's
# signed repositories, are only in this throwaway root.
#
# scripts/build-xwayland-satellite.sh runs it with bubblewrap, the root at /
# and its work folder at /build: the source unpacked in /build/xws (checked
# there), the program left in /build/out/xwayland-satellite-el9 for the
# Debian package (/usr/libexec/zirah/xwayland-satellite-el9). (13 Dec 2026)
set -euo pipefail
if ! rpm -q rust-toolset clang-devel libxcb-devel xcb-util-cursor-devel gcc >/dev/null 2>&1; then
    dnf -y -q install dnf-plugins-core >/dev/null
    # xcb-util-cursor-devel is in CodeReady Builder
    dnf config-manager --set-enabled crb
    dnf -y -q install rust-toolset clang-devel libxcb-devel xcb-util-cursor-devel pkgconf-pkg-config gcc binutils >/dev/null
fi
cd /build/xws
export CARGO_HOME=/build/cargo-home
export CARGO_BUILD_JOBS="${JOBS:-2}"
# The same hardening as the Debian build
export RUSTFLAGS="-C link-arg=-Wl,-z,now -C link-arg=-Wl,-z,noexecstack -C link-arg=-Wl,-z,relro"
rustc --version
cargo --version
# The crates, checked against Cargo.lock's checksums; then offline
rm -rf vendor .cargo
mkdir -p .cargo
cargo vendor --locked --versioned-dirs vendor > .cargo/config.toml
cargo build --release --locked --offline
BIN=target/release/xwayland-satellite
strip --strip-unneeded "$BIN"
need=$(objdump -T "$BIN" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -n 1)
minor=${need#GLIBC_2.}
minor=${minor%%.*}
echo "Needs $need"
case "$minor" in ''|*[!0-9]*) echo "Couldn't read which glibc it needs ($need)" >&2; exit 1 ;; esac
[ "$minor" -le 34 ] || { echo "It needs $need: newer than Rocky 9's glibc 2.34" >&2; exit 1; }
mkdir -p /build/out
install -m 0755 "$BIN" /build/out/xwayland-satellite-el9
echo "$need" > /build/out/glibc.txt
