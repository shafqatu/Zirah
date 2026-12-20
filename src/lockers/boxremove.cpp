#include "boxremove.h"
#include "boxpm.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace lockers
{
QString uninstallScript()
{
    return takeTurns() + QStringLiteral(R"SH(
export LC_ALL=C LANGUAGE= DEBIAN_FRONTEND=noninteractive COLUMNS=500
cd /
do=$1 app=$2 shown=${3-}
dirs="/usr/share/applications /usr/local/share/applications /var/lib/flatpak/exports/share/applications"
# What the box itself (or everything in it) runs on
vital="apt dpkg libc6 dnf dnf5 rpm pacman zypper libzypp apk-tools busybox bash coreutils coreutils-single glibc musl
 sudo passwd login shadow shadow-utils util-linux systemd base base-files filesystem alpine-base alpine-baselayout"
log=$(mktemp) && none=$(mktemp -d) || exit 1
trap 'rm -rf "$log" "$none"' EXIT

say() { printf '@@%s\n' "$*"; }
each() { printf '%s\n' "$2" | while IFS= read -r x; do [ -z "$x" ] || say "$1 $x"; done; }
end() { say "state $1"; exit 0; }
# In the package manager's own words: its errors, or whatever it said last
stuck() { say "why $({ grep -i '^e:\|error\|problem' "$log" || grep . "$log"; } | awk '!seen[$0]++' | tail -n 2 | tr '\n' ' ')"; end stuck; }
has() { printf '%s\n' "$1" | grep -qxF -- "$2"; }
# The lines of one list that aren't in the other
minus() { printf '%s\n' "$1" | while IFS= read -r x; do [ -z "$x" ] || has "$2" "$x" || printf '%s\n' "$x"; done; }

still() {
  for d in $dirs; do for f in "$d"/*.desktop; do
    [ ! -f "$f" ] || { f=${f##*/}; say "still ${f%.desktop}"; }
  done; done
}

file=
for d in $dirs; do [ ! -f "$d/$app.desktop" ] || { file=$d/$app.desktop; break; }; done
[ -n "$file" ] || { still; end gone; }

pm=
for p in apt-get dnf pacman zypper apk; do ! command -v $p >/dev/null 2>&1 || { pm=$p; break; }; done
case $file in /var/lib/flatpak/*) pm=flatpak ;; esac

# The package a file came in, if any
owner() {
  case $pm in
    apt-get) dpkg-query -S "$1" 2>/dev/null | sed -n '/^diversion /d; s/: \/.*//p' | sed "s/,.*//; s/:$(dpkg --print-architecture)\$//" | head -n 1 ;;
    dnf|zypper) o=$(rpm -qf --qf '%{NAME}\n' "$1" 2>/dev/null) && printf '%s\n' "$o" | head -n 1 ;;
    pacman) pacman -Qqo "$1" 2>/dev/null | head -n 1 ;;
    apk) apk info --who-owns "$1" 2>/dev/null | sed -n 's/.* is owned by //p' | sed 's/-[0-9][^-]*-r[0-9]*$//' | head -n 1 ;;
    flatpak) printf '%s\n' "$app" ;;
  esac
}

# (without the lists of what could be installed: taking out needs none of it, reading
# them takes a second each time, and so nothing can ever be put in instead)
apt_goes() { apt-get -o Dir::State::Lists="$none" -s "$@" 2>>"$log" | awk '$1 == "Purg" || $1 == "Remv" { print $2 }'; }
zypper_goes() {
  zypper -x -n remove --dry-run "$@" 2>>"$log" | tee -a "$log" | tr '>' '\n' |
    awk '/<to-remove/ { on = 1 } /<\/to-remove/ { on = 0 } on && /<solvable / { if (match($0, / name="[^"]*"/)) print substr($0, RSTART + 7, RLENGTH - 8) }'
}

# What goes when the package does, as the package manager itself works it out:
# needs (packages that need it) and parts (only it needed them)
plan() {
  loose=
  case $pm in
    apt-get)
      with=$(apt_goes purge "$pkg")
      full=$(apt_goes purge --auto-remove "$pkg")
      loose=$(apt_goes autoremove) ;;
    dnf)
      dnf remove --assumeno "$pkg" </dev/null >"$log" 2>&1
      rows=$(awk '/^Removing dependent packages:/ { s = "w"; next } /^Removing unused dependencies:/ { s = "p"; next }
                  /^Removing:/ { s = "w"; next } /^[^ ]/ { s = "" } s != "" && /^ [^ ]/ { print s, $1 }' "$log")
      with=$(printf '%s\n' "$rows" | sed -n 's/^w //p')
      full=$(printf '%s\n' "$rows" | sed 's/^[wp] //') ;;
    pacman)
      with=$(pacman -Rc --print --print-format %n "$pkg" 2>>"$log")
      full=$(pacman -Rcs --print --print-format %n "$pkg" 2>>"$log") ;;
    zypper)
      with=$(zypper_goes "$pkg")
      full=$(zypper_goes --clean-deps "$pkg") ;;
    apk)
      # (it always takes the parts along, and what else was asked for by name is in "world")
      full=$(apk del -s -r "$pkg" 2>>"$log" | tee -a "$log" | sed -n 's/^([^)]*) Purging \([^ ]*\) .*/\1/p')
      with=$(printf '%s\n' "$pkg"; minus "$full" "$(minus "$full" "$(sed 's/[<>=~@].*//' /etc/apk/world)")" | grep -vxF -- "$pkg") ;;
    flatpak) with=$pkg full=$pkg ;;
  esac
  has "$with" "$pkg" && has "$full" "$pkg" || return 1
  needs=$(minus "$with" "$pkg")
  parts=$(minus "$(minus "$full" "$with")" "$loose")
  # Something else goes along, and there are apps among what looks unneeded then
  wanted=
  [ -z "$needs" ] || wanted=$(app_files $parts | while IFS= read -r f; do owner "$f"; done | sort -u)
}
# They're wanted for themselves from now on, not as a part of something
mark() {
  case $pm in
    apt-get) apt-mark manual "$@" ;;
    dnf) dnf -y mark user "$@" || dnf -y mark install "$@" ;;
    pacman) pacman -D --asexplicit "$@" ;;
    zypper) for p in "$@"; do sed -i "/^$p\$/d" /var/lib/zypp/AutoInstalled; done ;;
    apk) apk add "$@" ;;
  esac >>"$log" 2>&1
}

version() {
  case $pm in
    apt-get) dpkg-query -W -f '${Version}\n' "$pkg" ;;
    dnf|zypper) rpm -q --qf '%{VERSION}\n' "$pkg" ;;
    pacman) pacman -Q "$pkg" | awk '{ print $2 }' ;;
    apk) apk info -v 2>/dev/null | sed -n "s/^$(printf '%s' "$pkg" | sed 's/[.+]/\\&/g')-\([0-9][^-]*-r[0-9]*\)\$/\1/p" ;;
    flatpak) flatpak info --system "$pkg" | sed -n 's/^ *Version: *//p' ;;
  esac 2>/dev/null | head -n 1
}
bytes() {
  case $pm in
    apt-get) dpkg-query -W -f '${Installed-Size}\n' "$@" | awk '{ s += $1 } END { printf "%.0f\n", s * 1024 }' ;;
    dnf|zypper) rpm -q --qf '%{SIZE}\n' "$@" | awk '{ s += $1 } END { printf "%.0f\n", s }' ;;
    pacman) pacman -Qi "$@" | awk '/^Installed Size/ { print $(NF - 1), $NF }' | units ;;
    apk) apk info -s "$@" | awk 'NF == 2 && $1 ~ /^[0-9.]+$/ { print }' | units ;;
    flatpak) echo 0 ;;
  esac 2>/dev/null
}
units() { awk '{ m = $2 ~ /^G/ ? 1073741824 : $2 ~ /^M/ ? 1048576 : $2 ~ /^[Kk]/ ? 1024 : 1; s += $1 * m } END { printf "%.0f\n", s }'; }
files() {
  [ $# -gt 0 ] || return 0
  case $pm in
    apt-get) dpkg-query -L "$@" ;;
    dnf|zypper) rpm -ql "$@" ;;
    pacman) pacman -Qlq "$@" ;;
    apk) apk info -L "$@" | sed 's#^/*#/#' ;;
  esac 2>/dev/null
}
# The other apps with an entry in these packages, and the names they show
app_files() {
  files "$@" | grep '^/usr/\(local/\)\{0,1\}share/applications/[^/]*\.desktop$' | sort -u | while IFS= read -r f; do
    [ "$f" != "$file" ] && [ -f "$f" ] && ! grep -q '^\(NoDisplay\|Hidden\) *= *true\|^OnlyShowIn' "$f" || continue
    printf '%s\n' "$f"
  done
}
apps() { app_files "$@" | while IFS= read -r f; do sed -n 's/^Name *= *//p' "$f" | head -n 1; done | sort -u; }

# Its turn, but no waiting like an install does (begin): apt in the box's terminal may
# be asking something, and the person is looking at the Uninstall card
if [ "$do" = remove ]; then
  exec 9>/run/ferrix-install.lock; bn=0
  until turn && ! others; do bn=$((bn+1)); [ "$bn" -lt 5 ] || end busy; sleep 1; done
fi
pkg=$(owner "$file")
[ -n "$pkg" ] || { [ "$do" != look ] || still; end hand; }
say "package $pkg"
plan || stuck
for v in $vital; do ! has "$with" "$v" || { say "why $v"; end vital; }; done
if [ $pm = apt-get ] && dpkg-query -W -f '${Essential} ${Protected}\n' $with 2>/dev/null | grep -q yes; then end vital; fi

if [ "$do" = look ]; then
  say "version $(version)"
  each needs "$needs"
  # (how many parts are left once those apps are marked shows only when it's done)
  if [ -n "$wanted" ]; then say "some parts"; parts=; fi
  each part "$parts"
  each app "$(apps $pkg $needs $parts)"
  say "bytes $(bytes $pkg $needs $parts)"
  end package
fi

# Nothing goes that the person wasn't shown
for n in $needs; do case ",$shown," in *",$n,"*) ;; *) say "why $n"; end changed ;; esac; done
if [ -n "$wanted" ]; then
  mark $wanted
  plan && [ -z "$wanted" ] || stuck
fi
: >"$log"
case $pm in
  apt-get) pm apt-get -o Dir::State::Lists="$none" purge -y -q "$pkg" $parts ;;
  dnf) pm dnf -y remove "$pkg" ;;
  pacman) pm pacman -Rncs --noconfirm "$pkg" ;;
  zypper) pm zypper -n remove --clean-deps "$pkg" ;;
  apk) pm apk del -r "$pkg" ;;
  flatpak) pm flatpak uninstall --system -y --noninteractive "$pkg" ;;
esac >"$log" 2>&1
# (zypper's 100 to 103 are news, such as "restart something", not failures)
r=$?; [ $pm != zypper ] || [ $r -lt 100 ] || [ $r -gt 103 ] || r=0
if [ $r != 0 ] || [ -f "$file" ]; then stuck; fi
[ $pm != apt-get ] || pm apt-get clean >/dev/null 2>&1
still
end package
)SH");
}

BoxAppLook readLook(const QString &output)
{
    BoxAppLook l;
    for (const QString &raw : output.split(u'\n')) {
        if (!raw.startsWith(QLatin1String("@@"))) continue;   // what the package manager said on the way
        const QString what = raw.section(u' ', 0, 0).mid(2), rest = raw.section(u' ', 1).trimmed();
        if (what == QLatin1String("state")) l.state = rest;
        else if (what == QLatin1String("package")) l.package = rest;
        else if (what == QLatin1String("version")) l.version = rest;
        else if (what == QLatin1String("why")) l.why = rest;
        else if (what == QLatin1String("bytes")) l.bytes = rest.toLongLong();
        else if (what == QLatin1String("some")) l.someParts = true;
        else if (rest.isEmpty()) continue;
        else if (what == QLatin1String("needs")) l.needs << rest;
        else if (what == QLatin1String("part")) l.parts << rest;
        else if (what == QLatin1String("app")) l.apps << rest;
        else if (what == QLatin1String("still")) l.still << rest;
    }
    if (l.state.isEmpty()) l.state = QStringLiteral("stuck");
    return l;
}

QJsonObject BoxAppLook::json() const
{
    return {{"state", state}, {"package", package}, {"version", version}, {"why", why}, {"needs", QJsonArray::fromStringList(needs)},
            {"parts", int(parts.size())}, {"someParts", someParts}, {"apps", QJsonArray::fromStringList(apps)}, {"bytes", double(bytes)}};
}

bool plainName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_][^/\\x00-\\x1f]*$"));
    return name.size() < 200 && re.match(name).hasMatch();
}
}
