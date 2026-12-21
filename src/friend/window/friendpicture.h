// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The friend's screen: unpacks the pictures in a walled-off program
// (zirah-friend-view, ../view), paints them as large as the item allows, and
// turns the mouse and the keys into what may be said (../CONTRACT.md).
#include <QImage>
#include <QProcess>
#include <QQuickItem>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class FriendPicture : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool here READ here NOTIFY pictureChanged)          // a picture has come
    Q_PROPERTY(QRectF picture READ picture NOTIFY pictureChanged)  // where it is in the item
    Q_PROPERTY(QSize size READ size NOTIFY pictureChanged)
    Q_PROPERTY(bool broken READ broken NOTIFY pictureChanged)      // given up: the pictures can't be unpacked here
    signals:
    void pictureChanged();
    void lineGrew();                                              // a line is being drawn: see "line"
    void noteWanted(double x, double y);                          // a click with the note tool, 0…1

public:
    explicit FriendPicture(QQuickItem *parent = nullptr);
    ~FriendPicture() override;
    bool here() const { return !m_image.isNull(); }
    QRectF picture() const;
    QSize size() const { return m_image.size(); }
    bool broken() const { return m_failures >= kFailures; }
    void show(const QImage &image);           // (samples)
    void unpack(const QByteArray &vp8);       // the next picture

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

private:
    bool place(const QPointF &p, double *x, double *y) const;
    void pointer(const QPointF &p);
    void sendPointer();
    void letGo();
    void key(QKeyEvent *e, bool on);
    void read();
    void startView();

    QImage m_image;
    bool m_new = false;
    QProcess *m_view = nullptr;
    QByteArray m_in;
    int m_behind = 0;        // pictures given and not back yet
    static constexpr int kFailures = 20;
    int m_failures = 0;      // the program stopped, with no picture in between
    QTimer m_move;           // the pointer's place, at most 40 times a second
    QPointF m_at;
    bool m_moved = false;
    Qt::MouseButtons m_down;
    QHash<int, int> m_keys;  // scan code → what was sent
    // The line being drawn
    int m_line = 0;
    QList<double> m_points, m_fresh;
};
