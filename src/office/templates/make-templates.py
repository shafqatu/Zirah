#!/usr/bin/env python3
# Zirah Office's own templates (bd-off, 6 Dec 2026): made here as OpenDocument
# files, then turned into Word/Excel/PowerPoint copies by LibreOffice (lo-chroot.sh).
# No macros, no outside pictures, made-up names (Alex Moreno, example.com).
#   mktemplates.py OUTDIR
import json, os, struct, sys, zipfile, zlib

OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)

def png(w, h, fn):
    raw = b''.join(b'\0' + b''.join(bytes(fn(x, y)) for x in range(w)) for y in range(h))
    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')

# A calm picture for the report's cover: sky, sea, a lighthouse
HARBOUR = png(320, 140, lambda x, y: (250, 204, 21) if (x - 262) ** 2 + (y - 34) ** 2 < 220 else
              ((255, 255, 255) if 160 <= x <= 170 and 46 <= y <= 108 else
               ((29, 78, 216) if y > 108 else ((154, 52, 18) if y > 97 and 24 < x < 130 else (191, 219, 254)))))

NS = ('xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" '
      'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" '
      'xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" '
      'xmlns:xlink="http://www.w3.org/1999/xlink" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" '
      'xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0" xmlns:number="urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0" '
      'xmlns:meta="urn:oasis:names:tc:opendocument:xmlns:meta:1.0" xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:of="urn:oasis:names:tc:opendocument:xmlns:of:1.2" '
      'xmlns:loext="urn:org:documentfoundation:names:experimental:office:xmlns:loext:1.0" office:version="1.3"')

def esc(s): return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')

def write(name, mime, content, styles, title, pictures=()):
    meta = (f'<?xml version="1.0" encoding="UTF-8"?><office:document-meta {NS}><office:meta><dc:title>{esc(title)}</dc:title>'
            '<meta:generator>Zirah Office templates</meta:generator><meta:initial-creator>Zirah</meta:initial-creator></office:meta></office:document-meta>')
    files = [('content.xml', content), ('styles.xml', styles), ('meta.xml', meta)] + list(pictures)
    man = ('<?xml version="1.0" encoding="UTF-8"?><manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.3">'
           f'<manifest:file-entry manifest:full-path="/" manifest:media-type="{mime}"/>' +
           ''.join(f'<manifest:file-entry manifest:full-path="{n}" manifest:media-type="{"image/png" if n.endswith(".png") else "text/xml"}"/>' for n, _ in files) +
           '</manifest:manifest>')
    with zipfile.ZipFile(os.path.join(OUT, name), 'w') as z:
        z.writestr(zipfile.ZipInfo('mimetype'), mime, compress_type=zipfile.ZIP_STORED)
        for n, d in files + [('META-INF/manifest.xml', man)]:
            z.writestr(n, d, compress_type=zipfile.ZIP_DEFLATED)

# ---- text documents ---------------------------------------------------------------------
TEXT_STYLES = f'''<?xml version="1.0" encoding="UTF-8"?><office:document-styles {NS}>
<office:font-face-decls><style:font-face style:name="Carlito" svg:font-family="Carlito"/></office:font-face-decls>
<office:styles>
<style:default-style style:family="paragraph"><style:paragraph-properties fo:margin-bottom="0.18cm" fo:line-height="115%"/><style:text-properties style:font-name="Carlito" fo:font-size="11pt" fo:color="#1F2937"/></style:default-style>
<style:style style:name="Standard" style:family="paragraph"/>
<style:style style:name="Title" style:family="paragraph"><style:paragraph-properties fo:margin-bottom="0.1cm"/><style:text-properties fo:font-size="26pt" fo:color="{{accent}}" fo:font-weight="normal"/></style:style>
<style:style style:name="Subtitle" style:family="paragraph"><style:paragraph-properties fo:margin-bottom="0.5cm"/><style:text-properties fo:font-size="12pt" fo:color="#64748B"/></style:style>
<style:style style:name="Heading_20_1" style:display-name="Heading 1" style:family="paragraph" style:default-outline-level="1"><style:paragraph-properties fo:margin-top="0.45cm" fo:margin-bottom="0.15cm"/><style:text-properties fo:font-size="15pt" fo:color="{{accent}}" fo:font-weight="bold"/></style:style>
<style:style style:name="Heading_20_2" style:display-name="Heading 2" style:family="paragraph" style:default-outline-level="2"><style:paragraph-properties fo:margin-top="0.3cm" fo:margin-bottom="0.1cm"/><style:text-properties fo:font-size="12pt" fo:color="#334155" fo:font-weight="bold"/></style:style>
<style:style style:name="Small" style:family="paragraph"><style:text-properties fo:font-size="9pt" fo:color="#64748B"/></style:style>
<style:style style:name="Right" style:family="paragraph"><style:paragraph-properties fo:text-align="end"/></style:style>
</office:styles>
<office:automatic-styles><style:page-layout style:name="pm1"><style:page-layout-properties fo:page-width="21cm" fo:page-height="29.7cm" fo:margin-top="2cm" fo:margin-bottom="2cm" fo:margin-left="2.2cm" fo:margin-right="2.2cm"/></style:page-layout></office:automatic-styles>
<office:master-styles><style:master-page style:name="Standard" style:page-layout-name="pm1"/></office:master-styles></office:document-styles>'''

AUTO = ('<office:automatic-styles>'
        '<style:style style:name="B" style:family="text"><style:text-properties fo:font-weight="bold"/></style:style>'
        '<style:style style:name="M" style:family="text"><style:text-properties fo:color="#64748B"/></style:style>'
        '<style:style style:name="Tbl" style:family="table"><style:table-properties style:width="16.6cm" table:align="margins"/></style:style>'
        '<style:style style:name="Th" style:family="table-cell"><style:table-cell-properties fo:background-color="{accentSoft}" fo:padding="0.12cm" fo:border-bottom="0.5pt solid {accent}"/></style:style>'
        '<style:style style:name="Td" style:family="table-cell"><style:table-cell-properties fo:padding="0.12cm" fo:border-bottom="0.5pt solid #E2E8F0"/></style:style>'
        '<style:style style:name="fr" style:family="graphic"><style:graphic-properties style:wrap="none" style:horizontal-pos="center" style:horizontal-rel="paragraph"/></style:style>'
        '</office:automatic-styles>')

def P(t, style=None):
    s = f' text:style-name="{style}"' if style else ''
    return f'<text:p{s}>{t}</text:p>'
def H(t, lvl=1): return f'<text:h text:style-name="Heading_20_{lvl}" text:outline-level="{lvl}">{esc(t)}</text:h>'
def B(t): return f'<text:span text:style-name="B">{esc(t)}</text:span>'
def UL(items): return '<text:list>' + ''.join(f'<text:list-item><text:p>{esc(i)}</text:p></text:list-item>' for i in items) + '</text:list>'
def TABLE(rows, cols):
    out = f'<table:table table:style-name="Tbl"><table:table-column table:number-columns-repeated="{cols}"/>'
    for i, r in enumerate(rows):
        out += '<table:table-row>' + ''.join(f'<table:table-cell table:style-name="{"Th" if i == 0 else "Td"}" office:value-type="string"><text:p>{B(c) if i == 0 else esc(c)}</text:p></table:table-cell>' for c in r) + '</table:table-row>'
    return out + '</table:table>'
def PIC(name, w, h): return f'<text:p><draw:frame draw:style-name="fr" text:anchor-type="as-char" svg:width="{w}cm" svg:height="{h}cm"><draw:image xlink:href="Pictures/{name}"/></draw:frame></text:p>'

def text(name, title, body, accent='#1D4ED8', pictures=()):
    soft = {'#1D4ED8': '#DBEAFE', '#0F766E': '#CCFBF1', '#7C3AED': '#EDE9FE', '#B45309': '#FEF3C7', '#334155': '#E2E8F0'}.get(accent, '#E2E8F0')
    content = f'<?xml version="1.0" encoding="UTF-8"?><office:document-content {NS}>' + AUTO.replace('{accentSoft}', soft).replace('{accent}', accent) + f'<office:body><office:text>{body}</office:text></office:body></office:document-content>'
    write(name, 'application/vnd.oasis.opendocument.text', content, TEXT_STYLES.replace('{accent}', accent), title, pictures)

text('letter.odt', 'Letter',
     P('Alex Moreno', 'Right') + P('12 Quay Street, Harbourtown', 'Right') + P('alex@example.com · 0123 456 789', 'Right') + P('') +
     P('Sam Lee') + P('Harbour Bakery') + P('3 Market Lane, Harbourtown') + P('') + P('6 December 2026') + P('') +
     P(B('About the festival stalls')) + P('Dear Sam,') +
     P('Thank you for your note about a stall at this summer’s festival. Write the heart of your letter here: one idea to a paragraph reads best.') +
     P('Put what you need from the reader, and by when, in a paragraph of its own.') + P('') + P('With best wishes,') + P('') + P('Alex Moreno'),
     accent='#334155')

text('cv.odt', 'CV',
     P('Alex Moreno', 'Title') + P('Events coordinator · Harbourtown · alex@example.com', 'Subtitle') +
     H('Profile') + P('Two or three lines about what you do best and what you’re looking for next.') +
     H('Experience') + P(B('Festival coordinator') + ' · Harbour Festival committee · 2023 – now') +
     UL(['Planned a three-day festival for 4,200 visitors', 'Ran 40 volunteers and 120 stall holders', 'Kept a € 21,000 budget in balance']) +
     P(B('Assistant manager') + ' · Quay Street Theatre · 2019 – 2023') + UL(['Booked touring shows', 'Looked after front of house']) +
     H('Education') + P(B('Diploma in Event Management') + ' · Harbourtown College · 2019') +
     H('Skills') + P('Budgets · Scheduling · Volunteers · First aid · Spanish (fluent)'), accent='#0F766E')

text('report.odt', 'Event report',
     P('Event report', 'Title') + P('Harbour Festival 2026 · prepared by Alex Moreno · 6 December 2026', 'Subtitle') +
     PIC('cover.png', 16.6, 7.3) +
     H('Summary') + P('Three days on the quay in late June. Say in two or three sentences what happened, who came and what you’d keep.') +
     H('In numbers') + TABLE([['', '2025', '2026'], ['Visitors', '3,600', '4,200'], ['Stalls', '96', '120'], ['Volunteers', '31', '40']], 3) +
     H('What went well') + UL(['Boat trips sold out every day', 'The second stage spread the crowd', 'No accidents']) +
     H('What to change') + UL(['More shade near the food stalls', 'Earlier poster printing']) +
     H('Next steps') + P('Who does what, and by when.'), accent='#1D4ED8', pictures=[('Pictures/cover.png', HARBOUR)])

text('invoice.odt', 'Invoice',
     P('Your Business Name', 'Title') + P('12 Quay Street, Harbourtown · hello@example.com', 'Subtitle') +
     H('Invoice 0001') + P(B('Bill to: ') + 'Customer name, address') + P(B('Date: ') + '6 December 2026   ' + B('Due: ') + '20 December 2026') +
     TABLE([['Item', 'Quantity', 'Price', 'Amount'], ['Describe the work or goods', '1', '€ 0.00', '€ 0.00'], ['', '', '', ''], ['', '', 'Total', '€ 0.00']], 4) +
     P('') + P('Please pay by bank transfer within 14 days, quoting the invoice number.', 'Small') +
     P('Bank details go here.', 'Small'), accent='#7C3AED')

text('meeting-notes.odt', 'Meeting notes',
     P('Meeting notes', 'Title') + P('Festival committee · Thursday 10 December 2026 · Room 2', 'Subtitle') +
     P(B('Present: ') + 'Alex Moreno, Sam Lee, Priya Shah') + P(B('Apologies: ') + 'Jo Park') +
     H('Agenda') + UL(['Stall fees for 2027', 'Second stage', 'Any other business']) +
     H('Notes') + P('Write what was said, one point to a paragraph.') +
     H('Decisions') + UL(['Stall fees stay at € 75']) +
     H('Actions') + TABLE([['Who', 'What', 'By'], ['Sam', 'Ask the council about the quay', '17 Dec'], ['Priya', 'Price the second stage', '7 Jan']], 3),
     accent='#B45309')

# ---- spreadsheets -------------------------------------------------------------------------
SHEET_STYLES = f'''<?xml version="1.0" encoding="UTF-8"?><office:document-styles {NS}><office:font-face-decls><style:font-face style:name="Carlito" svg:font-family="Carlito"/></office:font-face-decls>
<office:styles><style:default-style style:family="table-cell"><style:text-properties style:font-name="Carlito" fo:font-size="11pt"/></style:default-style></office:styles></office:document-styles>'''
SHEET_AUTO = ('<office:automatic-styles>'
              '<style:style style:name="co1" style:family="table-column"><style:table-column-properties style:column-width="5.2cm"/></style:style>'
              '<style:style style:name="co2" style:family="table-column"><style:table-column-properties style:column-width="2.4cm"/></style:style>'
              '<style:style style:name="T" style:family="table-cell"><style:text-properties fo:font-size="16pt" fo:color="#15803D" fo:font-weight="bold"/></style:style>'
              '<style:style style:name="H" style:family="table-cell"><style:table-cell-properties fo:background-color="#DCFCE7" fo:border-bottom="0.5pt solid #16A34A"/><style:text-properties fo:font-weight="bold"/></style:style>'
              '<style:style style:name="S" style:family="table-cell"><style:table-cell-properties fo:border-top="0.5pt solid #16A34A"/><style:text-properties fo:font-weight="bold"/></style:style>'
              '</office:automatic-styles>')

def cell(v, style=None):
    st = f' table:style-name="{style}"' if style else ''
    if isinstance(v, list) and v and str(v[0]).startswith('='):   # [formula, its value now]
        return f'<table:table-cell{st} table:formula="of:{esc(v[0])}" office:value-type="float" office:value="{v[1]}"><text:p>{v[1]}</text:p></table:table-cell>'
    if isinstance(v, (int, float)):
        return f'<table:table-cell{st} office:value-type="float" office:value="{v}"><text:p>{v}</text:p></table:table-cell>'
    if v == '':
        return f'<table:table-cell{st}/>'
    return f'<table:table-cell{st} office:value-type="string"><text:p>{esc(v)}</text:p></table:table-cell>'

def sheet(name, title, tables):
    body = ''
    for tname, cols, rows in tables:
        body += f'<table:table table:name="{esc(tname)}"><table:table-column table:style-name="co1"/><table:table-column table:style-name="co2" table:number-columns-repeated="{cols - 1}"/>'
        for r in rows:
            styles = r[1] if isinstance(r, tuple) else None
            vals = r[0] if isinstance(r, tuple) else r
            body += '<table:table-row>' + ''.join(cell(v, styles) for v in vals) + '</table:table-row>'
        body += '</table:table>'
    content = f'<?xml version="1.0" encoding="UTF-8"?><office:document-content {NS}>{SHEET_AUTO}<office:body><office:spreadsheet>{body}</office:spreadsheet></office:body></office:document-content>'
    write(name, 'application/vnd.oasis.opendocument.spreadsheet', content, SHEET_STYLES, title)

sheet('budget.ods', 'Budget', [('Budget', 6, [
    (['Budget 2027'], 'T'), [''], (['Spending', 'Q1', 'Q2', 'Q3', 'Q4', 'Total'], 'H'),
    ['Rent and venues', 1200, 3400, 7800, 0, ['=SUM([.B4:.E4])', 12400]], ['Printing', 310, 620, 310, 0, ['=SUM([.B5:.E5])', 1240]],
    ['Travel', 0, 900, 3000, 0, ['=SUM([.B6:.E6])', 3900]], ['Insurance', 2300, 0, 0, 0, ['=SUM([.B7:.E7])', 2300]],
    (['Total', ['=SUM([.B4:.B7])', 3810], ['=SUM([.C4:.C7])', 4920], ['=SUM([.D4:.D7])', 11110], ['=SUM([.E4:.E7])', 0], ['=SUM([.F4:.F7])', 19840]], 'S'), [''],
    (['Income', 'Q1', 'Q2', 'Q3', 'Q4', 'Total'], 'H'), ['Grants', 6000, 6000, 0, 0, ['=SUM([.B11:.E11])', 12000]], ['Fees', 0, 2400, 6600, 0, ['=SUM([.B12:.E12])', 9000]],
    (['Total', ['=SUM([.B11:.B12])', 6000], ['=SUM([.C11:.C12])', 8400], ['=SUM([.D11:.D12])', 6600], ['=SUM([.E11:.E12])', 0], ['=SUM([.F11:.F12])', 21000]], 'S'), [''],
    (['Left over', '', '', '', '', ['=[.F13]-[.F8]', 1160]], 'S')])])

sheet('weekly-planner.ods', 'Weekly planner', [('Week', 6, [
    (['Weekly planner'], 'T'), ['Week of', '7 December 2026'], [],
    (['Time', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday'], 'H')] +
    [[f'{h:02d}:00', '', '', '', '', ''] for h in range(8, 19)] + [[''], (['To do this week'], 'H'), ['☐'], ['☐'], ['☐']])])

# ---- slides -------------------------------------------------------------------------------
SLIDE_STYLES = f'''<?xml version="1.0" encoding="UTF-8"?><office:document-styles {NS}>
<office:font-face-decls><style:font-face style:name="Carlito" svg:font-family="Carlito"/></office:font-face-decls>
<office:styles><style:default-style style:family="graphic"><style:text-properties style:font-name="Carlito" fo:font-size="20pt"/></style:default-style></office:styles>
<office:automatic-styles><style:page-layout style:name="PM1"><style:page-layout-properties fo:page-width="28cm" fo:page-height="15.75cm" style:print-orientation="landscape"/></style:page-layout>
<style:style style:name="dpbg" style:family="drawing-page"><style:drawing-page-properties draw:background-size="full" draw:fill="solid" draw:fill-color="#FFFFFF"/></style:style></office:automatic-styles>
<office:master-styles><style:master-page style:name="Default" style:page-layout-name="PM1" draw:style-name="dpbg"/></office:master-styles></office:document-styles>'''
SLIDE_AUTO = ('<office:automatic-styles>'
              '<style:style style:name="dark" style:family="drawing-page"><style:drawing-page-properties presentation:background-visible="true" draw:fill="solid" draw:fill-color="#0F2A44"/></style:style>'
              '<style:style style:name="light" style:family="drawing-page"><style:drawing-page-properties draw:fill="solid" draw:fill-color="#FFFFFF"/></style:style>'
              '<style:style style:name="tw" style:family="presentation"><style:graphic-properties draw:stroke="none" draw:fill="none"/><style:text-properties fo:font-size="44pt" fo:font-weight="bold" fo:color="#FFFFFF"/></style:style>'
              '<style:style style:name="sw" style:family="presentation"><style:graphic-properties draw:stroke="none" draw:fill="none"/><style:text-properties fo:font-size="22pt" fo:color="#CBD5E1"/></style:style>'
              '<style:style style:name="td" style:family="presentation"><style:graphic-properties draw:stroke="none" draw:fill="none"/><style:text-properties fo:font-size="34pt" fo:font-weight="bold" fo:color="#0F2A44"/></style:style>'
              '<style:style style:name="bd" style:family="presentation"><style:graphic-properties draw:stroke="none" draw:fill="none"/><style:text-properties fo:font-size="22pt" fo:color="#334155"/></style:style>'
              '<style:style style:name="bar" style:family="graphic"><style:graphic-properties draw:stroke="none" draw:fill="solid" draw:fill-color="#F59E0B"/></style:style>'
              '</office:automatic-styles>')
def frame(cls, style, x, y, w, h, paras, bullets=False):
    inner = ('<text:list>' + ''.join(f'<text:list-item><text:p>{esc(p)}</text:p></text:list-item>' for p in paras) + '</text:list>') if bullets else ''.join(f'<text:p>{esc(p)}</text:p>' for p in paras)
    return f'<draw:frame presentation:style-name="{style}" presentation:class="{cls}" svg:x="{x}cm" svg:y="{y}cm" svg:width="{w}cm" svg:height="{h}cm"><draw:text-box>{inner}</draw:text-box></draw:frame>'
slides = (
    '<draw:page draw:name="Title" draw:style-name="dark" draw:master-page-name="Default">' +
    frame('title', 'tw', 1.6, 4.2, 22, 3, ['Your big idea']) + frame('subtitle', 'sw', 1.6, 7.6, 22, 2.4, ['Who it’s for · the date']) +
    '<draw:rect draw:style-name="bar" svg:x="1.6cm" svg:y="10.8cm" svg:width="5cm" svg:height="0.35cm"/></draw:page>' +
    '<draw:page draw:name="Problem" draw:style-name="light" draw:master-page-name="Default">' + frame('title', 'td', 1.6, 1.0, 24, 2.2, ['The problem']) +
    frame('outline', 'bd', 1.6, 3.8, 24, 10, ['Who has it', 'What it costs them today', 'Why now'], True) + '</draw:page>' +
    '<draw:page draw:name="Plan" draw:style-name="light" draw:master-page-name="Default">' + frame('title', 'td', 1.6, 1.0, 24, 2.2, ['Our plan']) +
    frame('outline', 'bd', 1.6, 3.8, 24, 10, ['What we’ll do', 'What we need', 'How we’ll know it worked'], True) + '</draw:page>' +
    '<draw:page draw:name="Ask" draw:style-name="dark" draw:master-page-name="Default">' + frame('title', 'tw', 1.6, 5, 24, 3, ['Thank you']) +
    frame('subtitle', 'sw', 1.6, 8.4, 24, 2, ['alex@example.com']) + '</draw:page>')
content = f'<?xml version="1.0" encoding="UTF-8"?><office:document-content {NS}>{SLIDE_AUTO}<office:body><office:presentation>{slides}</office:presentation></office:body></office:document-content>'
write('pitch-slides.odp', 'application/vnd.oasis.opendocument.presentation', content, SLIDE_STYLES, 'Pitch slides')

index = [
    {'id': 'letter', 'title': 'Letter', 'category': 'letters', 'kind': 'document', 'description': 'Your address on the right, the date, a subject line and room for the words.', 'fonts': 'Carlito'},
    {'id': 'report', 'title': 'Event report', 'category': 'reports', 'kind': 'document', 'description': 'A cover band, headings, a picture beside the text and a cost table.', 'fonts': 'Carlito, Caladea'},
    {'id': 'cv', 'title': 'CV', 'category': 'cvs', 'kind': 'document', 'description': 'Profile, experience, education and skills, in a calm teal.', 'fonts': 'Carlito'},
    {'id': 'invoice', 'title': 'Invoice', 'category': 'letters', 'kind': 'document', 'description': 'Who it’s to, what for, the total and how to pay.', 'fonts': 'Carlito'},
    {'id': 'meeting-notes', 'title': 'Meeting notes', 'category': 'reports', 'kind': 'document', 'description': 'Who came, the agenda, decisions and who does what by when.', 'fonts': 'Carlito'},
    {'id': 'budget', 'title': 'Budget', 'category': 'budgets', 'kind': 'sheet', 'description': 'Spending and income by quarter, with totals that add themselves up.', 'fonts': 'Carlito'},
    {'id': 'weekly-planner', 'title': 'Weekly planner', 'category': 'budgets', 'kind': 'sheet', 'description': 'Monday to Friday by the hour, and a list for the week.', 'fonts': 'Carlito'},
    {'id': 'pitch-slides', 'title': 'Pitch slides', 'category': 'slides', 'kind': 'slides', 'description': 'A dark title slide, the problem, the plan and a thank-you.', 'fonts': 'Carlito'},
]
odf = {'document': 'odt', 'sheet': 'ods', 'slides': 'odp'}
ms = {'document': 'docx', 'sheet': 'xlsx', 'slides': 'pptx'}
for t in index:
    t['files'] = {ms[t['kind']]: f"{t['id']}.{ms[t['kind']]}", odf[t['kind']]: f"{t['id']}.{odf[t['kind']]}"}
json.dump(index, open(os.path.join(OUT, 'templates.json'), 'w'), indent=1, ensure_ascii=False)
print('\n'.join(sorted(os.listdir(OUT))))
