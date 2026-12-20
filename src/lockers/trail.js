.pragma library

// Where Back goes in Lockers: the places before the one on screen, oldest
// first. A place is { page, selected, ... }: Main.qml puts the tab and what a
// form started with in it too, and they come back as they were.
// (tested by tests/tst_lockerstrail.cpp)

function same(a, b) { return a.page === b.page && a.selected === b.selected }

// Never the same place twice in a row, nor the one on screen at the end
function tidy(places, here) {
    const kept = []
    for (const s of places.concat([here]))
        if (kept.length === 0 || !same(kept[kept.length - 1], s)) kept.push(s)
    return kept.slice(0, -1).slice(-50)
}

// One step back: { to, places }. A container, box, machine or project may have
// gone meanwhile (there says so); then the place before it. Nothing left: to is null
function back(places, here, there) {
    let left = places
    while (left.length > 0) {
        const s = left[left.length - 1]
        left = left.slice(0, -1)
        if (!same(s, here) && there(s)) return { to: s, places: tidy(left, s) }
    }
    return { to: null, places: [] }
}

// A form that made what it was for isn't a place to go back to
function withoutPage(places, here, page) { return tidy(places.filter(s => s.page !== page), here) }
// Nor is something removed
function without(places, here, gone) { return tidy(places.filter(s => !same(s, gone)), here) }
