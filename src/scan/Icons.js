.pragma library

// Zirah Scan's line icons (24-unit paths, drawn by PathIcon); most are Zirah Reader's own
var open = "M3 19V5h6l2 2h7v3 M3 19l3-9h15l-3 9z"
var save = "M5 4h11l3 3v13H5z M8 4v5h7V4 M8 20v-6h8v6"
var rotate = "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4"
var rotateLeft = "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4h4"
var close = "M6 6l12 12 M18 6L6 18"
var plus = "M12 5v14 M5 12h14"
var minus = "M5 12h14"
var down = "M6 9l6 6l6-6"
var up = "M6 15l6-6l6 6"
var leftArrow = "M15 6l-6 6l6 6"
var rightArrow = "M9 6l6 6l-6 6"
var trash = "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13"
var insert = "M12 8v8 M8 12h8 M4 4h16v16H4z"
var picture = "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15 9a1.5 1.5 0 1 0 0.01 0"
var lock = "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"
var doc = "M7 3h7l5 5v13H7z M14 3v5h5"
var folder = "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"
var check = "M5 12l5 5 9-10"
var refresh = "M4 12a8 8 0 0 1 14-5.3 M18 3v4h-4 M20 12a8 8 0 0 1-14 5.3 M6 21v-4h4"
var scan = "M4 8V5a1 1 0 0 1 1-1h3 M16 4h3a1 1 0 0 1 1 1v3 M20 16v3a1 1 0 0 1-1 1h-3 M8 20H5a1 1 0 0 1-1-1v-3 M3 12h18"
var glass = "M3 13h18v7H3z M3 13l16-7.5 M6.5 16.5h3"
var feeder = "M3 13h18v7H3z M7.5 13V3.5h9V13 M10 7h4 M6.5 16.5h3"
var both = "M3 13h18v7H3z M6 13V3.5h8V13 M16.5 4a3.2 3.2 0 0 1 0 6.4 M18.2 12L16.5 10.4l1.7-1.6 M6.5 16.5h3"
var phone = "M8 2h8a2 2 0 0 1 2 2v16a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2z M11 18.5h2"
var wifi = "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
var clock = "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2"
var finalize = "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4"
var search = "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4"
// The four corners on the quick look, and "Whole glass"
var corners = "M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5"
var pause = "M8 5v14 M16 5v14"
var sliders = "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M16 5v4 M10 15v4"
// The Phone tile: Zirah's phone with a camera's frame (28 Dec 2026)
var phoneCam = "M8 2h8a2 2 0 0 1 2 2v16a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2z M9.5 9V7.5H11 M13 7.5h1.5V9 M14.5 12v1.5H13 M11 13.5H9.5V12 M11 18.5h2"
// Look again (a quick look) and Scan again (this page once more), apart from Turn's round arrows
var eye = "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z"
var scanAgain = "M4 8V5a1 1 0 0 1 1-1h3 M16 4h3a1 1 0 0 1 1 1v3 M8 20H5a1 1 0 0 1-1-1v-3 M3 12h9 M20 15.5a4.5 4.5 0 1 1-1.3-3.2 M20 9.5V12h-2.5"

// One line for every icon in the app: 1.5 px on screen up to 24 px, and in step
// with the size above that (a PathIcon's lineWidth is in its 24-unit box)
function stroke(size) { return Math.max(36 / size, 1.5) }
