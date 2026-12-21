// SPDX-License-Identifier: GPL-3.0-or-later
#include "friendpicture.h"

#include "friendwire.h"
#include "giveapp.h"

#include <QCoreApplication>
#include <QHoverEvent>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QtEndian>

#include <cmath>

namespace
{
constexpr int kMaxSide = 8192, kMaxPixels = 16 << 20;   // (a friend's screen, not a stranger's bomb)
}

FriendPicture::FriendPicture(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setActiveFocusOnTab(true);
    m_move.setInterval(25);
    connect(&m_move, &QTimer::timeout, this, &FriendPicture::sendPointer);
    GiveApp::create(nullptr, nullptr)->setPicture(this);
}

FriendPicture::~FriendPicture()
{
    if (!m_view) return;
    m_view->disconnect(this);
    m_view->kill();
    m_view->waitForFinished(500);
}

QRectF FriendPicture::picture() const
{
    if (m_image.isNull()) return {};
    const QSizeF s = QSizeF(m_image.size()).scaled(size_t(width()) ? QSizeF(width(), height()) : QSizeF(1, 1), Qt::KeepAspectRatio);
    return {QPointF(std::round((width() - s.width()) / 2), std::round((height() - s.height()) / 2)), s};
}

void FriendPicture::show(const QImage &image)
{
    const bool other = image.size() != m_image.size();
    m_image = image;
    m_new = true;
    if (other) emit pictureChanged();
    update();
}

void FriendPicture::startView()
{
    m_view = new QProcess(this);
    m_in.clear();
    m_behind = 0;
    QProcessEnvironment env;
    for (const char *keep : {"PATH", "HOME", "LANG", "XDG_RUNTIME_DIR"})
        if (qEnvironmentVariableIsSet(keep)) env.insert(QLatin1String(keep), qEnvironmentVariable(keep));
    m_view->setProcessEnvironment(env);
    m_view->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    const QString own = qEnvironmentVariable("ZIRAH_FRIEND_VIEW");   // (a build folder's, as line.cpp)
    if (!own.isEmpty() && !QCoreApplication::applicationDirPath().startsWith(u"/usr/")) m_view->setProgram(own);
    else {
        m_view->setProgram(QStringLiteral("/usr/libexec/zirah-seal"));
        m_view->setArguments({QStringLiteral("friend-view"), QStringLiteral("--")});
    }
    connect(m_view, &QProcess::readyReadStandardOutput, this, &FriendPicture::read);
    connect(m_view, &QProcess::finished, this, [this] {
        // A picture it couldn't stand: a new one starts with the next whole picture
        m_view->deleteLater();
        m_view = nullptr;
        if (++m_failures < kFailures) GiveApp::instance()->say({{"t", "look"}});
        else {   // an old picture that stands still would look like their screen
            m_image = QImage();
            update();
            emit pictureChanged();
        }
    });
    m_view->start();
}

void FriendPicture::unpack(const QByteArray &vp8)
{
    if (!m_view) {
        if (broken()) return;
        startView();
    }
    // Not keeping up: wait for a whole picture rather than pile them up
    if (m_behind > 30 && (uchar(vp8[0]) & 1)) return;
    char head[4];
    qToLittleEndian<quint32>(quint32(vp8.size()), head);
    m_view->write(head, 4);
    m_view->write(vp8);
    ++m_behind;
}

void FriendPicture::read()
{
    m_in += m_view->readAllStandardOutput();
    qsizetype at = 0;
    while (m_in.size() - at >= 8) {
        const quint32 w = qFromLittleEndian<quint32>(m_in.constData() + at), h = qFromLittleEndian<quint32>(m_in.constData() + at + 4);
        if (w == 0 || h == 0) {   // one that couldn't be unpacked
            at += 8;
            m_behind = qMax(0, m_behind - 1);
            GiveApp::instance()->say({{"t", "look"}});
            continue;
        }
        if (w > kMaxSide || h > kMaxSide || qint64(w) * h > kMaxPixels) {
            m_view->kill();
            return;
        }
        const qsizetype n = qsizetype(w) * h * 4;
        if (m_in.size() - at - 8 < n) break;
        const QImage image = QImage(reinterpret_cast<const uchar *>(m_in.constData()) + at + 8, int(w), int(h), int(w) * 4, QImage::Format_RGB32).copy();
        at += 8 + n;
        m_behind = qMax(0, m_behind - 1);
        m_failures = 0;
        show(image);
    }
    m_in.remove(0, at);
}

QSGNode *FriendPicture::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(old);
    if (m_image.isNull() || !window()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new QSGSimpleTextureNode;
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        m_new = true;
    }
    if (m_new) {
        node->setTexture(window()->createTextureFromImage(m_image, QQuickWindow::TextureIsOpaque));
        m_new = false;
    }
    node->setRect(picture());
    return node;
}

void FriendPicture::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    emit pictureChanged();
    update();
}

bool FriendPicture::place(const QPointF &p, double *x, double *y) const
{
    const QRectF r = picture();
    if (r.isEmpty()) return false;
    *x = qBound(0.0, (p.x() - r.x()) / r.width(), 1.0);
    *y = qBound(0.0, (p.y() - r.y()) / r.height(), 1.0);
    return r.contains(p);
}

void FriendPicture::pointer(const QPointF &p)
{
    m_at = p;
    m_moved = true;
    if (!m_move.isActive()) {
        sendPointer();
        m_move.start();
    }
}

void FriendPicture::sendPointer()
{
    if (!m_moved) {
        m_move.stop();
        return;
    }
    m_moved = false;
    GiveApp *g = GiveApp::instance();
    double x = 0, y = 0;
    const bool in = place(m_at, &x, &y);
    if (g->may() == u"use" && (in || m_down)) g->say({{"t", "move"}, {"x", x}, {"y", y}});
    else if (g->may() == u"point") g->say(in ? QJsonObject{{"t", "at"}, {"x", x}, {"y", y}} : QJsonObject{{"t", "away"}});
}

void FriendPicture::hoverMoveEvent(QHoverEvent *e) { pointer(e->position()); }

void FriendPicture::hoverLeaveEvent(QHoverEvent *)
{
    m_moved = false;
    if (GiveApp::instance()->may() == u"point") GiveApp::instance()->say({{"t", "away"}});
}

void FriendPicture::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    GiveApp *g = GiveApp::instance();
    double x = 0, y = 0;
    if (!place(e->position(), &x, &y) || g->may() == u"see" || g->paused()) return;
    if (g->may() == u"use") {
        pointer(e->position());
        sendPointer();
        const int n = e->button() == Qt::LeftButton ? 1 : e->button() == Qt::MiddleButton ? 2 : 3;
        m_down |= e->button();
        g->say({{"t", "button"}, {"n", n}, {"on", true}});
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    if (g->tool() == u"note") emit noteWanted(x, y);
    else if (g->tool() == u"draw") {
        m_line = g->nextId();
        m_points = m_fresh = {x, y};
    } else {
        const int id = g->nextId();
        g->say({{"t", "ring"}, {"id", id}, {"x", x}, {"y", y}});
        g->addMark({{"id", id}, {"kind", "ring"}, {"x", x}, {"y", y}});
    }
}

void FriendPicture::mouseMoveEvent(QMouseEvent *e)
{
    pointer(e->position());
    if (!m_line) return;
    double x = 0, y = 0;
    place(e->position(), &x, &y);
    if (std::abs(x - m_points[m_points.size() - 2]) + std::abs(y - m_points.last()) < 0.002 || m_points.size() > 2000) return;
    m_points << x << y;
    m_fresh << x << y;
    GiveApp *g = GiveApp::instance();
    QVariantList all;
    for (double v : std::as_const(m_points)) all << v;
    g->addMark({{"id", m_line}, {"kind", "line"}, {"points", all}});
    if (m_fresh.size() >= 16) {
        QJsonArray p;
        for (double v : std::as_const(m_fresh)) p << v;
        g->say({{"t", "draw"}, {"id", m_line}, {"p", p}});
        m_fresh.clear();
    }
    emit lineGrew();
}

void FriendPicture::mouseReleaseEvent(QMouseEvent *e)
{
    GiveApp *g = GiveApp::instance();
    if (m_down & e->button()) {
        pointer(e->position());
        sendPointer();
        m_down &= ~Qt::MouseButtons(e->button());
        g->say({{"t", "button"}, {"n", e->button() == Qt::LeftButton ? 1 : e->button() == Qt::MiddleButton ? 2 : 3}, {"on", false}});
    }
    if (m_line && e->button() == Qt::LeftButton) {
        if (!m_fresh.isEmpty()) {
            QJsonArray p;
            for (double v : std::as_const(m_fresh)) p << v;
            g->say({{"t", "draw"}, {"id", m_line}, {"p", p}});
        }
        m_line = 0;
        m_points.clear();
        m_fresh.clear();
    }
}

void FriendPicture::mouseUngrabEvent()
{
    letGo();
    m_line = 0;
}

void FriendPicture::letGo()
{
    GiveApp *g = GiveApp::instance();
    for (const auto &[button, n] : {std::pair{Qt::LeftButton, 1}, {Qt::MiddleButton, 2}, {Qt::RightButton, 3}})
        if (m_down & button) g->say({{"t", "button"}, {"n", n}, {"on", false}});
    m_down = {};
    for (int n : std::as_const(m_keys)) g->say({{"t", "key"}, {"n", n}, {"on", false}});
    m_keys.clear();
}

void FriendPicture::wheelEvent(QWheelEvent *e)
{
    GiveApp *g = GiveApp::instance();
    if (g->may() != u"use") return;
    pointer(e->position());
    sendPointer();
    // Notches: down and right are positive
    const QPointF d = -QPointF(e->angleDelta()) / 120.0;
    if (!d.isNull()) g->say({{"t", "wheel"}, {"x", qBound(-100.0, d.x(), 100.0)}, {"y", qBound(-100.0, d.y(), 100.0)}});
}

void FriendPicture::key(QKeyEvent *e, bool on)
{
    GiveApp *g = GiveApp::instance();
    const int scan = int(e->nativeScanCode());
    if (g->may() != u"use" || scan < 9 || scan - 8 > friendwire::kMaxKey) {
        e->ignore();
        return;
    }
    if (e->isAutoRepeat()) return;   // (the other computer repeats it itself)
    QJsonObject m{{"t", "key"}, {"n", scan - 8}, {"on", on}};
    const QString text = e->text();
    if (on && !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) && text.toUcs4().size() == 1 && QChar::isPrint(text.toUcs4().first())) m.insert(QStringLiteral("s"), text);
    if (on) m_keys.insert(scan, scan - 8);
    else if (!m_keys.remove(scan)) return;
    g->say(m);
}

void FriendPicture::keyPressEvent(QKeyEvent *e) { key(e, true); }
void FriendPicture::keyReleaseEvent(QKeyEvent *e) { key(e, false); }
void FriendPicture::focusOutEvent(QFocusEvent *e)
{
    letGo();
    QQuickItem::focusOutEvent(e);
}
