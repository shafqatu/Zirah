// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// A picture that fills its box, with round corners and a thin edge, drawn the
// same with and without a graphics chip (clipping to round corners needs one).
// For small pictures Zirah made itself: the search box's photos, the albums
// in Zirah Pictures. Read and scaled off the main thread.
// In QML: RoundPicture { source: "/…/x.jpg"; radius: 8; edge: … }
#include <QColor>
#include <QImage>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class RoundPicture : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    // A file's path, or a data: address (JPEG or PNG)
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(qreal radius READ radius WRITE setRadius NOTIFY changed)
    Q_PROPERTY(QColor edge READ edge WRITE setEdge NOTIFY changed)
    // The whole picture in the box instead of filling it
    Q_PROPERTY(bool whole READ whole WRITE setWhole NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)

public:
    explicit RoundPicture(QQuickItem *parent = nullptr);
    QString source() const { return m_source; }
    void setSource(const QString &s);
    qreal radius() const { return m_radius; }
    void setRadius(qreal r) { if (r != m_radius) { m_radius = r; update(); emit changed(); } }
    QColor edge() const { return m_edge; }
    void setEdge(const QColor &c) { if (c != m_edge) { m_edge = c; update(); emit changed(); } }
    bool whole() const { return m_whole; }
    void setWhole(bool on) { if (on != m_whole) { m_whole = on; update(); emit changed(); } }
    bool ready() const { return !m_image.isNull(); }
    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    QString m_source;
    QImage m_image;
    QColor m_edge = Qt::transparent;
    qreal m_radius = 0;
    bool m_whole = false;
    quint64 m_turn = 0;
};
