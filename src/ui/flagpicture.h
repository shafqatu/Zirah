// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// A country's flag for the way to type (the top bar, the typing menu, the
// Ctrl+Space strip; the canvas board "KeyboardFlag", 21 Dec 2026). Drawn from
// Noto Color Emoji, which Zirah has already: the flag emoji of the two
// letters, cut to the flag itself and fitted into the box. In the Mono look
// it is black and white, the colours in between as an even dither.
// In QML: FlagPicture { code: "pk"; mono: Theme.t.style === "mono" }
// (code "here": the country this computer is set to)
// `ready` is false when the font has no flag for the code: show letters then.
#include <QImage>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class FlagPicture : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString code READ code WRITE setCode NOTIFY changed)
    Q_PROPERTY(bool mono READ mono WRITE setMono NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    // The flag's own width for a height (its shape: 4:3 to 2:1)
    Q_PROPERTY(qreal aspect READ aspect NOTIFY changed)

public:
    explicit FlagPicture(QQuickItem *parent = nullptr);
    QString code() const { return m_code; }
    void setCode(const QString &code);
    bool mono() const { return m_mono; }
    void setMono(bool on);
    bool ready() const { return !m_flag.isNull(); }
    qreal aspect() const { return m_flag.isNull() ? 1.5 : qreal(m_flag.width()) / m_flag.height(); }
    void paint(QPainter *painter) override;

    /** The flag cut out of the emoji font, or a null picture (no such flag). */
    static QImage flag(const QString &code);
    /** Black and white with an ordered dither, alpha kept as on or off. */
    static QImage dithered(const QImage &image);

signals:
    void changed();

private:
    QString m_code;
    bool m_mono = false;
    QImage m_flag;
};
