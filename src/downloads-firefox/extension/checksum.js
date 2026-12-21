// Finds the checksum a download page shows for the file, so Downloads can
// check the file once it has it. Loaded by the background page; its source is
// run in the page the download came from (tabs.executeScript), so it must stay
// one self-contained function that only reads the page and returns a string.
//
//   zirahFindChecksum({urls: [download address, final address], names: [file names]})
//     → "sha256:<64 hex>", "sha512:<128 hex>" or ""
//
// Where it looks, in order:
//  1. Near the link to the file (the link whose address is the download's, or
//     else whose address or text ends with the file name): the link's row,
//     list item or paragraph, a few levels up, and the one or two blocks right
//     after it ("SHA-256: …" under the link).
//  2. A checksum list: "<hex>  <name>" lines (sha256sum's output, SHA256SUMS
//     files) in a preformatted block, or "SHA256 (<name>) = <hex>" anywhere.
// A wrong checksum would make Downloads call a good file damaged, so it errs
// towards finding nothing: two different checksums where one is looked for,
// or a block that also links to other downloads, count as no answer.
"use strict";

function zirahFindChecksum(args) {
  "use strict";
  const ROWS = ["TR", "LI", "DT", "DD", "P"];
  const MAX_TEXT = 20000;       // text of one block
  const MAX_PAGE = 2000000;     // text of the whole page, for checksum lists
  const MAX_LINKS = 5000;
  const UNSURE = "?";
  // Files that belong with a download rather than being other downloads.
  const COMPANION = /\.(sha1|sha256|sha512|sha256sum|sha512sum|md5|sig|asc|gpg|minisig|torrent|txt|sums)$|sums$/i;
  const PAGE = /\.(html?|php|aspx?|jsp)$/i;

  const urls = args && Array.isArray(args.urls) ? args.urls.filter((u) => typeof u === "string" && u) : [];
  const names = args && Array.isArray(args.names) ? args.names.filter((n) => typeof n === "string" && n.length >= 3) : [];

  function clean(u) {
    try {
      const x = new URL(u, document.baseURI);
      x.hash = "";
      return x.href;
    } catch (e) {
      return "";
    }
  }
  function lastSegment(u) {
    let p;
    try { p = new URL(u, document.baseURI).pathname; } catch (e) { return ""; }
    const s = p.slice(p.lastIndexOf("/") + 1);
    try { return decodeURIComponent(s); } catch (e) { return s; }
  }
  function textOf(el, max) {
    // As shown (innerText): table cells and blocks keep a break between them,
    // where textContent would run "300 MB" and a checksum into one word
    const t = (el && (typeof el.innerText === "string" ? el.innerText : el.textContent)) || "";
    return t.length > max ? t.slice(0, max) : t;
  }
  const targets = new Set(urls.map(clean).filter(Boolean));

  // ---- checksums in a piece of text ---------------------------------------------------------------------
  function found() { return { sha256: new Set(), sha512: new Set() }; }
  function add(f, hex) { (hex.length === 64 ? f.sha256 : f.sha512).add(hex.toLowerCase()); }
  function hashesIn(text) {
    const f = found();
    for (const word of text.match(/[0-9A-Za-z]+/g) || [])
      if ((word.length === 64 || word.length === 128) && /^[0-9A-Fa-f]+$/.test(word)) add(f, word);
    return f;
  }
  /** One checksum (SHA-256 first), null for none, UNSURE for more than one. */
  function pick(f) {
    if (f.sha256.size > 1 || f.sha512.size > 1) return UNSURE;
    if (f.sha256.size === 1) return "sha256:" + f.sha256.values().next().value;
    if (f.sha512.size === 1) return "sha512:" + f.sha512.values().next().value;
    return null;
  }

  // ---- 1. near the link -----------------------------------------------------------------------------------
  function links(root) { return Array.prototype.slice.call(root.querySelectorAll("a[href]"), 0, MAX_LINKS); }
  function isOurs(a) { return targets.has(clean(a.href)); }
  function named(a) {
    const seg = lastSegment(a.href), text = textOf(a, 1000).trim();
    return names.some((n) => seg === n || text === n || text.endsWith(" " + n) || text.endsWith("/" + n));
  }
  /** A link to some other download (not a page, not this file's signature or checksum file). */
  function otherFile(a) {
    if (isOurs(a)) return false;
    const seg = lastSegment(a.href);
    if (!/\.[A-Za-z0-9]{1,8}$/.test(seg) || PAGE.test(seg) || COMPANION.test(seg)) return false;
    return !names.some((n) => seg === n || seg.startsWith(n + "."));
  }
  function nearLink(link) {
    let el = link;
    for (let depth = 0; depth < 5; depth++) {
      el = el.parentElement;
      if (!el || el === document.body || el === document.documentElement) return null;
      if (links(el).some(otherFile)) return null;   // a list of several downloads: no telling whose checksum it is
      const here = pick(hashesIn(textOf(el, MAX_TEXT)));
      if (here) return here === UNSURE ? null : here;
      if (ROWS.includes(el.tagName)) {
        // "SHA-256: …" in the block right after the link's own (with no links of its own)
        let next = el.nextElementSibling;
        for (let i = 0; i < 2 && next; i++, next = next.nextElementSibling) {
          if (next.querySelector("a[href]")) break;
          const after = pick(hashesIn(textOf(next, MAX_TEXT)));
          if (after) return after === UNSURE ? null : after;
        }
      }
    }
    return null;
  }

  // ---- 2. a checksum list in the page's text -------------------------------------------------------------
  function fromList() {
    const root = document.body || document.documentElement;
    if (!root) return null;
    const f = found();
    const listed = (s) => names.includes(s.replace(/^.*\//, ""));
    // sha256sum: "<hex>  <name>" (or " *<name>" for binary mode), one line of
    // a preformatted block (a plain-text page shows as one). Only there, and
    // block by block: elsewhere one table cell's checksum and the next row's
    // name could run together into such a line.
    let budget = MAX_PAGE;
    for (const block of Array.prototype.slice.call(root.querySelectorAll("pre, code, samp, tt, textarea"), 0, MAX_LINKS)) {
      if (budget <= 0) break;
      const text = textOf(block, budget);
      budget -= text.length;
      for (const m of text.matchAll(/(?:^|[^0-9A-Za-z])([0-9A-Fa-f]{64}|[0-9A-Fa-f]{128})[ \t]+\*?([^\s]+)/g))
        if (listed(m[2])) add(f, m[1]);
    }
    // BSD and --tag: "SHA256 (<name>) = <hex>", anywhere in the page.
    const text = textOf(root, MAX_PAGE);
    for (const m of text.matchAll(/SHA-?(256|512)[ \t]*\(([^)\r\n]+)\)[ \t]*=[ \t]*([0-9A-Fa-f]+)(?![0-9A-Za-z])/gi))
      if (listed(m[2]) && m[3].length === (m[1] === "256" ? 64 : 128)) add(f, m[3]);
    const r = pick(f);
    return r === UNSURE ? null : r;
  }

  try {
    if (!document || typeof document.querySelectorAll !== "function") return "";
    const all = links(document);
    const link = all.find(isOurs) || all.find(named);
    return (link && nearLink(link)) || fromList() || "";
  } catch (e) {
    return "";
  }
}
