#!/bin/sh
# What a running Zirah listens on, for the release check (scripts/release-audit,
# "ports"): one line a listening TCP socket or open UDP one, as
#   proto address:port program
# sorted, with nothing in it that changes from one boot or machine to the next:
#   - the machine's own addresses (from DHCP or IPv6's autoconfiguration)
#     become host4 or [host6]; wildcard, loopback and multicast ones stay;
#   - an interface after % stays only for lo (127.0.0.53%lo), others are %if;
#   - a port from the kernel's random range (ip_local_port_range) is "random",
#     unless it's one a Zirah service listens on by choice (KEEP: Nearby
#     Share's 53317);
#   - only program names, no process numbers.
# Runs INSIDE a test machine, as root (only root sees every program's sockets).
#
# How the coordinator uses it in the release's QEMU test (the --release-test
# image, one per architecture): once the machine is installed, signed in and
# has been up for two minutes with its network on (and nothing opened but what
# starts by itself), run this as root in the machine: paste it into Zirah
# Terminal after `sudo sh -s` (then Ctrl+D), or into the serial console run.sh
# shows, and copy what it prints into out/ports-ARCH.txt in the release's
# worktree on the Mac (out/ isn't in git). Then, from that worktree, in the VM
# (scripts/release-check.sh builds the tool):
#   limactl shell ferrix-build -- /var/tmp/zirah-release-audit-target/release/release-audit \
#     ports "$PWD/out/ports-ARCH.txt" --baseline "$PWD/scripts/release-baseline/ARCH" < /dev/null
# A line that isn't in ports.txt fails the release, as in release-check.sh.
# The first time (no ports.txt yet), or after a person has looked at a change
# and agreed to it, write it with --write-baseline scripts/release-baseline/ARCH,
# read it through and commit it.
set -eu
[ "$(id -u)" = 0 ] || { echo "release-ports.sh runs as root: only root sees every program's sockets" >&2; exit 1; }
KEEP=" 53317 "
# (with cat: dash's read takes procfs files a byte at a time and gets only "3")
set -- $(cat /proc/sys/net/ipv4/ip_local_port_range)
lo=$1 hi=$2
ss -Htulpn | awk -v lo="$lo" -v hi="$hi" -v keep="$KEEP" '
{
    proto = $1; local = $5
    # programs: users:(("avahi-daemon",pid=612,fd=12),…), each name once
    prog = ""; s = $0
    while (match(s, /\("[^"]*"/)) {
        name = substr(s, RSTART + 2, RLENGTH - 3); s = substr(s, RSTART + RLENGTH)
        if (index("," prog ",", "," name ",") == 0) prog = prog (prog == "" ? "" : ",") name
    }
    if (prog == "") prog = "-"
    # address and port, split at the last colon
    match(local, /:[^:]*$/)
    addr = substr(local, 1, RSTART - 1); port = substr(local, RSTART + 1)
    iface = ""
    if ((i = index(addr, "%")) > 0) {
        iface = (substr(addr, i + 1) == "lo") ? "%lo" : "%if"; addr = substr(addr, 1, i - 1)
    }
    if (addr !~ /^(\*|0\.0\.0\.0|127\.|22[4-9]\.|23[0-9]\.|\[::\]|\[::1\]|\[::ffff:127\.|\[ff)/)
        addr = (addr ~ /^\[/) ? "[host6]" : "host4"
    if (port ~ /^[0-9]+$/ && port + 0 >= lo && port + 0 <= hi && index(keep, " " port " ") == 0) port = "random"
    print proto, addr iface ":" port, prog
}' | LC_ALL=C sort -u
