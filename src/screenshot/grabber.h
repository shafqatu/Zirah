#pragma once
// Reading the screen: ZirahCapture::Client (src/capture) when the build has
// it. One Grabber per thread, like the Client.
//
// For trying the overlays without the compositor plugin (offscreen, or a
// build that isn't on the plugin's allowlist), ZIRAH_SCREENSHOT_FAKE=<picture>
// stands in for every screen. Real captures never fall back to it.
#include <QImage>
#include <QRect>
#include <QString>
#include <memory>

struct Grab {
    QImage image;          // devicePixelRatio = scale
    qreal scale = 1;
    QString error;         // "" when it worked; else the client's word ("locked", "gone"…)
    bool ok() const { return error.isEmpty() && !image.isNull(); }
};

class Grabber
{
  public:
    enum Flag { Cursor = 1, Shadow = 2, Stream = 4 };
    Grabber();
    ~Grabber();
    bool available() const;
    bool fake() const { return !m_fake.isNull(); }
    Grab output(const QString &name, int flags = 0);
    Grab region(const QRect &globalLogical, int flags = 0);
    Grab view(quint32 id, int flags = 0);
    /** What a failed grab's error means, in words. */
    static QString explain(const QString &error);

  private:
    Grab fakeRegion(const QRect &globalLogical) const;
    struct Client;
    std::unique_ptr<Client> m_client;
    QImage m_fake;
};
