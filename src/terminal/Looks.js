.pragma library

// The terminal's look in each Zirah theme: font, colours, cursor and how
// see-through the page is (only with the Full and Balanced effects, where
// Wayfire blurs what's behind). The 16 colours are the ANSI palette programs
// use: black, red, green, yellow, blue, magenta, cyan, white, then bright.
// Colours with alpha are #AARRGGBB, as QML reads them.

function look(theme, level, accent, night) {
    const solid = level === "Basic"
    const L = {
        "Frosted": {
            font: "JetBrains Mono", size: 14, lineHeight: 1.2, cursorShape: "beam",
            bg: "#0F172A", alpha: 0.92, fg: "#E2E8F0", cursor: accent || "#60A5FA", cursorText: "#0F172A",
            selection: "#553B82F6", selectionText: "",
            palette: ["#1E293B", "#F87171", "#4ADE80", "#FACC15", "#60A5FA", "#C084FC", "#22D3EE", "#CBD5E1",
                      "#64748B", "#FCA5A5", "#86EFAC", "#FDE047", "#93C5FD", "#D8B4FE", "#67E8F9", "#F8FAFC"]
        },
        "Glass": {
            font: "JetBrains Mono", size: 14, lineHeight: 1.2, cursorShape: "block",
            // Smoked green glass, the colour of the pane's edge (0.9.14; charcoal
            // from 2 December 2026, navy before that): a dark page, like Frosted's
            bg: "#0E1816", alpha: 0.8, fg: "#EEF7F4", cursor: "#5EEAD4", cursorText: "#0E1816",
            selection: "#6660A5FA", selectionText: "",
            palette: ["#27272A", "#FB7185", "#34D399", "#FBBF24", "#60A5FA", "#A78BFA", "#22D3EE", "#D4D4D8",
                      "#52525B", "#FDA4AF", "#6EE7B7", "#FCD34D", "#93C5FD", "#C4B5FD", "#67E8F9", "#FFFFFF"]
        },
        "Gel": {
            // White page, like the terminals of that era, glossy blue cursor
            font: "DejaVu Sans Mono", size: 13, lineHeight: 1.2, cursorShape: "block",
            bg: "#FFFFFF", alpha: 0.96, fg: "#111827", cursor: "#2F72DA", cursorText: "#FFFFFF",
            selection: "#B3D4FF", selectionText: "",
            // Green, yellow, cyan and magenta darkened on 2 January 2027, the
            // same hues: each at least 4.5:1 on the white page, the bright ones
            // (bold type) too, and still lighter than the normal ones
            palette: ["#000000", "#C91B00", "#067905", "#7B6609", "#0225C7", "#B613B5", "#04737C", "#8A8A8A",
                      "#686868", "#DF2E25", "#038824", "#936F00", "#3B5BDB", "#C727C8", "#088190", "#3A3A3A"]
        },
        "Unix Classic": {
            // A workstation terminal: IBM 3270 type on dark slate, block cursor
            font: "IBM 3270", size: 16, lineHeight: 1.1, cursorShape: "block",
            bg: "#1C2B31", alpha: 1, fg: "#D9E3E6", cursor: "#8FD6A8", cursorText: "#1C2B31",
            selection: "#5D6F99", selectionText: "#FFFFFF",
            // Red and blue lightened on 2 January 2027, the same hues: at least
            // 4.5:1 on the slate, the bright red still brighter than the red
            palette: ["#000000", "#F85C55", "#5CC26B", "#D7C24A", "#6F90D8", "#C678DD", "#4FB6C2", "#C9D1D9",
                      "#6E7681", "#FE8984", "#8FD6A8", "#F0DA6E", "#93B1F0", "#DDA0F5", "#7FD3DC", "#FFFFFF"]
        },
        "Gray Classic": {
            font: "DejaVu Sans Mono", size: 13, lineHeight: 1.2, cursorShape: "block",
            bg: "#FFFFFF", alpha: 1, fg: "#000000", cursor: "#000000", cursorText: "#FFFFFF",
            selection: "#4A4AC4", selectionText: "#FFFFFF",
            palette: ["#000000", "#B00000", "#007A00", "#8A6A00", "#2B2BB0", "#8A2B8A", "#00707A", "#8E8E8E",
                      "#555555", "#E00000", "#00A000", "#B08800", "#4A4AC4", "#B040B0", "#0090A0", "#303030"]
        },
        "Mono": {
            // One bit: white type on black, every colour drawn white
            font: "Terminus (TTF)", size: 16, lineHeight: 1.1, cursorShape: "block",
            bg: "#000000", alpha: 1, fg: "#FFFFFF", cursor: "#FFFFFF", cursorText: "#000000",
            selection: "#FFFFFF", selectionText: "#000000",
            palette: ["#000000", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF",
                      "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF"]
        }
    }
    const l = Object.assign({}, L[theme] || L["Frosted"])
    // The dark versions: the two themes with a white page get a dark one
    // (Gel Slate, Gray Classic Charcoal); the others are dark already
    if (night && theme === "Gel")
        Object.assign(l, { bg: "#1A1F27", fg: "#E5E7EB", cursor: "#4C8DF0", cursorText: "#FFFFFF", selection: "#664C8DF0",
                           palette: ["#20262E", "#F87171", "#4ADE80", "#FACC15", "#60A5FA", "#C084FC", "#22D3EE", "#D1D5DB",
                                     "#6B7280", "#FCA5A5", "#86EFAC", "#FDE047", "#93C5FD", "#D8B4FE", "#67E8F9", "#F9FAFB"] })
    if (night && theme === "Gray Classic")
        Object.assign(l, { bg: "#1E1E1E", fg: "#F2F2F2", cursor: "#F2F2F2", cursorText: "#1E1E1E", selection: "#7C7CF0",
                           palette: ["#000000", "#FF5A5A", "#4CAF50", "#E0C04A", "#7C7CF0", "#D070D0", "#40C0D0", "#BDBDBD",
                                     "#5A5A5A", "#FF8080", "#70D070", "#F0D870", "#A0A0FF", "#E090E0", "#70E0F0", "#FFFFFF"] })
    l.alpha = solid ? 1 : l.alpha
    return l
}

// Zirah's own colour schemes (10 December 2026), picked in Terminal's Colours
// sheet; "" (Match the desktop) keeps the theme's look above. Seven dark and
// seven light. Text is at least 11:1 against the background and the six
// colours programs use most (red to cyan) at least 4.6:1; the two High
// Contrast ones are for people who need the strongest text.
var SCHEMES = [
    { name: "Vault Night", kind: "dark", bg: "#0E1621", fg: "#D5DEE9", cursor: "#E6B450", selection: "#2B3F57", selectionText: "",
      palette: ["#1A2433", "#F0736B", "#7FD18B", "#E6B450", "#6FA8F2", "#C792EA", "#5FD1D0", "#C3CDD9", "#56677D", "#FF9A92", "#A3E6AC", "#F5CE7A", "#9CC4FF", "#DDB4F5", "#8BE6E4", "#F2F6FA"] },
    { name: "Graphite", kind: "dark", bg: "#1C1C1E", fg: "#E5E5E7", cursor: "#F5F5F7", selection: "#3A3A3F", selectionText: "",
      palette: ["#2C2C2E", "#FF6B6B", "#6BD68A", "#E8C35A", "#6AA9FF", "#D08CF0", "#5CCFE6", "#C7C7CC", "#636366", "#FF8F8F", "#8FE3A6", "#F2D57E", "#93C0FF", "#E0AEF6", "#86DDF0", "#F5F5F7"] },
    { name: "Deep Forest", kind: "dark", bg: "#0F1A15", fg: "#D7E4D9", cursor: "#B5D96B", selection: "#28402F", selectionText: "",
      palette: ["#1B2A22", "#E8735F", "#8CCB6E", "#D9B45A", "#6FB0C9", "#C08FB8", "#66C2A8", "#BCCBBF", "#52685A", "#F49A88", "#AEDE90", "#EACB7E", "#96C9DD", "#D6ADCF", "#8ED8C1", "#EEF5EF"] },
    { name: "Ember", kind: "dark", bg: "#1D1512", fg: "#EEDDCB", cursor: "#FF9E4F", selection: "#4A3226", selectionText: "",
      palette: ["#2A1F1A", "#F2665A", "#A9C96B", "#F0A94B", "#7EA6D9", "#D98CB3", "#6FC2B5", "#D6C3AE", "#6E5A4E", "#FF8C80", "#C3DE8C", "#FFC173", "#A3C2EB", "#EBAECB", "#93D9CD", "#FFF3E6"] },
    { name: "Nightshade", kind: "dark", bg: "#16132B", fg: "#E3DEF7", cursor: "#F48FD8", selection: "#3A3366", selectionText: "",
      palette: ["#221E3D", "#FF7A93", "#7EE0A6", "#F2D27A", "#8AA8FF", "#C99BFF", "#6EDCF0", "#C9C3E3", "#5C5784", "#FF9CB0", "#A2EDC0", "#F8E2A1", "#ADC2FF", "#DCBDFF", "#99E8F6", "#F6F3FF"] },
    { name: "Phosphor", kind: "dark", bg: "#060B07", fg: "#8AF59A", cursor: "#8AF59A", selection: "#1F4A28", selectionText: "",
      palette: ["#0D1A0F", "#5FD16F", "#8AF59A", "#B8FFC2", "#4CBF5D", "#7BE08B", "#A6F7B2", "#8AF59A", "#2E5A35", "#7BE88B", "#A8FFB5", "#D4FFDB", "#66D977", "#95F0A3", "#C0FFCB", "#E6FFEA"] },
    { name: "High Contrast Dark", kind: "dark", bg: "#000000", fg: "#FFFFFF", cursor: "#FFD400", selection: "#1F4FFF", selectionText: "#FFFFFF",
      palette: ["#3A3A3A", "#FF5C5C", "#3DFF7A", "#FFE14D", "#5CA8FF", "#FF7AF5", "#3DF2FF", "#E6E6E6", "#8C8C8C", "#FF8A8A", "#8AFFAE", "#FFF08A", "#94C6FF", "#FFA8F9", "#8AF8FF", "#FFFFFF"] },
    { name: "Paper", kind: "light", bg: "#FBF8F1", fg: "#2C2A26", cursor: "#2C2A26", selection: "#E6DCC4", selectionText: "",
      palette: ["#2C2A26", "#B3261E", "#2E7D32", "#8A6100", "#1F5FAD", "#8E3A9C", "#00727A", "#6B665C", "#8A857A", "#D0362C", "#3C9A41", "#A67600", "#2F76CF", "#A64DB5", "#0A8A93", "#1A1916"] },
    { name: "Morning Steel", kind: "light", bg: "#EEF3F8", fg: "#1E2B3A", cursor: "#2D6CB5", selection: "#C9D9EC", selectionText: "",
      palette: ["#1E2B3A", "#B42318", "#1F7A3F", "#8C5A00", "#1F5FAD", "#7A3EA8", "#0B6E7F", "#5A6878", "#7D8A99", "#D43A2E", "#2A9450", "#A86E00", "#2D74C7", "#9150C2", "#13879B", "#0F1722"] },
    { name: "Sand", kind: "light", bg: "#F3EBDC", fg: "#3A2E22", cursor: "#A0522D", selection: "#E0D0B2", selectionText: "",
      palette: ["#3A2E22", "#A8321E", "#44701A", "#8A5A00", "#2F5E8C", "#8C3F6E", "#2C7469", "#6E5F4E", "#8E7D69", "#C2442D", "#648F2C", "#A36D00", "#3D74A8", "#A3528A", "#36897C", "#241C14"] },
    { name: "Mint", kind: "light", bg: "#EDF6F0", fg: "#1D3328", cursor: "#13795B", selection: "#CBE6D6", selectionText: "",
      palette: ["#1D3328", "#B3261E", "#13795B", "#806000", "#1E5FA8", "#8A3D96", "#0A7078", "#5E7066", "#80948A", "#CF3A2F", "#1D9470", "#997400", "#2C74C2", "#A350AF", "#0E8890", "#10211A"] },
    { name: "Blossom", kind: "light", bg: "#FBF0F3", fg: "#3B2431", cursor: "#C2386E", selection: "#F0D3DE", selectionText: "",
      palette: ["#3B2431", "#B3261E", "#2E7D32", "#8A5C00", "#3156B0", "#A0306E", "#0F6F7A", "#6F5763", "#927884", "#CF3A30", "#3A963F", "#A66F00", "#4169C4", "#BC4483", "#12868F", "#271620"] },
    { name: "Lavender", kind: "light", bg: "#F3F1FA", fg: "#2B2640", cursor: "#6B4FD8", selection: "#DCD5F5", selectionText: "",
      palette: ["#2B2640", "#B3261E", "#2E7D32", "#8A5C00", "#3550C0", "#7B3FC4", "#0F6F7A", "#65607A", "#8A84A0", "#CF3A30", "#3A963F", "#A66F00", "#4A66D6", "#9250DD", "#12868F", "#1A1630"] },
    { name: "High Contrast Light", kind: "light", bg: "#FFFFFF", fg: "#000000", cursor: "#0040FF", selection: "#0040FF", selectionText: "#FFFFFF",
      palette: ["#000000", "#C00000", "#006B00", "#7A5200", "#0033CC", "#8B008B", "#006670", "#4D4D4D", "#595959", "#E00000", "#008A00", "#946300", "#0047FF", "#A800A8", "#007F8C", "#000000"] }
]

// A scheme by name: Zirah's own, or one of yours (TerminalApp.ownSchemes:
// made, from the wallpaper, or from a file; theirs never shadow Zirah's)
function scheme(name, own) {
    // A whole scheme (the one being made in the editor)
    if (name && typeof name === "object") return name.palette && name.palette.length >= 16 ? name : null
    for (let i = 0; i < SCHEMES.length; ++i) if (SCHEMES[i].name === name) return SCHEMES[i]
    const list = own || []
    for (let i = 0; i < list.length; ++i) if (list[i].name === name && list[i].palette && list[i].palette.length >= 16) return list[i]
    return null
}

// The look with a scheme's colours over the theme's (its type, cursor and
// see-through page stay the theme's)
function withScheme(look, name, own) {
    const s = scheme(name, own)
    if (!s) return look
    return Object.assign({}, look, {
        bg: s.bg, fg: s.fg, cursor: s.cursor, cursorText: s.bg,
        selection: s.selection, selectionText: s.selectionText, palette: s.palette, scheme: s.name, light: s.kind === "light",
        // A light page stays nearly solid over a dark backdrop (Glass's page is smoked)
        alpha: s.kind === "light" ? Math.max(look.alpha, 0.95) : look.alpha
    })
}

// Terminal's own pictures (src/terminal/pictures, made into WebP when the image
// is built): the hills at dusk behind a dark page, by day behind a light one,
// and in outline in Mono. "Picture" with none of the person's own uses these.
var PICTURES = "/usr/share/zirah/terminal/pictures/"
function isLight(colour) {
    const s = String(colour).replace("#", "")
    const h = s.length === 8 ? s.slice(2) : s          // #AARRGGBB, as QML writes it
    if (h.length !== 6) return false
    const r = parseInt(h.slice(0, 2), 16), g = parseInt(h.slice(2, 4), 16), b = parseInt(h.slice(4, 6), 16)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b >= 128
}
function hills(pageColour, mono) {
    return PICTURES + (mono ? "hills-outline" : isLight(pageColour) ? "hills-day" : "hills-dusk") + ".webp"
}
function hillsName(path) {
    const n = String(path).split("/").pop()
    return n === "hills-outline.webp" ? qsTr("Hills in outline")
         : n === "hills-day.webp" ? qsTr("Hills by day")
         : n === "hills-dusk.webp" ? qsTr("Hills at dusk") : ""
}
