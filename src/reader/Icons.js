.pragma library
// Line icons in a 24-unit box (SVG paths), from the Zirah Reader design.

var open = "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
var save = "M12 4v11 M7 10l5 5l5-5 M5 20h14"
var undo = "M9 14L4 9l5-5 M4 9h11a5 5 0 0 1 0 10h-3"
var redo = "M15 14l5-5-5-5 M20 9H9a5 5 0 0 0 0 10h3"
var rotate = "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4"
var rotateLeft = "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4h4"
var pages = "M8 3h10v14H8z M4 7v14h10"
var combine = "M12 3v8 M6 21l6-10 6 10"
var sign = "M3 17c3-6 5 2 8-4s4 4 6 0 3-2 4-1 M3 21h18"
var convert = "M4 7h13l-3-3 M20 17H7l3 3"
var search = "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4"
var finalize = "M12 3l7 3v6c0 4-3 7-7 9-4-2-7-5-7-9V6z M9 12l2 2 4-4"
var inspector = "M4 5h16v14H4z M15 5v14"
var select = "M5 3l14 8-6 2-3 6z"
var pen = "M4 20c3-6 5-2 8-8s4-6 8-8"
var rect = "M4 6h16v12H4z"
var oval = "M12 5a8 7 0 1 0 0 14a8 7 0 1 0 0-14z"
var line = "M5 19L19 5"
var arrow = "M5 19L19 5 M10 5h9v9"
var note = "M4 5h16v11H8l-4 4z"
var text = "M5 6h14 M12 6v14"
var highlight = "M4 20h8 M14 4l6 6-9 9H5v-6z"
var underline = "M7 4v7a5 5 0 0 0 10 0V4 M5 20h14"
var strike = "M5 12h14 M16 7c-1-1.3-2.4-2-4-2-2.5 0-4 1.3-4 3 0 1 .5 1.8 1.5 2.4 M8 17c1 1.3 2.4 2 4 2 2.5 0 4-1.3 4-3"
var redact = "M3 12s3.6-7 9-7 9 7 9 7-3.6 7-9 7-9-7-9-7z M4 4l16 16"
var stamp = "M8 3h8v6l3 4H5l3-4z M5 17h14v3H5z"
var close = "M6 6l12 12 M18 6L6 18"
var plus = "M12 5v14 M5 12h14"
var minus = "M5 12h14"
var up = "M6 15l6-6l6 6"
var down = "M6 9l6 6l6-6"
var leftArrow = "M15 6l-6 6l6 6"
var rightArrow = "M9 6l6 6l-6 6"
var trash = "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13"
var duplicate = "M8 8h12v12H8z M4 16V4h12"
var insert = "M12 8v8 M8 12h8 M4 4h16v16H4z"
var extract = "M14 3h6v6 M20 3l-9 9 M18 14v6H4V6h6"
var copy = "M8 8h12v12H8z M4 16V4h12"
var fitWidth = "M4 12h16 M7 9l-3 3 3 3 M17 9l3 3-3 3"
var markdown = "M3 6h18v12H3z M6 15V9l2.5 3L11 9v6 M14 12l2.5 3 2.5-3 M16.5 9v6"
var picture = "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15 9a1.5 1.5 0 1 0 0.01 0"
var globe = "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c3 3 3 15 0 18 M12 3c-3 3-3 15 0 18"
var lock = "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"
var doc = "M7 3h7l5 5v13H7z M14 3v5h5"
var folder = "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
var contents = "M8 6h12 M8 12h12 M8 18h12 M4 6h.01 M4 12h.01 M4 18h.01"
var grid = "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z"
var check = "M5 12l5 5 9-10"
var draw = "M4 20c3-6 5-2 8-8s4-6 8-8"
var keyboard = "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8"

// The markup tools of the rail, in order
var tools = [
    { id: "select", label: "Select", icon: select },
    { id: "ink", label: "Draw", icon: pen },
    { id: "rect", label: "Rectangle", icon: rect },
    { id: "oval", label: "Oval", icon: oval },
    { id: "line", label: "Line", icon: line },
    { id: "arrow", label: "Arrow", icon: arrow },
    { id: "note", label: "Note", icon: note },
    { id: "text", label: "Text box", icon: text },
    { sep: true },
    { id: "highlight", label: "Highlight", icon: highlight },
    { id: "underline", label: "Underline", icon: underline },
    { id: "strike", label: "Strikethrough", icon: strike },
    { sep: true },
    { id: "redact", label: "Redact", icon: redact },
    { id: "stamp", label: "Signature", icon: stamp }
]

// Annotation colours: a pale one for highlights and notes, a strong one for lines and text
var swatches = [
    { name: "Yellow", fill: "#FDE68A", ink: "#D97706" },
    { name: "Green", fill: "#A7F3D0", ink: "#059669" },
    { name: "Blue", fill: "#BFDBFE", ink: "#2563EB" },
    { name: "Pink", fill: "#FBCFE8", ink: "#DB2777" },
    { name: "Red", fill: "#FCA5A5", ink: "#DC2626" },
    { name: "Black", fill: "#D4D4D4", ink: "#000000" }
]

function usesFill(type) { return type === "highlight" || type === "note" }
function strokeTool(type) { return type === "ink" || type === "rect" || type === "oval" || type === "line" || type === "arrow" }
function markupTool(type) { return type === "highlight" || type === "underline" || type === "strike" }
var refresh = "M4 12a8 8 0 0 1 14-5.3 M18 3v4h-4 M20 12a8 8 0 0 1-14 5.3 M6 21v-4h4"
var scan = "M4 8V5a1 1 0 0 1 1-1h3 M16 4h3a1 1 0 0 1 1 1v3 M20 16v3a1 1 0 0 1-1 1h-3 M8 20H5a1 1 0 0 1-1-1v-3 M3 12h18"
var straighten = "M3 17h18 M5 13l14-4 M12 6v2"
var glass = "M3 10h18v9H3z M3 14h18 M6 6.5h12"
var feeder = "M7 3h10v7H7z M4 10h16v8H4z M8 14h8"
var both = "M7 3h10v7H7z M4 10h16v8H4z M9 14h2 M13 14h2 M10 6.5h4"
var phone = "M8 2h8a2 2 0 0 1 2 2v16a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2z M11 18.5h2"
var wifi = "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
var clock = "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2"
// Zirah Reader's books (4 Dec 2026)
var library = "M4 4h4v16H4z M10 4h4v16h-4z M16.5 4.5l3.8 1-3.8 14.5-3.8-1z"
var bookmark = "M7 3h10v18l-5-4-5 4z"
var highlighter = "M15 4l5 5-8 8H7v-5z M4 20h7 M11 9l4 4"
var dots = "M5 12h.01 M12 12h.01 M19 12h.01"
var moon = "M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"
var book = "M5 4.5A1.5 1.5 0 0 1 6.5 3H19v15H6.5A1.5 1.5 0 0 0 5 19.5z M5 19.5A1.5 1.5 0 0 0 6.5 21H19 M9 7h6"
var chart = "M4 20V10 M10 20V4 M16 20v-7 M22 20H2"
var exportFile = "M12 15V3 M7 8l5-5 5 5 M5 14v6h14v-6"
var firefox = "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 3c3 3 3 15 0 18 M3 12h18"
var spread = "M3 5h8v14H3z M13 5h8v14h-8z"
var single = "M7 4h10v16H7z"
var scroll = "M8 3h8v18H8z M12 8v8 M10 14l2 2 2-2"
var aa = "M3 18l4-11 4 11 M4.5 14h5 M14 18v-5.5a2.5 2.5 0 0 1 5 0V18 M14 15h5"
