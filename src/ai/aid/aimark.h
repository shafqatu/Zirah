// SPDX-License-Identifier: GPL-3.0-or-later
// Marks a picture the painter made as made by AI, in a way programs can read
// (the EU AI Act, article 50(2)): IPTC's digital source type
// "trainedAlgorithmicMedia", the mark photo apps, search engines and C2PA
// readers look for, in an XMP packet (an iTXt chunk right after IHDR, where
// readers find it before the picture data). Only that: no words asked for, no
// time, no computer's or person's name. The picture itself doesn't change.
#pragma once

#include <QByteArray>
#include <QtEndian>

namespace aimark {

inline quint32 crc32(const QByteArray &data)
{
    static const auto table = [] {
        struct T { quint32 v[256]; } t{};
        for (quint32 n = 0; n < 256; ++n) {
            quint32 c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t.v[n] = c;
        }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (const char ch : data) c = table.v[(c ^ quint8(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

inline QByteArray chunk(const QByteArray &type, const QByteArray &body)
{
    QByteArray out(4, '\0');
    qToBigEndian<quint32>(quint32(body.size()), out.data());
    const QByteArray typed = type + body;
    out += typed;
    QByteArray crc(4, '\0');
    qToBigEndian<quint32>(crc32(typed), crc.data());
    return out + crc;
}

inline const QByteArray &xmp()
{
    static const QByteArray packet =
        "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
        " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
        "  <rdf:Description rdf:about=\"\"\n"
        "    xmlns:Iptc4xmpExt=\"http://iptc.org/std/Iptc4xmpExt/2008-02-29/\"\n"
        "    xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"\n"
        "    xmlns:dc=\"http://purl.org/dc/elements/1.1/\"\n"
        "    Iptc4xmpExt:DigitalSourceType=\"http://cv.iptc.org/newscodes/digitalsourcetype/trainedAlgorithmicMedia\"\n"
        "    xmp:CreatorTool=\"Zirah AI (stable-diffusion.cpp)\">\n"
        "   <dc:description><rdf:Alt><rdf:li xml:lang=\"x-default\">Made by AI</rdf:li></rdf:Alt></dc:description>\n"
        "  </rdf:Description>\n"
        " </rdf:RDF>\n"
        "</x:xmpmeta>\n"
        "<?xpacket end=\"r\"?>";
    return packet;
}

// The PNG with the mark; a PNG that has an XMP packet already, or isn't a PNG
// as the painter writes them (IHDR first), comes back as it was
inline QByteArray markPng(const QByteArray &png)
{
    static const QByteArray sig("\x89PNG\r\n\x1a\n", 8);
    if (!png.startsWith(sig) || png.size() < 8 + 25 || png.mid(12, 4) != "IHDR") return png;
    // Walk the chunks: one called iTXt with the XMP keyword means it's marked
    qsizetype at = 8;
    while (at + 12 <= png.size()) {
        const quint32 len = qFromBigEndian<quint32>(png.constData() + at);
        if (len > quint32(png.size())) return png;
        const QByteArray type = png.mid(at + 4, 4);
        if (type == "iTXt" && png.mid(at + 8, 18) == QByteArray("XML:com.adobe.xmp\0", 18)) return png;
        if (type == "IEND") break;
        at += 12 + qsizetype(len);
    }
    const qsizetype ihdrEnd = 8 + 4 + 4 + 13 + 4;
    // iTXt: keyword, 0, not compressed (0, 0), no language, 0, no translated keyword, 0, the text
    const QByteArray body = QByteArray("XML:com.adobe.xmp", 17) + QByteArray("\0\0\0\0\0", 5) + xmp();
    return png.left(ihdrEnd) + chunk("iTXt", body) + png.mid(ihdrEnd);
}

} // namespace aimark
