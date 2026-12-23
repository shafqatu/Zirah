#pragma once
// "A phone plugged in" (0.9.7): an Android phone (MTP or PTP) or an iPhone
// on a cable, told by the kernel (a uevent), and its photos and videos made
// a folder for a while: jmtpfs for Android, ifuse for an iPhone (which asks
// "Trust This Computer?" on the phone first; usbmuxd pairs). Both are FUSE
// folders of the person's own, under $XDG_RUNTIME_DIR/zirah-workflows, and
// go again when the run is over.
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
