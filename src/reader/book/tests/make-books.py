#!/usr/bin/env python3
"""Made-up EPUB books for Zirah Reader's tests and screenshots.

    python3 -I make-books.py OUTDIR

Writes the library the design boards show (titles, people and text are all
made up), a book locked by a shop (DRM: refused), one with EPUB's own font
scrambling (opens), and a few broken ones (a zip bomb, not a zip, a package
that points outside the book). Standard library only.
"""
import os, sys, zipfile, uuid, html

OUT = sys.argv[1] if len(sys.argv) > 1 else 'books'
os.makedirs(OUT, exist_ok=True)

CHAPTERS = ['The Slipway', 'Oranges', 'Winter Lamp', 'The Survey', 'Fog Signal', 'Visitors', 'The Night Ferry', 'Logbook',
            'Gull Rock', 'The Relief Boat', 'Paraffin', 'A Letter', 'Spring Tides', 'The Inspector', 'Lantern Glass',
            'Long Dark', 'Fair Weather', 'The Last Watch']
NIGHT_FERRY = [
    'The ferry left at ten, whether or not anyone was on it. Mara had learned this in her first week, standing on the slipway with a bag of oranges and watching the stern lights shrink toward the mainland.',
    'Now she came down early, sat on the bollard nearest the ramp and counted the cars as they rolled aboard: a van of crates, two farm trucks, the doctor’s green estate. The tide was high and slack, and the water held the harbour lamps without a ripple.',
    'Out past the breakwater the wind found them. The deck hands moved along the rail, checking the lashings by touch rather than by sight, and the passengers drew in toward the warm square of the saloon. Mara stayed outside. From here the lighthouse was only a pulse on the horizon, three short flashes and a long dark, and she found she could keep time with it without counting, the way one keeps time with a song half-remembered.',
    '“First crossing at night?” asked the man beside her. He wore a ferry company coat a size too large.',
    '“Fortieth,” she said. “But the first one I wasn’t working.”',
    'He laughed at that, and for a while neither of them spoke. Somewhere below, the engine changed its note, and the light swung round again, patient as a clock.',
    'By the time the mainland lights came up out of the dark she had decided not to tell him about the logbook, or the gap in it, or the night the lamp had gone out for eleven minutes and nobody but her had noticed.',
]
# Sentences to build the other chapters from (written for these tests)
BITS = [
    'The wind came round to the west before noon and stayed there.', 'Mara wrote the readings in the logbook in pencil, then again in ink.',
    'Gulls stood along the gallery rail like a row of small inspectors.', 'There was paraffin to carry up, and glass to polish, and the brass to keep from going green.',
    'The relief boat was three days late, which meant the bread was three days old.', 'A lamp is only a promise that someone is awake.',
    'From the lantern room the island looked smaller than it was, and the sea larger.', 'She counted the flashes without meaning to: three short, one long.',
    'Fog made everything closer and further away at once.', 'The foghorn shook the cups on their hooks.',
    'Letters came in a canvas bag with the post office’s seal, and she read them twice.', 'The inspector had a habit of running a finger along the shelves.',
    'At low water the rocks showed their weed like old green hair.', 'Spring tides brought driftwood, rope, a child’s shoe, once a whole wooden door.',
    'The logbook had a gap of eleven minutes on the fourth of November.', 'Nobody had asked about it, and she had not offered.',
    'In fair weather the mainland was a pencil line along the bottom of the sky.', 'She learned the names of the boats by the sound of their engines.',
]


def chapter_text(n, title):
    if title == 'The Night Ferry':
        return NIGHT_FERRY * 3
    paras = []
    for p in range(16):
        k = (n * 7 + p * 3) % len(BITS)
        paras.append(' '.join(BITS[(k + i) % len(BITS)] for i in range(4 + (p % 3))))
    if n == 3:
        paras.insert(5, 'A lamp is only a promise that someone is awake. The lighthouse kept its promise every night that winter, and the logbook said so in two colours of ink.')
    return paras


def cover_svg(title, author, hue):
    t = html.escape(title)
    a = html.escape(author.upper())
    words = t.split(' ')
    lines, line = [], ''
    for w in words:
        if len(line) + len(w) > 12 and line:
            lines.append(line)
            line = w
        else:
            line = (line + ' ' + w).strip()
    lines.append(line)
    tspans = ''.join('<tspan x="40" dy="%d">%s</tspan>' % (0 if i == 0 else 64, l) for i, l in enumerate(lines))
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<svg xmlns="http://www.w3.org/2000/svg" width="600" height="900" viewBox="0 0 600 900">'
            '<rect width="600" height="900" fill="%s"/><rect x="0" y="0" width="600" height="900" fill="url(#g)" opacity="0.35"/>'
            '<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="0.25"/><stop offset="1" stop-color="#000" stop-opacity="0.35"/></linearGradient></defs>'
            '<text x="40" y="90" font-family="sans-serif" font-size="26" letter-spacing="4" fill="#ffffff" opacity="0.85">%s</text>'
            '<text x="40" y="200" font-family="serif" font-size="58" fill="#ffffff">%s</text>'
            '<circle cx="300" cy="700" r="70" fill="none" stroke="#ffffff" stroke-width="6" opacity="0.8"/>'
            '<path d="M300 610v180 M230 700h140" stroke="#ffffff" stroke-width="6" opacity="0.8"/></svg>') % (hue, a, tspans)


def make_book(name, title, author, hue, chapters, *, cover=True, ident=None, extra=None, lang='en', publisher='Harbour Lane Press', date='2024', text=None):
    ident = ident or 'urn:uuid:' + str(uuid.uuid5(uuid.NAMESPACE_URL, 'zirah-test/' + name))
    path = os.path.join(OUT, name)
    with zipfile.ZipFile(path, 'w') as z:
        z.writestr(zipfile.ZipInfo('mimetype'), 'application/epub+zip', compress_type=zipfile.ZIP_STORED)
        z.writestr('META-INF/container.xml', '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
                   '<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>',
                   compress_type=zipfile.ZIP_DEFLATED)
        items, spine, navs, ncx = [], [], [], []
        css = ('body { margin: 0; } h1 { text-align: center; font-weight: normal; margin: 2em 0 0.4em; } '
               'p.kicker { text-align: center; letter-spacing: 0.3em; font-size: 0.7em; margin-top: 3em; } '
               'p { margin: 0; text-indent: 1.4em; } p.first { text-indent: 0; }')
        z.writestr('OEBPS/style.css', css, compress_type=zipfile.ZIP_DEFLATED)
        items.append('<item id="css" href="style.css" media-type="text/css"/>')
        if cover:
            z.writestr('OEBPS/images/cover.svg', cover_svg(title, author, hue), compress_type=zipfile.ZIP_DEFLATED)
            items.append('<item id="cover-image" href="images/cover.svg" media-type="image/svg+xml" properties="cover-image"/>')
        for i, ch in enumerate(chapters):
            paras = text(i) if text else chapter_text(i, ch)
            body = ''.join('<p%s>%s</p>' % (' class="first"' if k == 0 else '', html.escape(t)) for k, t in enumerate(paras))
            words = ['ONE', 'TWO', 'THREE', 'FOUR', 'FIVE', 'SIX', 'SEVEN', 'EIGHT', 'NINE', 'TEN', 'ELEVEN', 'TWELVE', 'THIRTEEN', 'FOURTEEN',
                     'FIFTEEN', 'SIXTEEN', 'SEVENTEEN', 'EIGHTEEN', 'NINETEEN', 'TWENTY']
            x = ('<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE html><html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" lang="%s">'
                 '<head><title>%s</title><link rel="stylesheet" href="style.css"/></head><body><section epub:type="chapter">'
                 '<p class="kicker">%s</p><h1>%s</h1>%s</section></body></html>') % (lang, html.escape(ch), words[i % len(words)], html.escape(ch), body)
            fn = 'ch%02d.xhtml' % (i + 1)
            z.writestr('OEBPS/' + fn, x, compress_type=zipfile.ZIP_DEFLATED)
            items.append('<item id="c%d" href="%s" media-type="application/xhtml+xml"/>' % (i + 1, fn))
            spine.append('<itemref idref="c%d"/>' % (i + 1))
            navs.append('<li><a href="%s">%s</a></li>' % (fn, html.escape(ch)))
            ncx.append('<navPoint id="n%d" playOrder="%d"><navLabel><text>%s</text></navLabel><content src="%s"/></navPoint>' % (i + 1, i + 1, html.escape(ch), fn))
        z.writestr('OEBPS/nav.xhtml', '<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE html><html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">'
                   '<head><title>Contents</title></head><body><nav epub:type="toc"><ol>%s</ol></nav></body></html>' % ''.join(navs),
                   compress_type=zipfile.ZIP_DEFLATED)
        items.append('<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>')
        z.writestr('OEBPS/toc.ncx', '<?xml version="1.0"?><ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1"><head/>'
                   '<docTitle><text>%s</text></docTitle><navMap>%s</navMap></ncx>' % (html.escape(title), ''.join(ncx)), compress_type=zipfile.ZIP_DEFLATED)
        items.append('<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>')
        opf = ('<?xml version="1.0" encoding="UTF-8"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="bookid">'
               '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="bookid">%s</dc:identifier><dc:title>%s</dc:title>'
               '<dc:creator>%s</dc:creator><dc:language>%s</dc:language><dc:publisher>%s</dc:publisher><dc:date>%s</dc:date>'
               '<meta property="dcterms:modified">2026-12-04T12:00:00Z</meta>%s</metadata>'
               '<manifest>%s</manifest><spine toc="ncx">%s</spine></package>') % (
            html.escape(ident), html.escape(title), html.escape(author), lang, html.escape(publisher), date,
            '<meta name="cover" content="cover-image"/>' if cover else '', ''.join(items), ''.join(spine))
        z.writestr('OEBPS/content.opf', opf, compress_type=zipfile.ZIP_DEFLATED)
        for n, data in (extra or {}).items():
            z.writestr(n, data, compress_type=zipfile.ZIP_DEFLATED)
    return path


LIB = [('lighthouse.epub', 'The Lighthouse Keeper’s Year', 'Sam Lee', '#1E3A8A', CHAPTERS, True),
       ('salt-and-cedar.epub', 'Salt and Cedar', 'Alex Moreno', '#9A3412', CHAPTERS[:12], True),
       ('bridges.epub', 'A Short History of Bridges', 'Priya Nair', '#0F766E', CHAPTERS[:9], False),
       ('baking-with-rye.epub', 'Baking with Rye', 'Hana Kim', '#A16207', CHAPTERS[:7], True),
       ('letters-to-wren.epub', 'Letters to Wren', 'Ada Hale', '#BE185D', CHAPTERS[:10], False),
       ('clockmaker.epub', 'The Clockmaker’s Apprentice', 'Remi Okafor', '#7C2D12', CHAPTERS[:14], True),
       ('night-trains.epub', 'Night Trains of the North', 'Tomas Berg', '#312E81', CHAPTERS[:8], False),
       ('small-boats.epub', 'Small Boats', 'Ken Ito', '#155E75', CHAPTERS[:6], True),
       ('small-garden.epub', 'Notes from a Small Garden', 'Jo Fischer', '#4D7C0F', CHAPTERS[:5], False),
       ('quiet-engine.epub', 'The Quiet Engine', 'Lee Park', '#334155', CHAPTERS[:11], True)]
for name, title, author, hue, chs, cover in LIB:
    make_book(name, title, author, hue, chs, cover=cover)

# Locked by a shop: Adobe's rights file and an AES lock on the chapters (refused, not unlocked)
make_book('tidewater-drm.epub', 'Tidewater', 'Nora Quill', '#0E7490', CHAPTERS[:4], extra={
    'META-INF/rights.xml': '<?xml version="1.0"?><adept:rights xmlns:adept="http://ns.adobe.com/adept"><adept:licenseToken/></adept:rights>',
    'META-INF/encryption.xml': '<?xml version="1.0"?><encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" xmlns:enc="http://www.w3.org/2001/04/xmlenc#">'
                               '<enc:EncryptedData><enc:EncryptionMethod Algorithm="http://www.w3.org/2001/04/xmlenc#aes128-cbc"/>'
                               '<enc:CipherData><enc:CipherReference URI="OEBPS/ch01.xhtml"/></enc:CipherData></enc:EncryptedData></encryption>'})
# EPUB's own font scrambling only: not a lock, it opens
make_book('rain-notes.epub', 'Rain Notes', 'Mia Lund', '#0369A1', CHAPTERS[:3], extra={
    'META-INF/encryption.xml': '<?xml version="1.0"?><encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" xmlns:enc="http://www.w3.org/2001/04/xmlenc#">'
                               '<enc:EncryptedData><enc:EncryptionMethod Algorithm="http://www.idpf.org/2008/embedding"/>'
                               '<enc:CipherData><enc:CipherReference URI="OEBPS/fonts/missing.otf"/></enc:CipherData></enc:EncryptedData></encryption>'})

# Japanese, for other scripts' letters (Zirah's MuPDF has no CJK font of its
# own: the system's Noto CJK from the CJK fonts add-on, or boxes). Not in the library.
UMI = ['灯台の光は毎晩、海を照らした。', '島の朝は静かで、波の音だけが聞こえた。', '彼女は日誌に二色のインクで書いた。',
       '冬の嵐のあと、浜には流木とロープが残っていた。', '本土は空の下の細い線のように見えた。']
make_book('umi-no-kiroku.epub', '海の記録', 'Ken Ito', '#155E75', ['一', '二'], lang='ja',
          text=lambda i: [' '.join(UMI[(i + k + j) % len(UMI)] for j in range(3)) for k in range(12)])

# Broken on purpose (for the walls test)
with open(os.path.join(OUT, 'not-a-book.epub'), 'wb') as f:
    f.write(b'This is not a zip file at all.\n' * 10)
with zipfile.ZipFile(os.path.join(OUT, 'zip-bomb.epub'), 'w') as z:
    z.writestr(zipfile.ZipInfo('mimetype'), 'application/epub+zip')
    z.writestr('META-INF/container.xml', '<?xml version="1.0"?><container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>'
               '<rootfile full-path="../../../etc/passwd" media-type="application/oebps-package+xml"/></rootfiles></container>')
    z.writestr('OEBPS/huge.xhtml', b'<p>' + b'A' * (400 << 20) + b'</p>', compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
print('books in', OUT)
