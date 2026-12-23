#pragma once
// "An iPhone plugged in" (0.9.7): an iPhone on a cable, told by the kernel
// (a uevent), and its photos and videos made a folder for a while with ifuse
// (the iPhone asks "Trust This Computer?" first; usbmuxd pairs), a FUSE
// folder of the person's own under $XDG_RUNTIME_DIR/zirah-workflows that goes
// again when the run is over. Android phones (MTP or PTP) are seen but not
// read: Zirah ships no MTP reader (the user's choice, 23 Dec 2026: jmtpfs
// needs libmagic, 10.4 MB), so they get a plain answer pointing to Nearby Share.
#include <QHash>
#include <QObject>
#include <QSocketNotifier>
#include <QString>

namespace wf
{
struct Phone
{
    QString kind;     // android | iphone
    QString name;     // "Pixel 8", "iPhone"
    QString serial;
    int bus = 0, dev = 0;
    QString sysPath;
};

class Phones : public QObject
{
    Q_OBJECT
public:
    explicit Phones(QObject *parent = nullptr);
    ~Phones() override;
    bool listening() const { return m_fd >= 0; }

    // Why this phone can't be read by cable ("" for an iPhone)
    static QString unsupported(const Phone &p);
    // Its photos and videos as a folder: "" and the folder, or why not
    // (blocking, up to `waitMs` for an iPhone's Trust)
    static QString mount(const Phone &p, QString *folder, int waitMs);
    static void unmount(const QString &folder);
    // The photos and videos in it (DCIM), at most 5000
    static QStringList media(const QString &folder);
    // What a USB device in /sys is, if it's a phone
    static bool phoneAt(const QString &sysPath, Phone *p);

signals:
    void plugged(const wf::Phone &phone);

private:
    void onEvent();
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
};
}
