#!/usr/bin/env python3
"""A made-up home for Zirah Reader's screenshots and tests (people and books invented).

    python3 -I make-home.py HOME BOOKS

BOOKS is the folder make-books.py wrote. Copies them into HOME/Documents/Books
with two PDFs, and writes the marks files a reader would have made: where each
book was left, highlights and notes in "The Lighthouse Keeper's Year", reading
time this week. Places are counted as the reader counts them: characters that
aren't spaces before the place in its chapter.
"""
import datetime, hashlib, html, json, os, shutil, sys, uuid, zipfile

HOME, BOOKS = sys.argv[1], sys.argv[2]
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
docs = os.path.join(HOME, 'Documents')
lib = os.path.join(docs, 'Books')
os.makedirs(lib, exist_ok=True)
os.makedirs(os.path.join(HOME, '.config/zirah'), exist_ok=True)
marks_dir = os.path.join(HOME, '.local/share/zirah/reader/books')
os.makedirs(marks_dir, exist_ok=True)

for name in sorted(os.listdir(BOOKS)):
    if name.endswith('.epub') and name not in ('not-a-book.epub', 'zip-bomb.epub', 'rain-notes.epub', 'umi-no-kiroku.epub'):
        shutil.copy(os.path.join(BOOKS, name), os.path.join(lib, name))


def pdf(path, title, colour):
    body = ('%s rg 50 620 495 160 re f 1 1 1 rg BT /F1 30 Tf 70 690 Td (%s) Tj ET 0.2 0.2 0.2 rg BT /F1 13 Tf 50 560 Td '
            '(A made-up guide for tests.) Tj ET' % (colour, title)).encode()
    objs = [b'<< /Type /Catalog /Pages 2 0 R >>', b'<< /Type /Pages /Kids [3 0 R] /Count 1 >>',
            b'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>',
            b'<< /Length %d >>\nstream\n' % len(body) + body + b'\nendstream', b'<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>']
    out = b'%PDF-1.4\n'
    offs = []
    for i, o in enumerate(objs):
        offs.append(len(out))
        out += b'%d 0 obj\n' % (i + 1) + o + b'\nendobj\n'
    x = len(out)
    out += b'xref\n0 %d\n0000000000 65535 f \n' % (len(objs) + 1) + b''.join(b'%010d 00000 n \n' % o for o in offs)
    out += b'trailer << /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n' % (len(objs) + 1, x)
    open(path, 'wb').write(out)


pdf(os.path.join(lib, 'Weather for Beginners.pdf'), 'Weather for Beginners', '0.01 0.41 0.63')
pdf(os.path.join(lib, 'Field Guide to Moths.pdf'), 'Field Guide to Moths', '0.43 0.16 0.85')
pdf(os.path.join(docs, 'Lease agreement.pdf'), 'Lease agreement', '0.2 0.2 0.2')
os.makedirs(os.path.join(docs, 'Projects'), exist_ok=True)
open(os.path.join(docs, 'Projects', 'garden-room.md'), 'w').write(
    '# Garden room plan\n\nThe garden room keeps the old brick wall and adds a glass front facing south. '
    "Sam's sketches are in [the plan](plan.md), and the costs in [04 Budget](budget.md).\n\n## Light and heat\n\n"
    'Low winter sun reaches the back wall from November to February; a deep overhang keeps the summer sun off the floor.\n\n'
    '![The house](https://example.com/house.png)\n\n![A sketch](https://example.com/sketch.png)\n\n'
    '```\nwall: brick, 340 mm · glass: triple, south\n```\n\n## Costs\n\nBuilders’ quotes, from the three who came round in October.\n')


# ---- the books' own identifiers and texts (as make-books.py made them) ----------------------------
def ident(name):
    return 'urn:uuid:' + str(uuid.uuid5(uuid.NAMESPACE_URL, 'zirah-test/' + name))


def book_id(name):
    return hashlib.sha256(ident(name).encode()).hexdigest()[:20]


def chapter_words(path, n):
    """The chapter's text as the reader sees it: its words in order."""
    with zipfile.ZipFile(path) as z:
        x = z.read('OEBPS/ch%02d.xhtml' % (n + 1)).decode()
    import re
    body = x[x.index('<body>'):]
    text = html.unescape(re.sub(r'<[^>]+>', ' ', body))
    return text


def char_of(text, quote):
    i = text.index(quote)
    return sum(1 for c in text[:i] if not c.isspace()), sum(1 for c in quote if not c.isspace())


now = datetime.datetime(2026, 12, 4, 21, 30)
iso = lambda d: d.strftime('%Y-%m-%dT%H:%M:%SZ')
CH = ['The Slipway', 'Oranges', 'Winter Lamp', 'The Survey', 'Fog Signal', 'Visitors', 'The Night Ferry', 'Logbook', 'Gull Rock',
      'The Relief Boat', 'Paraffin', 'A Letter', 'Spring Tides', 'The Inspector', 'Lantern Glass', 'Long Dark', 'Fair Weather', 'The Last Watch']


def write_marks(name, title, author, chapter, progress, when, seconds, page, pages, finished=False, marks=None, bookmarks=None, days=None):
    m = {'version': 1, 'book': ident(name), 'title': title, 'authors': [author], 'kind': 'epub', 'path': os.path.join(lib, name),
         'where': {'chapter': chapter, 'href': 'OEBPS/ch%02d.xhtml' % (chapter + 1), 'char': 0, 'progress': progress, 'when': iso(when),
                   'title': CH[chapter], 'page': page, 'pages': pages, 'chapterLeft': 14, 'bookLeft': int((1 - progress) * seconds / max(progress, 0.01) / 60)},
         'lastRead': iso(when), 'firstRead': iso(when - datetime.timedelta(days=20)), 'seconds': seconds,
         'paceSeconds': seconds * 0.8, 'pacePages': max(8, int(page * 0.8)), 'finished': finished,
         'marks': marks or [], 'bookmarks': bookmarks or [], 'days': days or {}}
    json.dump(m, open(os.path.join(marks_dir, book_id(name) + '.json'), 'w'), indent=1)


# The Lighthouse Keeper's Year: chapter 7 of 18, 38%, with highlights and notes
lh = os.path.join(lib, 'lighthouse.epub')
t7 = chapter_words(lh, 6)
t4 = chapter_words(lh, 3)
def mark(text, chapter, quote, colour, note, when):
    c, n = char_of(text, quote)
    return {'id': hashlib.md5((quote + colour).encode()).hexdigest()[:13], 'chapter': chapter, 'href': 'OEBPS/ch%02d.xhtml' % (chapter + 1),
            'char': c, 'length': n, 'quote': quote, 'colour': colour, 'note': note, 'created': iso(when)}
marks = [mark(t7, 6, 'she found she could keep time with it without counting', 'yellow', '', now - datetime.timedelta(days=1, hours=1)),
         mark(t7, 6, 'patient as a clock', 'green', 'The same rhythm as the lamp in chapter 3. Is the clock the logbook?', now - datetime.timedelta(minutes=5)),
         mark(t4, 3, 'A lamp is only a promise that someone is awake.', 'blue', 'For the reading group on Thursday.', datetime.datetime(2026, 11, 28, 20, 10)),
         mark(t4, 3, 'the logbook said so in two colours of ink', 'pink', '', datetime.datetime(2026, 11, 28, 20, 14))]
start7, _ = char_of(t7, 'Out past the breakwater')
days = {(now - datetime.timedelta(days=d)).strftime('%Y-%m-%d'): s for d, s in [(14, 1500), (11, 900), (9, 2100), (6, 1200), (4, 1800), (2, 600), (1, 2400), (0, 1500)]}
write_marks('lighthouse.epub', 'The Lighthouse Keeper’s Year', 'Sam Lee', 6, 0.38, now - datetime.timedelta(hours=23, minutes=50), 4200, 112, 296,
            marks=marks, bookmarks=[{'id': 'bm1', 'chapter': 6, 'href': 'OEBPS/ch07.xhtml', 'char': start7, 'label': 'The Night Ferry · page 112',
                                     'created': iso(now - datetime.timedelta(days=1))}], days=days)
# The marks file's "where": the start of the second page of chapter 7
w = json.load(open(os.path.join(marks_dir, book_id('lighthouse.epub') + '.json')))
w['where']['char'] = start7
json.dump(w, open(os.path.join(marks_dir, book_id('lighthouse.epub') + '.json'), 'w'), indent=1)

write_marks('salt-and-cedar.epub', 'Salt and Cedar', 'Alex Moreno', 8, 0.72, now - datetime.timedelta(days=1, hours=3), 9000, 60, 83,
            days={(now - datetime.timedelta(days=d)).strftime('%Y-%m-%d'): s for d, s in [(20, 1800), (13, 2400), (8, 900), (3, 1500), (1, 600)]})
write_marks('bridges.epub', 'A Short History of Bridges', 'Priya Nair', 1, 0.12, now - datetime.timedelta(days=3), 1300, 8, 60)
write_marks('baking-with-rye.epub', 'Baking with Rye', 'Hana Kim', 1, 0.2, now - datetime.timedelta(days=5), 900, 9, 45)
write_marks('letters-to-wren.epub', 'Letters to Wren', 'Ada Hale', 8, 0.9, now - datetime.timedelta(days=6), 6000, 60, 66)
write_marks('small-garden.epub', 'Notes from a Small Garden', 'Jo Fischer', 4, 1.0, now - datetime.timedelta(days=9), 5000, 33, 33, finished=True)
write_marks('quiet-engine.epub', 'The Quiet Engine', 'Lee Park', 10, 1.0, now - datetime.timedelta(days=12), 7000, 70, 70, finished=True)

# This week's reading (Monday 30 Nov to Friday 4 Dec), on this computer only
reading = {'days': {'2026-11-30': 1500, '2026-12-01': 1100, '2026-12-02': 2400, '2026-12-03': 3300, '2026-12-04': 2700 + 4500}}
json.dump(reading, open(os.path.join(HOME, '.local/share/zirah/reader/reading.json'), 'w'))
# Dates on the files: newest added last
for i, name in enumerate(sorted(os.listdir(lib))):
    t = (now - datetime.timedelta(days=30 - i)).timestamp()
    os.utime(os.path.join(lib, name), (t, t))
print('home in', HOME)
