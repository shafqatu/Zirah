#include "grabber.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>

#ifdef ZIRAH_HAVE_CAPTURE
#include "capture.h"
#endif

struct Grabber::Client {
#ifdef ZIRAH_HAVE_CAPTURE
    ZirahCapture::Client client;
#endif
};

namespace
{
QRect desktopRect()
{
    QRect all;
    for (QScreen *s : QGuiApplication::screens()) all |= s->geometry();
    return all;
}

#ifdef ZIRAH_HAVE_CAPTURE
Grab fromShot(const ZirahCapture::Shot &s)
{
    Grab g;
    // The client's picture points into the compositor's shared buffer, which it
    // reuses only once every copy is gone; pictures here can live on (the
    // thumbnail, pins), so they get their own memory
    g.image = s.image.copy();
    g.scale = s.scale > 0 ? s.scale : 1;
    g.image.setDevicePixelRatio(g.scale);
    g.error = s.ok() ? QString() : (s.error.isEmpty() ? QStringLiteral("invalid") : s.error);
    return g;
}
#endif
}

Grabber::Grabber()
{
#ifdef ZIRAH_HAVE_CAPTURE
    if (QGuiApplication::platformName() == QLatin1String("wayland")) m_client = std::make_unique<Client>();
#endif
    const QString fake = qEnvironmentVariable("ZIRAH_SCREENSHOT_FAKE");
    if (!available() && !fake.isEmpty()) {
        // Stretched over the whole desktop, so each screen shows its part of it
        const QImage img(fake);
        const QRect all = desktopRect();
        if (!img.isNull() && all.isValid())
            m_fake = img.scaled(all.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                         .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
}

Grabber::~Grabber() = default;

bool Grabber::available() const
{
#ifdef ZIRAH_HAVE_CAPTURE
    return m_client && m_client->client.available();
#else
    return false;
#endif
}

Grab Grabber::fakeRegion(const QRect &r) const
{
    Grab g;
    const QRect all = desktopRect();
    const QRect inside = r.translated(-all.topLeft()).intersected(m_fake.rect());
    if (inside.isEmpty()) { g.error = QStringLiteral("invalid"); return g; }
    g.image = m_fake.copy(inside);
    return g;
}

Grab Grabber::output(const QString &name, int flags)
{
#ifdef ZIRAH_HAVE_CAPTURE
    if (available()) return fromShot(m_client->client.captureOutput(name, flags));
#endif
    if (fake()) {
        for (QScreen *s : QGuiApplication::screens())
            if (s->name() == name) return fakeRegion(s->geometry());
        if (!QGuiApplication::screens().isEmpty()) return fakeRegion(QGuiApplication::primaryScreen()->geometry());
    }
    Q_UNUSED(flags)
    return {QImage(), 1, QStringLiteral("unavailable")};
}

Grab Grabber::region(const QRect &r, int flags)
{
#ifdef ZIRAH_HAVE_CAPTURE
    if (available()) return fromShot(m_client->client.captureRegion(r, flags));
#endif
    if (fake()) return fakeRegion(r);
    Q_UNUSED(flags)
    return {QImage(), 1, QStringLiteral("unavailable")};
}

Grab Grabber::view(quint32 id, int flags)
{
#ifdef ZIRAH_HAVE_CAPTURE
    if (available()) return fromShot(m_client->client.captureView(id, flags));
#endif
    Q_UNUSED(id)
    Q_UNUSED(flags)
    return {QImage(), 1, QStringLiteral("unavailable")};
}

QString Grabber::explain(const QString &error)
{
    if (error == QLatin1String("locked")) return QCoreApplication::translate("Grabber", "The screen is locked.");
    if (error == QLatin1String("gone")) return QCoreApplication::translate("Grabber", "That window or screen isn’t there any more.");
    if (error == QLatin1String("busy")) return QCoreApplication::translate("Grabber", "The screen was busy. Try again.");
    if (error == QLatin1String("unavailable"))
        return QCoreApplication::translate("Grabber", "Zirah’s screen capture isn’t running (the zirah-capture plugin), so the screen can’t be read.");
    if (error == QLatin1String("memory")) return QCoreApplication::translate("Grabber", "There wasn’t enough memory for the picture.");
    return QCoreApplication::translate("Grabber", "The screen couldn’t be read (%1).").arg(error);
}
