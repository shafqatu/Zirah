#!/bin/bash
# The watching, tried on a folder of its own (as root, in the build VM):
#   sudo src/versions/tests/trial.sh BUILD/versions/zirah-versions-trial UID
# Each case changes a file the way some program does, then asks what's on its
# shelf. Everything is made in /var/tmp/zirah-vertest and removed after.
set -e
TRIAL=$1; U=$2; T=/var/tmp/zirah-vertest
[ "$(id -u)" = 0 ] && [ -x "$TRIAL" ] && [ -n "$U" ] || { echo "usage: sudo $0 TRIAL UID"; exit 2; }
rm -rf --one-file-system $T; mkdir -p $T/home $T/store; cp "$TRIAL" $T/trial; chown "$U" $T/home; chmod 755 $T; chmod 700 $T/home
H=$T/home
as() { setpriv --reuid "$U" --regid "$U" --clear-groups --no-new-privs bash -c "cd $H; $1"; }
nap() { python3 -c "import time; time.sleep($1)"; }
# Files as a person has them, saved a while ago (minutes, oldest first)
as 'mkdir -p Documents/deep .config Clouds .local/share/Trash/files node_modules; i=200
    for f in plain safe sed inplace truncate vim git append exchange renamed trashed openonly touched gone deep/moved keep unlinked binned linked twice; do echo "$f: the old words" > Documents/$f.txt; touch -d "$((i--)) minutes ago" Documents/$f.txt; done
    echo one > .config/settings; echo one > Clouds/c.txt; echo one > node_modules/n.txt; echo one > Documents/x.part; ln Documents/twice.txt Documents/other-name.txt; head -c 80000000 /dev/urandom > Documents/big.bin; touch -d "3 hours ago" Documents/big.bin'
# With the service's own powers and no more (data/zirah-versiond.service): what needs another one shows here
mkfifo $T/in; setpriv --bounding-set -all,+sys_admin,+dac_read_search,+sys_ptrace --no-new-privs $T/trial $H $T/store "$U" < $T/in > $T/log 2>&1 & exec 9> $T/in
for _ in $(seq 50); do grep -q "watching" $T/log && break; nap 0.1; done
ask() { echo "$1" >&9; }
shelf() { echo "$H/Documents/$1" >&9; }
trap 'exec 9>&-; nap 0.3; pkill -x zirah-versions || true; rm -rf --one-file-system $T' EXIT

as 'echo "new" > Documents/plain.txt'
as 'cat Documents/safe.txt > /dev/null; echo "new" > Documents/.safe.new; mv Documents/.safe.new Documents/safe.txt'
as 'sed -i s/old/new/ Documents/sed.txt'
as 'python3 -c "f=open(\"Documents/inplace.txt\",\"r+\"); f.write(\"XXXX\")"'
as 'truncate -s 0 Documents/truncate.txt'
# An editor that sets the old one aside under a backup name, writes a new one, then deletes the backup
as 'python3 -c "
import os; d=\"Documents/\"
os.rename(d+\"vim.txt\", d+\"vim.txt~\"); open(d+\"vim.txt\",\"w\").write(\"new\"); os.unlink(d+\"vim.txt~\")
# Deleted and written anew (git)
os.unlink(d+\"git.txt\"); open(d+\"git.txt\",\"w\").write(\"new\")
# Two names swapped at once (renameat2 with RENAME_EXCHANGE)
import ctypes; open(d+\".swap\",\"w\").write(\"new\"); ctypes.CDLL(None).renameat2(-100, (d+\".swap\").encode(), -100, (d+\"exchange.txt\").encode(), 2)"'
as 'echo more >> Documents/append.txt'
as 'echo v2 > Documents/renamed.txt; mv Documents/renamed.txt Documents/renamed-now.txt'
as 'echo v2 > Documents/deep/moved.txt; mv Documents/deep Documents/deeper'
as 'echo v2 > Documents/trashed.txt; mv Documents/trashed.txt .local/share/Trash/files/trashed.txt'
# Moved the way Qt does it: another name, then the old one goes. And a file that has had two names all along
as 'echo v2 > Documents/binned.txt; ln Documents/binned.txt .local/share/Trash/files/binned.txt; rm Documents/binned.txt'
as 'echo v2 > Documents/linked.txt; ln Documents/linked.txt Documents/linked-now.txt; rm Documents/linked.txt'
as 'echo v2 > Documents/twice.txt; rm Documents/twice.txt'
as 'echo v2 > Documents/gone.txt; mv Documents/gone.txt .local/share/Trash/files/gone.txt; rm .local/share/Trash/files/gone.txt'
as 'echo v2 > Documents/unlinked.txt; rm Documents/unlinked.txt'
as 'python3 -c "f=open(\"Documents/openonly.txt\",\"r+\"); f.close()"'
as 'touch Documents/touched.txt'
as 'echo two > .config/settings; echo two > Clouds/c.txt; echo two > node_modules/n.txt; echo two > Documents/x.part'
as 'python3 -c "
import time; a=time.time(); f=open(\"Documents/big.bin\",\"r+b\"); b=time.time(); f.write(b\"x\"); f.close(); print(\"80 MB file, opened to write in %.0f ms\" % ((b-a)*1000))"'
as 'mkdir -p Documents/new/inner; echo one > Documents/new/inner/n.txt; touch -d "1 hour ago" Documents/new/inner/n.txt'
# A new file as Qt writes it: without a name, then named in one go (the first in a folder just made, too);
# the second save goes by another name and over the first
qtsave() { as "python3 -c \"
import os, ctypes
d='Documents/$1'; os.makedirs(os.path.dirname(d), exist_ok=True)
fd=os.open(os.path.dirname(d), os.O_TMPFILE|os.O_RDWR, 0o644); os.write(fd, b'$2'); to=d if not os.path.exists(d) else d+'.AbCdEf'
ctypes.CDLL(None).linkat(-100, b'/proc/self/fd/%d'%fd, -100, to.encode(), 0x400); to!=d and os.rename(to, d); os.close(fd)\""; }
qtsave fresh/born.txt "born in a new folder"; qtsave born.txt "born here"
nap 0.6
as 'echo two > Documents/new/inner/n.txt'
qtsave fresh/born.txt two; qtsave born.txt two
ask "keep $H/Documents/keep.txt"
nap 0.8
for f in plain safe sed inplace truncate vim git exchange append renamed renamed-now deeper/moved trashed openonly touched unlinked keep linked linked-now twice big new/inner/n born fresh/born; do case $f in big) shelf big.bin;; *) shelf $f.txt;; esac; done
ask "$H/.local/share/Trash/files/trashed.txt"; ask "$H/.local/share/Trash/files/binned.txt"; ask "$H/.local/share/Trash/files/gone.txt"
for f in .config/settings Clouds/c.txt node_modules/n.txt Documents/x.part; do ask "$H/$f"; done
ask state
# Back from the Trash
as 'mv .local/share/Trash/files/trashed.txt Documents/trashed.txt'; nap 0.3; shelf trashed.txt
# The Trash deleted altogether, and made anew by what moves something there
rm -rf $H/.local/share/Trash; as 'echo v2 > Documents/keep.txt; mkdir -p .local/share/Trash/files; ln Documents/keep.txt .local/share/Trash/files/keep.txt; rm Documents/keep.txt'; nap 0.4
ask "$H/.local/share/Trash/files/binned.txt"; ask "$H/.local/share/Trash/files/keep.txt"; as 'rm .local/share/Trash/files/keep.txt'; nap 0.3; ask "$H/.local/share/Trash/files/keep.txt"
# Asleep: nothing is asked, nothing waits; awake again
ask pause; nap 0.2; as 'echo asleep > Documents/safe.txt'; ask resume; nap 0.3; as 'echo "a longer one, awake" > Documents/safe.txt'; nap 0.4; shelf safe.txt
# What it costs
as 'for i in $(seq 400); do echo "file $i" > Documents/s$i.txt; done'; nap 0.5
as 'python3 -c "
import time
for what in (\"first\",\"second\"):
    a=time.time()
    for i in range(1,401): open(\"Documents/s%d.txt\"%i).read()
    print(\"400 small files read (%s time): %.3f ms each\"%(what,(time.time()-a)*2.5))
a=time.time()
for i in range(1,401): open(\"Documents/s%d.txt\"%i,\"w\").write(\"changed %d\"%i)
print(\"400 small files written over: %.3f ms each\"%((time.time()-a)*2.5))"'
nap 1.5; ask state; nap 0.3
# Opened to write and closed, again and again, with no change: copied the first time only. Then changed
# in place (the same size: too big to read again), and a small one the same way
# (made new, their times set back without opening them: touch opens a file to write, and that's copied)
as 'python3 -c "
import os, time
open(\"Documents/again.bin\",\"wb\").write(os.urandom(8000000))
for f in (\"again\",\"spared\",\"swapped\",\"touchy\",\"often\",\"log\"): open(\"Documents/%s.txt\" % f,\"w\").write(\"%s: the old words\\n\" % f)
t = time.time() - 7200
for f in (\"again.bin\",\"again.txt\",\"spared.txt\",\"swapped.txt\",\"touchy.txt\",\"often.txt\",\"log.txt\"): os.utime(\"Documents/\" + f, (t, t))"'
nap 0.5
as 'python3 -c "
import time
w=0
for i in range(10): a=time.time(); open(\"Documents/again.bin\",\"r+b\").close(); w+=time.time()-a; time.sleep(0.25)
print(\"8 MB file, opened to write and closed 10 times: %.0f ms waited\" % (w*1000))
for i in range(5): open(\"Documents/again.txt\",\"r+\").close(); time.sleep(0.05)
time.sleep(0.3)
f=open(\"Documents/again.bin\",\"r+b\"); f.write(b\"changed\"); f.close()
f=open(\"Documents/again.txt\",\"r+\"); f.write(\"AGAIN\"); f.close()"'
# Left as it was, then deleted; and put over by a new one (a safe save)
as 'python3 -c "open(\"Documents/spared.txt\",\"r+\").close(); open(\"Documents/swapped.txt\",\"r+\").close()"'; nap 0.3
as 'rm Documents/spared.txt; echo new > Documents/.swapped.new; mv Documents/.swapped.new Documents/swapped.txt'
# Written over with the very same words, three times, then changed
as 'for i in 1 2 3; do echo "touchy: the old words" > Documents/touchy.txt; python3 -c "import time; time.sleep(0.2)"; done; echo "touchy: new" > Documents/touchy.txt'
# A log added to twice, and a file changed three times within a second (copied once: kept as it was before)
as 'echo one >> Documents/log.txt; python3 -c "import time; time.sleep(0.3)"; echo two >> Documents/log.txt
    for i in 1 2 3; do echo "often: $i" > Documents/often.txt; python3 -c "import time; time.sleep(0.1)"; done'
# A big one (once an hour) opened to write twice with no change, only touched (no opening), then changed in
# place: what it said is kept. And a small one written to, its time set back after (as rsync -t does): what it said is kept
as 'python3 -c "
import os, time
open(\"Documents/bigagain.bin\",\"wb\").write(os.urandom(60000000))
open(\"Documents/setback.txt\",\"w\").write(\"setback: the old words\\n\")
t = time.time() - 7200
for f in (\"bigagain.bin\", \"setback.txt\"): os.utime(\"Documents/\" + f, (t, t))
time.sleep(0.5)
for i in range(2): open(\"Documents/bigagain.bin\",\"r+b\").close(); time.sleep(0.3)
os.utime(\"Documents/bigagain.bin\", (t + 60, t + 60)); time.sleep(0.3)
f=open(\"Documents/bigagain.bin\",\"r+b\"); f.write(b\"changed\"); f.close()
st = os.stat(\"Documents/setback.txt\")
f=open(\"Documents/setback.txt\",\"r+\"); f.write(\"SETBACK\"); f.close()
os.utime(\"Documents/setback.txt\", ns=(st.st_atime_ns, st.st_mtime_ns))"'
nap 0.8
for f in again.bin again.txt spared.txt swapped.txt touchy.txt log.txt often.txt bigagain.bin setback.txt; do shelf $f; done
ask state; nap 0.3
grep -v "^zirah.versions" $T/log
