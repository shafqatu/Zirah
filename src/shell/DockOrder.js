.pragma library

// Putting the dock's apps in another order by dragging them (Dock.qml). The
// dock shows the kept apps first, in the saved order, then open ones that
// aren't kept: `count` tiles, the first `kept` of them kept ones. Everything
// is along the dock, so it's the same along the bottom and down a side.

// Which place the pointer is over, or -1 when letting go there changes nothing.
//   along    the pointer, from the dock window's start
//   length   the dock window's length; slot: one app's; sep: the line's before the Trash
//   from     the dragged app's tile, -1 when it isn't in the dock (from the launcher)
//   ownTile  it was picked up in the dock itself
// Worked out from the dock at rest, not from where the tiles stand while they
// make room: they'd move away from under the pointer and back again.
function placeAt(along, length, slot, sep, count, kept, from, ownTile) {
    const cells = count + (from < 0 ? 1 : 0)        // a place opens for one from outside
    const total = (cells + 2) * slot + sep          // and All apps, the line and the Trash
    const room = length - 40
    const f = total > room ? Math.max(0.2, room / total) : 1     // as Dock.qml's layout squeezes
    const place = Math.max(0, Math.floor((along - (length - total * f) / 2) / (slot * f)))
    if (from >= 0 && from < kept) return Math.min(place, kept - 1)
    // An open app that isn't kept: among the kept ones it's kept there from now
    // on; among the others nothing changes (they're in the order they opened)
    if (ownTile && place >= kept) return -1
    return Math.min(place, kept)
}

// The tiles in the order they stand in while one is dragged: each one's number
// in the dock's list, -1 for the place kept open for an app from outside.
function order(count, from, place) {
    const out = []
    for (let k = 0; k < count; ++k) if (place < 0 || k !== from) out.push(k)
    if (place >= 0) out.splice(place, 0, from)
    return out
}

// The saved list with `id` at that place among the kept apps the dock shows.
//   saved   the list as it is
//   shown   for each of them its id in the dock, "" when it isn't on this computer
//           (those keep their place, for when the app comes back)
function reordered(saved, shown, id, place) {
    const rest = [], ids = []
    let entry = id
    for (let k = 0; k < saved.length; ++k) {
        if (saved[k] === id || shown[k] === id) { entry = saved[k]; continue }
        rest.push(saved[k]); ids.push(shown[k])
    }
    let at = 0
    for (let seen = 0; at < rest.length && seen < place; ++at) if (ids[at] !== "") ++seen
    rest.splice(at, 0, entry)
    return rest
}
