// The six Zirah themes, as much of them as the add-on's panels use: the
// board's theme tokens (popups, buttons, selection) and the derived values
// from the "Passwords in Firefox" board, with Theme.qml's fonts. The bridge
// sends the person's theme from ~/.config/zirah/shell.json.
//
// Loaded by the background page (toolbar icon) and as a content script
// (the panels). Values only ever come from this table or are checked here,
// because they go into CSS.
"use strict";

var ZirahLook = (() => {
  const bevel = "inset 2px 2px 0 #E6E8EE, inset -2px -2px 0 #5E6373";
  const ridge = "inset 1px 1px 0 #FFFFFF, inset -1px -1px 0 #888888";
  const frosted = {
    font: "'Inter', system-ui, sans-serif", text: "#0F172A", muted: "#475569", accent: "#2563EB",
    popSolid: "#FFFFFF", popBorder: "1px solid rgba(255,255,255,0.7)", popRadius: 10,
    popShadow: "0 16px 40px rgba(15,23,42,0.16), 0 1px 3px rgba(15,23,42,0.08)",
    sBg: "#FFFFFF", sText: "#0F172A", sBorder: "1px solid rgba(15,23,42,0.15)", sShadow: "none",
    pBg: null, pText: "#FFFFFF", pBorder: "none", pRadius: 6, pShadow: "none",
    selBg: null, selText: "#0F172A", winRadius: 6, chromeText: "#0F172A"
  };
  const themes = {
    "Frosted": frosted,
    // Clear window glass, green at its edges (0.9.14; charcoal until 0.9.13)
    "Glass": {
      ...frosted, text: "#0B1A17", muted: "#35504A", accent: "#2563EB",
      popSolid: "#F4FBF8", popBorder: "1px solid rgba(40,130,108,0.45)", popRadius: 12,
      popShadow: "inset 0 1px 0 rgba(255,255,255,0.75), 0 16px 40px rgba(20,70,60,0.18)",
      sBg: "radial-gradient(circle at 50% 30%, #FFFFFF, rgba(228,246,240,0.95) 55%, rgba(160,210,196,0.95))",
      sText: "#123A32", sBorder: "1px solid rgba(24,100,82,0.5)",
      pBg: "linear-gradient(180deg, #3B82F6 0%, #1D4ED8 50%, #1E40AF 51%, #1E3A8A 100%)",
      pBorder: "1px solid rgba(20,60,120,0.5)", pShadow: "inset 0 1px 0 rgba(255,255,255,0.4)",
      selBg: "rgba(255,255,255,0.22)", selText: "#FFFFFF", winRadius: 8, chromeText: "#F8FAFC"
    },
    "Gel": {
      ...frosted, text: "#111827", muted: "#4B5563", accent: "#1E6FE0",
      popSolid: "#FAFBFD", popBorder: "1px solid #B9C0CB", popRadius: 8, popShadow: "0 10px 30px rgba(0,0,0,0.35)",
      sBg: "linear-gradient(180deg, #FFFFFF 0%, #EEF1F5 50%, #E1E6ED 51%, #F4F6F9 100%)", sText: "#111827",
      sBorder: "1px solid #9AA4B2", sShadow: "0 1px 1px rgba(0,0,0,0.12)",
      pBg: "linear-gradient(180deg, #A8CCFF 0%, #4C8DF0 48%, #2A6BD8 52%, #5FA0F5 100%)", pText: "#FFFFFF",
      pBorder: "1px solid #2458B8", pRadius: 14, pShadow: "0 1px 2px rgba(0,0,0,0.35), inset 0 1px 0 rgba(255,255,255,0.6)",
      selBg: "linear-gradient(180deg, #6AA4F0 0%, #2F72DA 100%)", selText: "#FFFFFF", winRadius: 8, chromeText: "#111827"
    },
    "Unix Classic": {
      ...frosted, font: "'IBM Plex Sans', 'Helvetica Neue', Arial, sans-serif", text: "#111111", muted: "#2F3440", accent: "#5D6F99",
      popSolid: "#B4B8C5", popBorder: "1px solid #2A2D38", popRadius: 0, popShadow: bevel + ", 3px 3px 0 rgba(0,0,0,0.35)",
      sBg: "#B4B8C5", sText: "#111111", sBorder: "1px solid #2A2D38", sShadow: bevel,
      pBg: "#B4B8C5", pText: "#111111", pBorder: "2px solid #111111", pRadius: 0, pShadow: bevel,
      selBg: "#5D6F99", selText: "#FFFFFF", winRadius: 0, chromeText: "#111111"
    },
    "Gray Classic": {
      ...frosted, font: "'Chivo', 'Helvetica Neue', Arial, sans-serif", text: "#000000", muted: "#3A3A3A", accent: "#4A4AC4",
      popSolid: "#E3E3E3", popBorder: "1px solid #000000", popRadius: 0, popShadow: ridge + ", 2px 2px 0 rgba(0,0,0,0.35)",
      sBg: "linear-gradient(180deg, #F4F4F4 0%, #CFCFCF 100%)", sText: "#000000", sBorder: "1px solid #000000", sShadow: "none",
      pBg: "linear-gradient(180deg, #F4F4F4 0%, #CFCFCF 100%)", pText: "#000000", pBorder: "1px solid #000000", pRadius: 4,
      pShadow: "0 0 0 2px #E3E3E3, 0 0 0 3px #000000",
      selBg: "#4A4AC4", selText: "#FFFFFF", winRadius: 0, chromeText: "#000000"
    },
    "Mono": {
      ...frosted, font: "'Pixelify Sans', 'Courier New', monospace", text: "#000000", muted: "#000000", accent: "#000000",
      popSolid: "#FFFFFF", popBorder: "1px solid #000000", popRadius: 0, popShadow: "2px 2px 0 #000000",
      sBg: "#FFFFFF", sText: "#000000", sBorder: "1px solid #000000", sShadow: "none",
      pBg: "#FFFFFF", pText: "#000000", pBorder: "2px solid #000000", pRadius: 8, pShadow: "0 0 0 2px #FFFFFF, 0 0 0 3px #000000",
      selBg: "#000000", selText: "#FFFFFF", winRadius: 0, chromeText: "#000000"
    }
  };
  // Site tiles, as in the Passwords app: a letter on a colour from the name.
  const palette = ["#2563EB", "#7C3AED", "#0F766E", "#DB2777", "#B45309", "#475569", "#0891B2", "#65A30D"];
  const scales = { "Small": 0.9, "Default": 1, "Large": 1.15, "Larger": 1.3 };
  const hex = /^#[0-9A-Fa-f]{6}$/;
  const family = /^[\p{L}\p{N} ._-]{1,64}$/u;

  function rgba(color, alpha) {
    const n = parseInt(color.slice(1), 16);
    return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${alpha})`;
  }

  /** What the bridge sent, checked; anything odd becomes the default. */
  function clean(look) {
    const l = look && typeof look === "object" ? look : {};
    return {
      theme: Object.prototype.hasOwnProperty.call(themes, l.theme) ? l.theme : "Frosted",
      accent: typeof l.accent === "string" && hex.test(l.accent) ? l.accent : "",
      uiFont: typeof l.uiFont === "string" && family.test(l.uiFont) ? l.uiFont : "",
      textSize: Object.prototype.hasOwnProperty.call(scales, l.textSize) ? l.textSize : "Default",
      reduceMotion: l.reduceMotion === true
    };
  }

  /** The tokens the panels draw with. */
  function tokens(look) {
    const l = clean(look);
    const t = themes[l.theme];
    const mono = l.theme === "Mono";
    const square = t.winRadius === 0;
    let accent = mono ? "#000000" : t.accent;
    if (l.theme === "Frosted" && l.accent) accent = l.accent;
    return {
      theme: l.theme, dark: false, mono,
      font: l.uiFont ? `'${l.uiFont}', ${t.font}` : t.font,
      monoFont: "'JetBrains Mono', 'DejaVu Sans Mono', monospace",
      scale: scales[l.textSize], motion: !l.reduceMotion,
      text: t.text, muted: t.muted, accent,
      popBg: t.popSolid, popBorder: t.popBorder, popRadius: t.popRadius, popShadow: t.popShadow,
      line: "rgba(15,23,42,0.12)",
      codeBg: mono ? "#E5E5E5" : "rgba(15,23,42,0.06)",
      ir: square ? 0 : 7,
      sBg: t.sBg, sText: t.sText, sBorder: t.sBorder, sShadow: t.sShadow,
      pBg: t.pBg || accent, pText: t.pText, pBorder: t.pBorder, pRadius: t.pRadius, pShadow: t.pShadow,
      // Frosted's selection follows its accent (Theme.qml: the accent at 12 %)
      selBg: t.selBg || rgba(accent, 0.12), selText: t.selBg ? t.selText : t.text,
      chromeText: t.chromeText,
      warn: mono ? "#000000" : "#B45309"
    };
  }

  function tile(name, tk) {
    let h = 0;
    for (const ch of String(name)) h = (h * 31 + ch.charCodeAt(0)) & 0xffff;
    return tk.mono ? { bg: "#FFFFFF", ink: "#000000", border: "1px solid #000000" }
                   : { bg: palette[h % palette.length], ink: "#FFFFFF", border: "none" };
  }

  return { clean, tokens, tile, themes: Object.keys(themes) };
})();
