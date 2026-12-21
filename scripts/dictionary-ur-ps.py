#!/usr/bin/env python3
"""Zirah Dictionary's Urdu, Pashto and English (docs/design.md, "Zirah
Dictionary": Urdu, Pashto and English), made from:

  urdu.jsonl    Wiktionary's Urdu words, as kaikki.org extracts them
                (CC BY-SA 4.0 and GFDL)
  pashto.jsonl  Wiktionary's Pashto words, the same way
  oped.xml      OPED, the Austrian Academy of Sciences' Pashto-English
                dictionary (Zenodo 17487678, CC BY 4.0)

into six dictionaries in dictd's format (NAME.index, gzipped as
NAME.index.gz, and NAME.dict.dz as dictzip makes it), and for each language zirah-urd.forms.gz and
zirah-pus.forms.gz (a word's other forms and spellings → the word it's
under):

  zirah-urd-eng  zirah-eng-urd   Urdu ⇄ English (Wiktionary)
  zirah-pus-eng  zirah-eng-pus   Pashto ⇄ English (OPED, then Wiktionary)
  zirah-urd-pus  zirah-pus-urd   Urdu ⇄ Pashto, matched through English

An entry's text, as src/dictionary/core/engine.cpp reads it:

  HEADWORD
  @pos noun · masculine     part of speech
  @note plural; Eastern     about the word as a whole
  @rom pānī                 how it's said, in Latin letters
  @voc پَانِی                 written with its vowel marks
  @ipa pɑː.niː
  @forms plural کتب (kutub)
  @also آب، جَل               words like it
  @origin Arabic
  @src Wiktionary
  # water                   a meaning
  = پانی برس رہا ہے | it's raining | pānī baras rahā hai    an example
  > پانی | pānī | noun · masculine | water     a word in the other language
                                               (and what it means in English)

Usage: dictionary-ur-ps.py SRC_DIR OUT_DIR
"""
import gzip
import json
import re
import struct
import sys
import time
import unicodedata
import xml.etree.ElementTree as ET
import zlib
from collections import defaultdict
from pathlib import Path

# ---- letters as Zirah compares them (src/common/textfold.h) ----
SAME = {"ى": "ی", "ي": "ی", "ك": "ک", "ه": "ہ", "ة": "ہ",
        "ۀ": "ہ", "ۂ": "ہ", "ۃ": "ہ", "ە": "ہ", "ګ": "گ",
        "ٱ": "ا", "ٲ": "ا", "ٳ": "ا"}
DROP = re.compile("[̀-ͯؐ-ًؚ-ٰٟۖ-ۭـ؜​-‏‪-‮⁦-⁩﻿]")


def fold(text):
    t = DROP.sub("", unicodedata.normalize("NFKD", text))
    return "".join(SAME.get(c, c) for c in t).lower()


def plain(text):
    """Vowel marks off (Wiktionary's words come with and without them)."""
    return DROP.sub("", unicodedata.normalize("NFC", text)).strip()


def clean(text):
    return re.sub(r"\s+", " ", (text or "").replace("|", "/")).strip()


# ---- English meanings into words to look up ----
SMALL_START = re.compile(r"^(a|an|the|to be|one who|someone who|something that|that which)\s+", re.I)


def terms(gloss):
    """The English words a meaning offers as look-up words: "water; moisture" → water, moisture."""
    out = []
    g = re.sub(r"\([^)]*\)", "", gloss)
    g = re.sub(r"\[[^\]]*\]", "", g)
    for part in re.split(r"[;,/]", g):
        p = part.strip().strip(".!?:").strip()
        p = SMALL_START.sub("", p) if not p.lower().startswith("to ") else p
        p = re.sub(r"\s+", " ", p).lower()
        if not p or len(p) < 2 or len(p.split()) > 3 or re.search(r"[^a-z' \-]", p):
            continue
        if re.match(r"^(plural|singular|form|inflection|alternative|obsolete|abbreviation|misspelling) ", p):
            continue
        out.append(p)
    return out


# A meaning marked rare, old, regional or a child's word says less about
# what a word usually is
RARE = re.compile(r"\((?:[^)]*\b)?(rare|rarely|obsolete|archaic|dated|dialectal|regional|eastern|western|"
                  r"kandahari|children|childish|rustic|poetic|literary|slang|vulgar|historical|figurative|figuratively|"
                  r"humorous|euphemistic|colloquial|technical|botany|zoology|anatomy|medicine|religion|islam)\b", re.I)


# A label in front of a meaning that doesn't make it less usual
PLAIN_LABEL = re.compile(r"^\((chiefly|especially|usually|often|mostly|generally|plural|singular|transitive|intransitive|"
                         r"countable|uncountable|of [^)]*|in [^)]*|with [^)]*)\)", re.I)


def weight_of(e, i, gloss):
    """How much a meaning stands for its word: earlier meanings, plain ones, and
    words with more to say or more known (a proxy for being common) weigh more."""
    rich = sum(1 + len(s["ex"]) for s in e["senses"])
    w = (1.0 / (1 + i)) * (1 + 0.04 * min(rich, 15)) * e.get("common", 1.0)
    if RARE.search("(" + e.get("note", "") + ")"):
        w *= 0.6       # the whole word is regional, plural only, figurative … (OPED's notes)
    if RARE.search(gloss):
        w *= 0.45
    elif gloss.startswith("(") and not PLAIN_LABEL.match(gloss):
        w *= 0.6       # a field's word: (government) house, (poetry) couplet
    return w


# ---- dictd's files ----
B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"


def b64(n):
    if n == 0:
        return "A"
    s = ""
    while n:
        s = B64[n & 63] + s
        n >>= 6
    return s


def dictzip(data, path):
    chunk = 58315
    pieces = [data[i:i + chunk] for i in range(0, len(data), chunk)] or [b""]
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    packed, sizes = [], []
    for i, p in enumerate(pieces):
        b = z.compress(p) + z.flush(zlib.Z_FULL_FLUSH if i + 1 < len(pieces) else zlib.Z_FINISH)
        packed.append(b)
        sizes.append(len(b))
    if max(sizes) > 0xFFFF or len(sizes) > 32000:
        sys.exit(f"{path}: too big for dictzip's chunk table")
    ra = struct.pack("<HHH", 1, chunk, len(sizes)) + b"".join(struct.pack("<H", s) for s in sizes)
    extra = b"RA" + struct.pack("<H", len(ra)) + ra
    head = b"\x1f\x8b\x08\x04" + struct.pack("<I", 0) + b"\x02\x03" + struct.pack("<H", len(extra)) + extra
    tail = struct.pack("<II", zlib.crc32(data) & 0xFFFFFFFF, len(data) & 0xFFFFFFFF)
    Path(path).write_bytes(head + b"".join(packed) + tail)


def write_forms(out, lang, forms, heads):
    """NAME.forms.gz: "form<TAB>headword" lines, for words found by another form or spelling"""
    folded = {fold(h) for h in heads}
    lines = sorted({f"{f}\t{h}" for f, hs in forms.items() for h in hs if fold(f) not in folded and fold(f) != fold(h)})
    (out / f"zirah-{lang}.forms.gz").write_bytes(gzip.compress(("\n".join(lines) + "\n").encode(), 9, mtime=0))
    print(f"zirah-{lang}.forms.gz: {len(lines)} other forms")


def write(out, name, entries, short, info):
    """entries: [(headword, text)]"""
    texts = bytearray()
    index = []
    meta = [("00-database-short", f"00-database-short\n     {short}\n"),
            ("00-database-info", "00-database-info\n" + "\n".join("     " + l for l in info.splitlines()) + "\n")]
    for head, text in meta + sorted(entries, key=lambda e: (fold(e[0]), e[0])):
        b = (text.rstrip("\n") + "\n").encode()
        index.append(f"{head}\t{b64(len(texts))}\t{b64(len(b))}")
        texts += b
    dictzip(bytes(texts), out / f"{name}.dict.dz")
    # gzipped (the Dictionary reads NAME.index.gz too): a third of the size
    (out / f"{name}.index.gz").write_bytes(gzip.compress(("\n".join(index) + "\n").encode(), 9, mtime=0))
    print(f"{name}: {len(entries)} words, {len(texts) // 1024} KB of text")


# ---- Wiktionary (kaikki.org) ----
TREE_END = re.compile(r"(?<=\s)(Borrowed|From|Inherited|Learned|Derived|Compound|Ultimately|Semi-learned|Calque|"
                      r"Possibly|Probably|Uncertain|Onomatopoeic|Equivalent|Clipping|Blend|Coined|Back-formation)\b")


def origin(text):
    """Wiktionary's word history, without its tree of names in front, two sentences at most."""
    t = re.sub(r"\s*[\u0900-\u0DFF\uA8E0-\uA8FF\U00011000-\U0001107F]+", "", clean(text))   # Devanagari, Brahmi …
    t = re.sub(r"\(\s*\)", "", t)
    if t.startswith("Etymology tree"):
        m = TREE_END.search(t)
        t = t[m.start():] if m else ""
    parts = re.split(r"(?<=\.)\s+", t)
    t = " ".join(parts[:2])
    return t if len(t) <= 260 else t[:258].rsplit(" ", 1)[0] + " …"



POS = {"noun": "noun", "adj": "adjective", "verb": "verb", "adv": "adverb", "name": "proper noun", "num": "number",
       "pron": "pronoun", "intj": "interjection", "det": "determiner", "conj": "conjunction", "suffix": "suffix",
       "prefix": "prefix", "phrase": "phrase", "particle": "particle", "prep": "preposition", "postp": "postposition",
       "circumpos": "circumposition", "character": "letter", "proverb": "proverb", "contraction": "contraction"}


def wiktionary(path, source="Wiktionary"):
    """{headword: [entry dict]}, {form: {headword}}"""
    words, forms = defaultdict(list), defaultdict(set)
    records = [json.loads(line) for line in open(path, encoding="utf-8")]
    # How often other words name it as like them or related: a sign it's common
    named = defaultdict(int)
    for o in records:
        for s in o.get("senses", []):
            for x in s.get("synonyms", []):
                named[plain(x.get("word", ""))] += 1
        for x in o.get("derived", []) + o.get("related", []):
            named[plain(x.get("word", ""))] += 1
    for o in records:
        word = plain(o.get("word", ""))
        if not word:
            continue
        senses, form_of = [], []
        for s in o.get("senses", []):
            if s.get("form_of") or "form-of" in s.get("tags", []):
                form_of += [plain(f.get("word", "")) for f in s.get("form_of", [])]
                continue
            gl = s.get("raw_glosses") or s.get("glosses") or []
            if not gl:
                continue
            ex = []
            for e in s.get("examples", [])[:3]:
                t = clean(e.get("text"))
                en = clean(e.get("english") or e.get("translation"))
                if t and en and re.search("[؀-ۿ]", t):
                    ex.append((t, en, clean(e.get("roman"))))
            senses.append({"gloss": clean("; ".join(gl)), "ex": ex,
                           "syn": [plain(x["word"]) for x in s.get("synonyms", []) if x.get("word")]})
        if not senses:
            for f in form_of:
                if f:
                    forms[word].add(f)
            continue
        rom = next((f["form"] for f in o.get("forms", []) if "romanization" in f.get("tags", [])), "")
        canon = next((f for f in o.get("forms", []) if "canonical" in f.get("tags", [])), None)
        gender = ""
        if canon:
            g = [t for t in ("masculine", "feminine") if t in canon.get("tags", [])]
            gender = " · ".join(g)
        voc = canon["form"] if canon and plain(canon["form"]) == word and canon["form"] != word else ""
        ipa = ""
        for snd in o.get("sounds", []):
            if snd.get("ipa"):
                ipa = snd["ipa"].strip("/[]")
                if "Standard" in snd.get("tags", []) or "Urdu" in snd.get("tags", []) or "Pakistan" in snd.get("tags", []):
                    break
        plural = [f for f in o.get("forms", []) if "plural" in f.get("tags", []) and not f.get("source")]
        for f in o.get("forms", []):
            fw = plain(f.get("form", ""))
            if fw and fw != word and re.search("[؀-ۿ]", fw) and "romanization" not in f.get("tags", []):
                forms[fw].add(word)
        syn = []
        for s in senses:
            syn += [x for x in s["syn"] if x and x not in syn]
        pos = POS.get(o.get("pos"), o.get("pos") or "")
        # Common words: a recording of someone saying it, others naming it, a
        # table of its forms; a second or later word written the same way is
        # usually the rarer one ("سال" year before "سال" house)
        common = (1 + 0.25 * any(x.get("audio") for x in o.get("sounds", [])) + 0.1 * min(named[word], 4)
                  + 0.15 * (len(o.get("forms", [])) >= 8)) * (0.55 if int(str(o.get("etymology_number") or 1).strip() or 1) >= 2 else 1.0)
        words[word].append({"common": common, "pos": " · ".join(x for x in (pos, gender) if x), "rom": rom, "voc": voc, "ipa": ipa,
                            "forms": "، ".join(f"{plain(f['form'])} ({f['roman']})" if f.get("roman") else plain(f["form"]) for f in plural[:3]),
                            "also": "، ".join([x for x in syn if x != word][:8]), "origin": origin(o.get("etymology_text", "")),
                            "src": source, "senses": senses})
    return words, forms


# ---- OPED ----
OPED_POS = {"n-m": "noun · masculine", "n-f": "noun · feminine", "adj": "adjective", "adejctive": "adjective",
            "adjecctive": "adjective", "adjectvie": "adjective", "v": "verb", "adv": "adverb", "adverb": "adverb",
            "int": "interjection", "interjection": "interjection", "exclamation": "interjection", "quant": "quantifier",
            "pr-dem": "demonstrative pronoun", "pr-pers": "personal pronoun", "pr-int": "interrogative pronoun",
            "pr-poss-m": "possessive pronoun", "part": "particle", "conj": "conjunction", "conjuction": "conjunction",
            "prep": "preposition", "post": "postposition", "onom": "onomatopoeia", "f": "noun · feminine", "misc": ""}


def oped(path):
    words, forms = defaultdict(list), defaultdict(set)
    for e in ET.parse(path).getroot().iter("entry"):
        head = plain(e.findtext("headword") or "")
        if not head:
            continue
        senses = []
        for s in e.findall("sense"):
            tr = "; ".join(clean(x.findtext("text")) for x in s.findall("translation") if clean(x.findtext("text")))
            meta = "; ".join(clean(m.text) for m in s.findall("meta") if clean(m.text))
            if not tr:
                continue
            ex = []
            for x in s.findall("example")[:3]:
                src, dst = clean(x.findtext("source")), clean(x.findtext("target"))
                if src and dst:
                    ex.append((src.lstrip("!"), dst, clean(x.findtext("trans"))))
            senses.append({"gloss": (f"({meta}) " if meta else "") + tr, "ex": ex, "syn": []})
        for kind in ("idiom", "lvc"):
            for x in e.iter(kind):
                src, dst = clean(x.findtext("source")), clean(x.findtext("target"))
                if src and dst and senses:
                    senses[-1]["ex"].append((src, dst, clean(x.findtext("trans"))))
        if not senses:
            continue
        pos = (e.findtext("partOfSpeech") or "").strip()
        pos = OPED_POS.get(pos, pos)
        note = "; ".join(clean(m.text) for m in e.findall("meta") if clean(m.text))
        alts = [plain(a.text or "") for a in e.iter("alt-a") if plain(a.text or "") and plain(a.text or "") != head]
        for a in alts:
            forms[a].add(head)
        infl = []
        for x in e.iter("inflected"):
            for f in x:
                w = plain(f.findtext("source") or "")
                if w and w != head:
                    forms[w].add(head)
                    infl.append(f"{f.tag} {w}" + (f" ({clean(f.findtext('trans'))})" if clean(f.findtext("trans")) else ""))
        words[head].append({"pos": pos, "note": note, "rom": clean(e.findtext("trans")), "voc": "",
                            "ipa": "", "forms": "، ".join(infl[:4]), "also": "، ".join(alts[:6]),
                            "origin": clean(e.findtext("etym")), "src": "OPED", "senses": senses})
    return words, forms


def entry_text(head, e):
    lines = [head]
    for k in ("pos", "note", "rom", "voc", "ipa", "forms", "also", "origin", "src"):
        if e.get(k):
            lines.append(f"@{k} {e[k]}")
    for s in e["senses"][:24]:
        lines.append(f"# {s['gloss']}")
        for t, en, r in s["ex"]:
            lines.append(f"= {t} | {en}" + (f" | {r}" if r else ""))
    return "\n".join(lines)


# ---- one language into another: through the English meanings ----
def offers(words, glosses=None):
    """For each word, its English look-up words with a weight: the first meaning's
    first word most. glosses, if given, gets (word, term) → the meaning it came from."""
    out = {}
    for w, es in words.items():
        got = {}
        for e in es:
            for i, s in enumerate(e["senses"][:4]):
                base = weight_of(e, i, s["gloss"])
                for j, t in enumerate(terms(s["gloss"])[:6]):
                    if base / (1 + 0.3 * j) > got.get(t, 0):
                        got[t] = base / (1 + 0.3 * j)
                        if glosses is not None:
                            glosses[(w, t)] = (e, s["gloss"])
        out[w] = got
    return out


def first(words, w):
    e = words[w][0]
    return e.get("rom", ""), e.get("pos", ""), e["senses"][0]["gloss"] if e["senses"] else ""


def english_to(words, src):
    by = defaultdict(dict)
    glosses = {}
    for w, got in offers(words, glosses).items():
        for t, weight in got.items():
            by[t][w] = max(by[t].get(w, 0), weight)
    entries = []
    for t, ws in by.items():
        best = sorted(ws.items(), key=lambda x: (-x[1], fold(x[0])))[:8]
        lines = [t, f"@src {src}"]
        for w, _ in best:
            e, gloss = glosses[(w, t)]           # the meaning that brought it here
            rom, pos = e.get("rom", ""), e.get("pos", "")
            lines.append(f"> {w} | {rom} | {pos} | {gloss if len(gloss) <= 64 else gloss[:62].rsplit(' ', 1)[0] + ' …'}")
        entries.append((t, "\n".join(lines)))
    return entries


def across(a, b, src):
    """Words of language a into language b, by their shared English meanings."""
    oa, ob = offers(a), offers(b)
    by_term = defaultdict(list)
    for w, got in ob.items():
        for t, weight in got.items():
            if weight >= 0.4:
                by_term[t].append((w, weight))
    entries = []
    for w, got in oa.items():
        score, bridge = defaultdict(float), defaultdict(list)
        for t, weight in got.items():
            if weight < 0.4 or len(by_term[t]) > 40:   # (a word that means everything means nothing here)
                continue
            for x, wx in by_term[t]:
                score[x] += weight * wx
                bridge[x].append(t)
        best = [x for x in sorted(score, key=lambda x: (-score[x], fold(x))) if score[x] >= 0.4][:5]
        if not best:
            continue
        rom, pos, _ = first(a, w)
        lines = [w] + ([f"@rom {rom}"] if rom else []) + ([f"@pos {pos}"] if pos else []) + [f"@src {src}"]
        for x in best:
            xrom, xpos, _ = first(b, x)
            lines.append(f"> {x} | {xrom} | {xpos} | {', '.join(bridge[x][:3])}")
        entries.append((w, "\n".join(lines)))
    return entries


def main():
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    started = time.time()
    ur, ur_forms = wiktionary(src / "urdu.jsonl")
    ps, ps_forms = oped(src / "oped.xml")
    wps, wps_forms = wiktionary(src / "pashto.jsonl")
    have = {fold(w) for w in ps}
    for w, es in wps.items():          # Wiktionary's Pashto words that OPED hasn't
        if fold(w) not in have:
            ps[w] += es
    for f, hs in wps_forms.items():
        ps_forms[f] |= hs

    WIKI = "Wiktionary (CC BY-SA 4.0), kaikki.org's extract"
    OPED = "OPED, Austrian Academy of Sciences (CC BY 4.0)"
    write(out, "zirah-urd-eng", [(w, "\n\n".join(entry_text(w, e) for e in es)) for w, es in ur.items()],
          "Urdu–English (Wiktionary)", f"Urdu words and their English meanings, from {WIKI}.")
    write_forms(out, "urd", ur_forms, ur)
    write(out, "zirah-eng-urd", english_to(ur, "Wiktionary"), "English–Urdu (Wiktionary)",
          f"English words and the Urdu words that mean them, turned round from Urdu–English: {WIKI}.")
    write(out, "zirah-pus-eng", [(w, "\n\n".join(entry_text(w, e) for e in es)) for w, es in ps.items()],
          "Pashto–English (OPED and Wiktionary)", f"Pashto words and their English meanings, from {OPED}, and {WIKI}.")
    write_forms(out, "pus", ps_forms, ps)
    write(out, "zirah-eng-pus", english_to(ps, "OPED and Wiktionary"), "English–Pashto (OPED and Wiktionary)",
          f"English words and the Pashto words that mean them, turned round from Pashto–English: {OPED}, and {WIKI}.")
    write(out, "zirah-urd-pus", across(ur, ps, "through English"), "Urdu–Pashto (through English)",
          f"Urdu words and Pashto words with the same English meaning, matched by Zirah: {WIKI}, and {OPED}.")
    write(out, "zirah-pus-urd", across(ps, ur, "through English"), "Pashto–Urdu (through English)",
          f"Pashto words and Urdu words with the same English meaning, matched by Zirah: {OPED}, and {WIKI}.")
    print(f"made in {time.time() - started:.0f} s")


if __name__ == "__main__":
    main()
