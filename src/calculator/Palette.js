.pragma library

// Lines on the LCD's graphs: the LCD's ink unless a colour is chosen (a
// worksheet function's "Line Colour", a program's plot(x, y, "red")). Ink
// lines are told apart by style (solid, dashed, dotted); a coloured line is
// solid. Mono never shows colour: every line is ink, told apart by style.
// The colours are dark enough to read on the green glass.

var names = ["", "red", "blue", "green", "orange", "purple"]

var hexes = { red: "#B3261E", blue: "#1D4ED8", green: "#1B6E20", orange: "#C2410C", purple: "#6D28D9" }

function hex(name) { return hexes[name] || "" }

// A function's line: colour and dash (0 solid, 1 dashed, 2 dotted) by its
// place among the drawn functions and its chosen colour
function color(index, name, ink, mono) {
    if (index < 0) return "transparent"
    return mono || !hexes[name] ? String(ink) : hexes[name]
}
function dash(index, name, mono) {
    if (index < 0) return 0
    return mono || !hexes[name] ? index % 3 : 0
}
