.pragma library
// Where the professor's pictures come from: every window that shows him asks
// here. He stays as he is (the legal review, 21 Dec 2026: no redraw), drawn
// by branding/professor/draw/prof.cpp into /usr/share/zirah/professor/
// <move>-(ink|pen).webp: animated, 360 × 360, ink in colour, pen in Mono.
// The moves: books, calm, draws, face, happy, hello, idea, reads, sad,
// sleepy, surprised, talking, thinking, waiting, watch. Keep to the rules in
// docs/design.md ("The professor"): never a real person's name for him, no
// famous formulas, poses or photos, no paid features with him in them.
// `drawn` false shows each window's stand-in (a mortarboard) instead.

var drawn = true
var dir = "file:///usr/share/zirah/professor/"

/** His face for a small picture beside an answer ("" = the stand-in) */
function face(mono) {
    return drawn ? dir + "face-" + (mono ? "pen" : "ink") + ".webp" : ""
}

/** One of his moves, played by Zirah.Ui's Professor ("" = the stand-in) */
function move(name, mono) {
    return drawn ? dir + name + "-" + (mono ? "pen" : "ink") + ".webp" : ""
}

/** The stand-in: a mortarboard, as a 24-unit line path */
var mortarboard = "M2 9.5L12 5l10 4.5L12 14z M6 11.5v4.2c0 1.5 2.7 2.8 6 2.8s6-1.3 6-2.8v-4.2 M22 9.5v5"
