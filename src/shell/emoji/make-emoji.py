#!/usr/bin/env python3
"""Makes emoji.json for the shell's emoji picker (src/shell/emoji.h) from
Unicode's own lists, as Debian's unicode-data package ships them:

    python3 make-emoji.py /usr/share/unicode > emoji.json

emoji: every fully-qualified emoji in Unicode's groups and order (skin-tone
variants left out: the picker adds the tone chosen once), with its name and
its subgroup's words to search by; 1 marks the ones that take a skin tone.
symbols: Zirah's own short lists, named from UnicodeData.txt. kaomoji:
Zirah's own list. Run again for a newer Unicode."""
import json
import os
import re
import sys

root = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/unicode"
TONES = {0x1F3FB, 0x1F3FC, 0x1F3FD, 0x1F3FE, 0x1F3FF}

groups, order, tone_bases = {}, [], set()
group = subgroup = None
with open(os.path.join(root, "emoji", "emoji-test.txt"), encoding="utf-8") as f:
    for line in f:
        line = line.rstrip("\n")
        m = re.match(r"# group: (.*)", line)
        if m:
            group = m.group(1)
            continue
        m = re.match(r"# subgroup: (.*)", line)
        if m:
            subgroup = m.group(1)
            continue
        if not line or line.startswith("#") or group == "Component":
            continue
        m = re.match(r"([0-9A-F ]+?)\s*; (\S+)\s*# (\S+) E\S+ (.*)", line)
        if not m or m.group(2) != "fully-qualified":
            continue
        cps = [int(c, 16) for c in m.group(1).split()]
        if any(c in TONES for c in cps):
            # "waving hand: medium skin tone": the base takes a tone, when the
            # variant is the base with one tone after its first character
            rest = [c for c in cps if c not in TONES]
            if len(cps) - len(rest) == 1:
                tone_bases.add("".join(chr(c) for c in rest))
            continue
        if group not in groups:
            groups[group] = []
            order.append(group)
        name = m.group(4)
        groups[group].append([m.group(3), name[:1].upper() + name[1:], subgroup.replace("-", " ")])

emoji = []
for g in order:
    items = []
    for e, name, words in groups[g]:
        base = e.replace("️", "")
        items.append([e, name, 1 if (e in tone_bases or base in tone_bases) else 0, words])
    emoji.append({"name": g, "icon": items[0][0], "items": items})

names = {}
with open(os.path.join(root, "UnicodeData.txt"), encoding="utf-8") as f:
    for line in f:
        p = line.split(";")
        names[int(p[0], 16)] = p[1]

def named(chars, words):
    out = []
    for ch in chars:
        n = names.get(ord(ch), "").lower()
        out.append([ch, n[:1].upper() + n[1:], 0, words])
    return out

symbols = [
    {"name": "Currency", "icon": "€", "items": named("€£¥₹₩₽₺₿¢₱₪₫₴₦¤$", "currency money")},
    {"name": "Arrows", "icon": "→", "items": named("←→↑↓↔↕⇐⇒⇔↩↪⟶↗↘↖↙⤴⤵", "arrow")},
    {"name": "Maths", "icon": "±", "items": named("±×÷≈≠≤≥∞√π∑°∫∂∆∈∉∩∪⊂⊃∀∃¬∧∨‰½¼¾⅓⅔¹²³µ", "maths math degree")},
    {"name": "Accented letters", "icon": "é", "items": named("éèêëáàâäãåçñøßüöïíìîóòôõúùûæœÉÈÀÇÑÖÜ", "letter accent")},
    {"name": "Punctuation and signs", "icon": "§", "items": named("–—…«»‹›“”‘’„©®™§¶†‡•·¡¿№℃℉✓✗★☆♠♥♦♣♪", "punctuation sign quote dash")},
]

kaomoji = [
    {"name": "Happy", "icon": "(^▽^)", "items": [[k, n, 0, "happy smile joy"] for k, n in [
        ("(＾▽＾)", "Happy"), ("(*^▽^*)", "Beaming"), ("ヽ(•‿•)ノ", "Cheering"), ("(≧◡≦)", "Delighted"),
        ("(•‿•)", "Smile"), ("٩(◕‿◕)۶", "Hooray"), ("(⌒‿⌒)", "Content"), ("o(≧▽≦)o", "Yay")]]},
    {"name": "Love", "icon": "(♡‿♡)", "items": [[k, n, 0, "love heart"] for k, n in [
        ("(♡‿♡)", "In love"), ("(´∀｀)♡", "Fond"), ("(づ｡◕‿‿◕｡)づ", "Hug"), ("(˘³˘)♥", "Kiss"),
        ("♡(ˆ⌣ˆ)♡", "Heart eyes"), ("(っ˘з(˘⌣˘ )", "Smooch")]]},
    {"name": "Shrug and tables", "icon": "¯\\_(ツ)_/¯", "items": [[k, n, 0, "shrug table flip"] for k, n in [
        ("¯\\_(ツ)_/¯", "Shrug"), ("(╯°□°)╯︵ ┻━┻", "Table flip"), ("┬─┬ノ( º _ ºノ)", "Put the table back"),
        ("(ノಠ益ಠ)ノ彡┻━┻", "Angry table flip"), ("┐(￣ヘ￣)┌", "Whatever")]]},
    {"name": "Sad", "icon": "(╥﹏╥)", "items": [[k, n, 0, "sad cry tears"] for k, n in [
        ("(╥﹏╥)", "Crying"), ("(っ˘̩╭╮˘̩)っ", "Sobbing"), ("(._.)", "Down"), ("(´；ω；`)", "Tearful"),
        ("(ಥ﹏ಥ)", "Weeping"), ("(｡•́︿•̀｡)", "Pouting")]]},
    {"name": "Animals", "icon": "ʕ•ᴥ•ʔ", "items": [[k, n, 0, "animal"] for k, n in [
        ("ʕ•ᴥ•ʔ", "Bear"), ("(=^･ω･^=)", "Cat"), ("U・ᴥ・U", "Dog"), ("(・⊝・)", "Bird"),
        ("(\\(•ᴥ•)/)", "Bunny"), ("<コ:彡", "Squid")]]},
]

json.dump({"emoji": emoji, "kaomoji": kaomoji, "symbols": symbols}, sys.stdout, ensure_ascii=False, separators=(",", ":"))
