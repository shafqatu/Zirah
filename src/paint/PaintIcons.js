.pragma library
// Paint's line icons, in a 24-unit box (the design's PI and I)

var brush = "M18.5 3.5l2 2-8.5 8.5-2-2z M9 13c-2.5 0-4.5 1.8-4.5 4.3 0 1.5-.8 2.7-2 3.2 4.5.5 8.5-1 8.5-5.5"
var pencil = "M4 20l1-5L16 4l4 4L9 19z M14 6l4 4"
var spray = "M7 10h7v11H7z M9 10V7h3v3 M17 6h.01 M20 4h.01 M20 8h.01 M17 10h.01 M20 12h.01"
var eraser = "M8 20h12 M4.5 15.5l9.5-9.5 6 6-7.5 7.5H8z M9.5 10.5l6 6"
var fill = "M5 11l7-7 8 8-7 7z M5 11h15 M20.5 15.5c1 1.6 1.8 2.6 1.8 3.5a1.8 1.8 0 0 1-3.6 0c0-.9.8-1.9 1.8-3.5z"
var shapes = "M4 4h8v8H4z M17 13a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M16 3l5 8h-10z"
var text = "M5 6V4h14v2 M12 4v16 M9 20h6"
var picker = "M15 4l5 5-2 2-5-5z M13 6L5 14v5h5l8-8"
var rect = "M4 7V4h3 M10 4h4 M17 4h3v3 M20 10v4 M20 17v3h-3 M14 20h-4 M7 20H4v-3 M4 14v-4"
var lasso = "M12 4c5 0 9 2.5 9 6s-4 6-9 6c-1.8 0-3.5-.3-4.9-.9 M5.2 14.2C3.8 13.1 3 11.6 3 10c0-3.5 4-6 9-6 M7 15c-1.4 1.5-1 4 1.2 4 1.8 0 2-1.8 1-3"
var wand = "M4 20L15 9 M15 9l2-2 M18 3v3 M21 6h-3 M20.5 10.5L19 9 M12.5 3.5L14 5"
var move = "M12 3v18 M3 12h18 M9 6l3-3 3 3 M9 18l3 3 3-3 M6 9l-3 3 3 3 M18 9l3 3-3 3"
var crop = "M6 2v16h16 M2 6h16v16"
var adjust = "M4 6h9 M17 6h3 M4 12h3 M11 12h9 M4 18h11 M19 18h1 M15 4v4 M9 10v4 M17 16v4"
var filters = "M12 3c4 5 6.5 8 6.5 11.3a6.5 6.5 0 0 1-13 0C5.5 11 8 8 12 3z M9 15a3 3 0 0 0 3 3"
var sameColour = "M12 3c4 5 6 8 6 11a6 6 0 0 1-12 0c0-3 2-6 6-11z"
var scissors = "M4 6a2 2 0 1 0 4 0a2 2 0 1 0-4 0z M4 18a2 2 0 1 0 4 0a2 2 0 1 0-4 0z M7.5 7.5L20 18 M7.5 16.5L20 6"
var invert = "M12 3a9 9 0 1 0 0 18z M12 3a9 9 0 0 1 0 18"

var open = "M3 7.5a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2V18a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
var save = "M5 3h11l3 3v13a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2z M8 3v5h7V3 M8 21v-6h8v6"
var undo = "M9 14L4 9l5-5 M4 9h10a6 6 0 0 1 0 12h-3"
var redo = "M15 14l5-5-5-5 M20 9H10a6 6 0 0 0 0 12h3"
var plus = "M12 5v14 M5 12h14"
var check = "M5 12.5l4.5 4.5L19 7.5"
var copy = "M8 8h12v12H8z M4 16V4h12"
var trash = "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13"
var join = "M12 4v10 M7 9l5 5 5-5 M5 20h14"
var eye = "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z"
var eyeOff = "M3 3l18 18 M10.6 6.2A9.8 9.8 0 0 1 12 6c6.5 0 10 6 10 6a17 17 0 0 1-3.2 3.9 M6.2 7.6A17 17 0 0 0 2 12s3.5 6 10 6c1.6 0 3-.3 4.2-.9"
var lock = "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
var unlock = "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 6.8-1.2"
var down = "M6 9l6 6 6-6"
var link = "M9 7H7a5 5 0 0 0 0 10h2 M15 7h2a5 5 0 0 1 0 10h-2 M8 12h16"
var linkShape = "M9 7H7a5 5 0 0 0 0 10h2 M15 7h2a5 5 0 0 1 0 10h-2 M8 12h8"
var unlinkShape = "M9 7H7a5 5 0 0 0 0 10h2 M15 7h2a5 5 0 0 1 0 10h-2"
var circle = "M3 12a9 9 0 1 0 18 0a9 9 0 1 0-18 0"
var split = "M9 6l-6 6 6 6 M15 6l6 6-6 6"
var folderUp = "M15 18l-6-6 6-6"
var folder = "M3 7.5a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2V18a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
var close = "M6 6l12 12 M18 6L6 18"
var layers = "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5"     // the Layer menu
var image = "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4"   // the Image menu

// The tools on the rail, in order; null is a gap
var rail = [
    { id: "brush", label: "Brush", path: brush, key: "B" },
    { id: "pencil", label: "Pencil", path: pencil, key: "P" },
    { id: "spray", label: "Spray", path: spray, key: "A" },
    { id: "eraser", label: "Eraser", path: eraser, key: "E" },
    { id: "fill", label: "Fill", path: fill, key: "G" },
    { id: "shapes", label: "Shapes", path: shapes, key: "U" },
    { id: "text", label: "Text", path: text, key: "T" },
    { id: "picker", label: "Pick a colour", path: picker, key: "I" },
    null,
    { id: "rect", label: "Select a rectangle", path: rect, key: "M" },
    { id: "lasso", label: "Lasso", path: lasso, key: "L" },
    { id: "wand", label: "Magic wand", path: wand, key: "W" },
    { id: "move", label: "Move", path: move, key: "V" },
    { id: "crop", label: "Crop", path: crop, key: "C" },
    null,
    { id: "adjust", label: "Adjust", path: adjust, key: "" },
    { id: "filters", label: "Filters", path: filters, key: "" }
]

function toolPath(id) {
    for (var i = 0; i < rail.length; ++i) if (rail[i] && rail[i].id === id) return rail[i].path
    if (id === "samecolour") return sameColour
    return brush
}

// Shapes and their outlines in a 60 × 40 box: the rough stroke and the tidied one (the tidy board)
var tidyKinds = [
    { id: "line", rough: "M8 31C18 28 26 24 34 21S46 13 52 10", neat: "M8 30L52 10" },
    { id: "arrow", rough: "M8 32C20 25 32 19 47 13 M39 10L48 12 44 21", neat: "M8 32L48 12 M38 10L48 12 45 22" },
    { id: "rectangle", rough: "M10 9C24 7 40 10 50 9C51 18 49 26 50 32C36 33 22 30 10 32C9 24 11 16 10 9", neat: "M10 9H50V32H10Z" },
    { id: "circle", rough: "M30 7C42 6 50 14 49 21C48 31 40 35 29 34C18 33 11 27 12 19C13 11 21 8 31 9", neat: "M17 20.5a13 13 0 1 0 26 0a13 13 0 1 0-26 0z" },
    { id: "triangle", rough: "M30 6C35 14 42 24 50 33C38 32 22 34 10 33C17 23 24 14 31 7", neat: "M30 6L50 33H10Z" },
    { id: "diamond", rough: "M30 5C36 11 42 15 49 20C43 26 36 30 30 35C24 30 17 25 11 20C18 15 24 10 31 6", neat: "M30 5L49 20 30 35 11 20Z" }
]

// The shapes tool's kinds, in a 24 box
var shapeKinds = [
    { id: "rectangle", path: "M4 6h16v12H4z" },
    { id: "ellipse", path: "M3 12a9 6.5 0 1 0 18 0a9 6.5 0 1 0-18 0" },
    { id: "line", path: "M4 19L20 5" },
    { id: "arrow", path: "M4 19L19 6 M11 6h8v8" },
    { id: "triangle", path: "M12 4l9 16H3z" },
    { id: "diamond", path: "M12 3l9 9-9 9-9-9z" }
]
