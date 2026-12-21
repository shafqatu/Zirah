// SPDX-License-Identifier: GPL-3.0-or-later
#include "flagpicture.h"

#include <QFont>
#include <QFontMetrics>
#include <QHash>
#include <QLocale>
#include <QPainter>
#include <QFontInfo>
#include <QQuickWindow>

namespace
{
// The emoji font's pictures are 136 x 128; drawn at about that size they stay sharp
constexpr int kDraw = 109;

QString indicators(const QString &code)
{
    QString out;
    for (const QChar c : code.toLower()) {
        if (c < u'a' || c > u'z') return {};
        const char32_t ri = 0x1F1E6 + char32_t(c.unicode() - u'a');
        out += QString::fromUcs4(&ri, 1);
    }
    return out;
}
}

FlagPicture::FlagPicture(QQuickItem *parent) : QQuickPaintedItem(parent) { setAntialiasing(true); }

QImage FlagPicture::flag(const QString &code)
{
    static QHash<QString, QImage> made;
    const QString key = code.toLower();
    if (auto it = made.constFind(key); it != made.cend()) return *it;
    QImage out;
    const QString text = key.size() == 2 ? indicators(key) : QString();
    QFont font(QStringLiteral("Noto Color Emoji"));
    font.setPixelSize(kDraw);
    font.setStyleStrategy(QFont::NoFontMerging);   // no letters from another font in its place
    const QFontMetrics metrics(font);
    if (!text.isEmpty() && QFontInfo(font).family() == QLatin1String("Noto Color Emoji") && metrics.inFontUcs4(text.toUcs4().first())) {
        QImage canvas(kDraw * 2, kDraw * 2, QImage::Format_ARGB32_Premultiplied);
        canvas.fill(Qt::transparent);
        {
            QPainter p(&canvas);
            p.setFont(font);
            p.drawText(QRect(0, 0, canvas.width(), canvas.height()), Qt::AlignCenter, text);
        }
        // One flag is one picture; two pictures side by side is the font
        // spelling out letters it has no flag for
        int left = canvas.width(), right = -1, top = canvas.height(), bottom = -1;
        for (int y = 0; y < canvas.height(); ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(canvas.constScanLine(y));
            for (int x = 0; x < canvas.width(); ++x)
                if (qAlpha(line[x]) > 24) { left = qMin(left, x); right = qMax(right, x); top = qMin(top, y); bottom = qMax(bottom, y); }
        }
        if (right > left && bottom > top) {
            const QRect box(left, top, right - left + 1, bottom - top + 1);
            if (box.width() <= box.height() * 2.4) out = canvas.copy(box);
        }
    }
    made.insert(key, out);
    return out;
}

QImage FlagPicture::dithered(const QImage &image)
{
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    QImage out = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < out.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const QRgb c = line[x];
            if (qAlpha(c) < 128) { line[x] = qRgba(0, 0, 0, 0); continue; }
            const int lum = (qRed(c) * 2126 + qGreen(c) * 7152 + qBlue(c) * 722) / 10000;
            const int threshold = (bayer[y & 3][x & 3] * 255 + 127) / 16;
            line[x] = lum > threshold ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
        }
    }
    return out;
}

void FlagPicture::setCode(const QString &code)
{
    if (code == m_code) return;
    m_code = code;
    // "here": the country this computer is set to (Control Panel's picture of the choice)
    const QString c = code == QLatin1String("here") ? QLocale::territoryToCode(QLocale().territory()).toLower() : code;
    m_flag = c.isEmpty() ? QImage() : flag(c);
    update();
    emit changed();
}

void FlagPicture::setMono(bool on)
{
    if (on == m_mono) return;
    m_mono = on;
    update();
    emit changed();
}

void FlagPicture::paint(QPainter *p)
{
    if (m_flag.isNull()) return;
    const QSizeF box(width(), height());
    QSizeF size = QSizeF(m_flag.size()).scaled(box, Qt::KeepAspectRatio);
    const QRectF at((box.width() - size.width()) / 2, (box.height() - size.height()) / 2, size.width(), size.height());
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    QImage pic = m_flag.scaled((at.size() * dpr).toSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (m_mono) pic = dithered(pic);
    pic.setDevicePixelRatio(dpr);
    p->drawImage(at.topLeft(), pic);
    // A thin black edge in Mono, so a white flag stays a flag on white
    if (m_mono) {
        p->setPen(QPen(Qt::black, 1));
        p->setBrush(Qt::NoBrush);
        p->drawRect(at.adjusted(0.5, 0.5, -0.5, -0.5));
    }
}
