#!/usr/bin/env python3
# Makes a made-up home folder (Alex's) for testing Search: text, Markdown,
# Word, Excel, LibreOffice, PDF, EPUB, a photo with camera details, a song,
# hidden folders search must never read, and a folder to leave out.
# Usage: make-home.py DIR   (ffmpeg makes the photo and the song)
import os, sys, zipfile, subprocess, time
H = sys.argv[1]
def w(path, text, mode="w"):
    p = os.path.join(H, path); os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, mode) as f: f.write(text)
    return p
def ago(path, days):
    t = time.time() - days * 86400
    os.utime(os.path.join(H, path), (t, t))

w("Documents/Moving checklist.md", "# Moving checklist\n\n- [ ] get the deposit back from the landlord\n- [ ] ask about pets (Miso)\n- [x] book the van for Saturday\n")
w("Documents/School/Minutes 14 Oct.md", "# Minutes, 14 October\n\nThe committee agreed the budget for the school trip: 1,200 for the coach.\nSam Lee will write to the parents.\n")
w("Documents/budget-notes.md", "Budget notes\n\nRent goes up in March. Keep the food budget under 420 a month.\n")
w("Desktop/ideas.txt", "Quarterly forecast ideas: a bigger garden, fewer meetings.\n")
w("Projects/site/node_modules/left/readme.txt", "this folder is left out of search\n")
w("Projects/site/index.html", "<html><body><h1>Harbour Bank</h1><p>Opening hours</p></body></html>")
# Hidden: search must never read these
w(".ssh/id_secret_note", "never-searched-secret-words\n")
w(".local/share/zirah/mail/inbox.eml", "Subject: never-searched-mail-words\n")
w(".mozilla/firefox/x.default/notes.txt", "never-searched-firefox-words\n")

def docx(path, paras, title):
    body = "".join(f"<w:p><w:r><w:t>{p}</w:t></w:r></w:p>" for p in paras)
    p = os.path.join(H, path); os.makedirs(os.path.dirname(p), exist_ok=True)
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"/>')
        z.writestr("word/document.xml", '<?xml version="1.0"?><w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>' + body + '</w:body></w:document>')
        z.writestr("docProps/core.xml", f'<?xml version="1.0"?><cp:coreProperties xmlns:cp="x" xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>{title}</dc:title></cp:coreProperties>')
docx("Documents/Letter to Harbour Lettings.docx", ["Dear Harbour Lettings,", "I would like to ask the landlord about the deposit before we move.", "Alex"], "Letter to Harbour Lettings")

def xlsx(path, rows):
    strings = []; sheet = []
    for r, row in enumerate(rows, 1):
        cells = []
        for c, v in enumerate(row):
            ref = chr(65 + c) + str(r)
            if isinstance(v, str):
                strings.append(v); cells.append(f'<c r="{ref}" t="s"><v>{len(strings)-1}</v></c>')
            else:
                cells.append(f'<c r="{ref}"><v>{v}</v></c>')
        sheet.append(f'<row r="{r}">' + "".join(cells) + '</row>')
    p = os.path.join(H, path); os.makedirs(os.path.dirname(p), exist_ok=True)
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("xl/sharedStrings.xml", '<?xml version="1.0"?><sst xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">' + "".join(f"<si><t>{s}</t></si>" for s in strings) + "</sst>")
        z.writestr("xl/worksheets/sheet1.xml", '<?xml version="1.0"?><worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><sheetData>' + "".join(sheet) + "</sheetData></worksheet>")
xlsx("Documents/Budget 2027.xlsx", [["Budget 2027", "", "", ""], ["", "Monthly", "Yearly", "Share"], ["Rent", 1250, 15000, "38%"], ["Food", 420, 5040, "13%"],
     ["Energy", 160, 1920, "5%"], ["Travel", 210, 2520, "6%"], ["Savings", 600, 7200, "18%"], ["Budget left", 610, 7320, "19%"], [], ["Total", 3250, 39000, "100%"]])

def odt(path, text):
    p = os.path.join(H, path); os.makedirs(os.path.dirname(p), exist_ok=True)
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("mimetype", "application/vnd.oasis.opendocument.text")
        z.writestr("content.xml", '<?xml version="1.0"?><office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"><office:body><office:text>' + "".join(f"<text:p>{t}</text:p>" for t in text) + "</office:text></office:body></office:document-content>")
odt("Documents/Home/Renovation plan.odt", ["Renovation plan", "Keep the kitchen budget under 9,000 and the bathroom under 6,000."])

def epub(path, title, chapters):
    p = os.path.join(H, path); os.makedirs(os.path.dirname(p), exist_ok=True)
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("mimetype", "application/epub+zip")
        z.writestr("META-INF/container.xml", '<?xml version="1.0"?><container><rootfiles><rootfile full-path="OEBPS/book.opf"/></rootfiles></container>')
        items = "".join(f'<item id="c{i}" href="c{i}.xhtml"/>' for i in range(len(chapters)))
        spine = "".join(f'<itemref idref="c{i}"/>' for i in range(len(chapters)))
        z.writestr("OEBPS/book.opf", f'<?xml version="1.0"?><package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>{title}</dc:title></metadata><manifest>{items}</manifest><spine>{spine}</spine></package>')
        for i, c in enumerate(chapters):
            z.writestr(f"OEBPS/c{i}.xhtml", f'<?xml version="1.0"?><html xmlns="http://www.w3.org/1999/xhtml"><body><p>{c}</p></body></html>')
epub("Documents/Books/The lighthouse keeper.epub", "The lighthouse keeper", ["The keeper climbed the stairs at dusk.", "A storm came from the west, and the lamp held."])

def pdf(path, pages):
    objs = []; kids = []
    font = 3
    objs.append("<< /Type /Catalog /Pages 2 0 R >>")
    objs.append(None)
    objs.append("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    for text in pages:
        lines = text.split("\n")
        stream = "BT /F1 12 Tf 72 720 Td 16 TL " + " ".join("(" + l.replace("(", "\\(").replace(")", "\\)") + ") '" for l in lines) + " ET"
        objs.append(f"<< /Length {len(stream)} >>\nstream\n{stream}\nendstream")
        content = len(objs)
        objs.append(f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 {font} 0 R >> >> /Contents {content} 0 R >>")
        kids.append(len(objs))
    objs[1] = "<< /Type /Pages /Kids [" + " ".join(f"{k} 0 R" for k in kids) + f"] /Count {len(kids)} >>"
    out = "%PDF-1.4\n"; offs = []
    for i, o in enumerate(objs, 1):
        offs.append(len(out)); out += f"{i} 0 obj\n{o}\nendobj\n"
    x = len(out)
    out += f"xref\n0 {len(objs)+1}\n0000000000 65535 f \n" + "".join(f"{o:010d} 00000 n \n" for o in offs)
    out += f"trailer\n<< /Size {len(objs)+1} /Root 1 0 R >>\nstartxref\n{x}\n%%EOF\n"
    p = os.path.join(H, path); os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w") as f: f.write(out)
pdf("Documents/Home/Lease 2026.pdf", ["Tenancy agreement\nBetween Harbour Lettings and Alex", "1. Rent\nThe rent is 1,250 a month.", "4. The deposit\nThe tenant pays a deposit of 1,800 before moving in.\nThe deposit is paid back within 10 days.\nNo pets may be kept without the landlord's written consent.",
     "5. Repairs", "6. Ending the tenancy", "7. Notices", "8. Signatures"])
pdf("Documents/Money/Tax return 2025.pdf", ["Tax return 2025\nIncome and tax paid for the year."])
pdf("Downloads/Lisbon trip budget.pdf", ["Lisbon trip budget\nFlights, hotel and food."])

# A photo with camera details, a song with tags (ffmpeg)
os.makedirs(os.path.join(H, "Pictures"), exist_ok=True); os.makedirs(os.path.join(H, "Music"), exist_ok=True)
subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "gradients=s=1200x800:c0=0x3b82f6:c1=0xfbbf24", "-frames:v", "1",
                os.path.join(H, "Pictures/IMG_4471.jpg")], check=True)
subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=440:duration=3", "-metadata", "title=Harbour Lights",
                "-metadata", "artist=The Made-up Band", "-metadata", "album=Example Songs", "-metadata", "date=2024",
                os.path.join(H, "Music/Harbour Lights.mp3")], check=True)
# Disk image: names only
w("Downloads/ISOs/debian.iso", "not really an iso\n")
ago("Documents/School/Minutes 14 Oct.md", 51)
ago("Downloads/Lisbon trip budget.pdf", 22)
ago("Documents/Money/Tax return 2025.pdf", 672)
print("made", H)
