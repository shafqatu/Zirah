# Search by meaning: what the parts agree on

Designed on the canvas (SearchMeaning, SearchMeaningAround) and taken as drawn
(18 Dec 2026). Being built; this first part is for travel mode.

## Forgetting a folder (travel mode, locking away)

    zirah-search --forget PATH…      files or folders, absolute or ~/…

or, on the session bus, `org.zirah.Search` /org/zirah/Search:

    Forget(as paths) → s               "" when done, else why not, in words for the person

Everything search keeps about them goes, now: names, words inside, the numbers
for search by meaning, small previews in ~/.cache, "recent" entries, and their
lines in ~/.local/share/recently-used.xbel. It returns when they're gone from
the files on the disk too: deleted rows are overwritten with zeros
(secure_delete), and the write-ahead logs are emptied. (What an SSD keeps in its
spare blocks, nobody can reach from here: the disk's encryption covers that.)

- Exit 0 done, 1 it couldn't (the reason is on stderr), 2 wrong use.
- Safe to run again, and for a folder search never knew.
- Call it after the folder has left the disk. Called before: what's still
  there isn't read again until it's taken away and comes back, or the next
  sign-in. So after a power cut halfway, call it again.
- A folder that comes back (unpacked) is found and read again by itself.
- Nothing about the call is written down: the folder's name isn't kept.
- It waits for the file being read right now, so allow it 30 seconds; a home
  of 50,000 files takes a few seconds.
