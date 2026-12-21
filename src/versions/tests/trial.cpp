// The watching itself, tried on a folder (as root, in the build VM; never
// installed): zirah-versions-trial HOME STORE UID. Prints what's on every
// file's shelf for each line read from stdin (a path), until stdin ends.
#include "../service/watch.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSocketNotifier>

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

using namespace versions;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 4) return 2;
    const uint uid = QByteArray(argv[3]).toUInt();
    Store store(QString::fromLocal8Bit(argv[2]));
    QString why;
    if (!store.open(&why)) qFatal("%s", qPrintable(why));
    store.setCap(2LL << 30);
    Watch watch(store);
    if (!watch.start([] {}, &why)) qFatal("%s", qPrintable(why));
    watch.watchOnly(uid, QDir::cleanPath(QString::fromLocal8Bit(argv[1])).toLocal8Bit());
    QSocketNotifier in(0, QSocketNotifier::Read);
    QObject::connect(&in, &QSocketNotifier::activated, &app, [&] {
        static QFile f;
        if (!f.isOpen()) (void)f.open(0, QIODevice::ReadOnly | QIODevice::Unbuffered);
        const QByteArray line = f.readLine().trimmed();
        if (line.isEmpty()) return app.quit();
        if (line == "pause") watch.pause();
        else if (line == "resume") watch.resume();
        else if (line == "state") printf("= %d folders, %d held, %d versions, %lld bytes\n", watch.folders(), watch.held(), store.versionsOf(uid), static_cast<long long>(store.used()));
        else if (line.startsWith("keep ")) watch.keepNow(uid, line.mid(5), [](qint64 id) { printf("= kept %lld\n", static_cast<long long>(id)); fflush(stdout); });
        else {
            struct stat st{};
            const bool there = ::lstat(line.constData(), &st) == 0;
            if (there && !store.known(uid, line)) store.adopt(uid, line, inodeOf(line));
            watch.settle(line);
            QByteArray out;
            for (const Kept &k : store.list(uid, line)) {
                if (there && k.time == timeOf(st) && k.size == st.st_size) continue;
                QFile v;
                (void)v.open(store.openVersion(uid, k.id), QIODevice::ReadOnly, QFileDevice::AutoCloseHandle);
                const QByteArray head = v.read(24).simplified();
                out += " [" + (k.size > 64 ? QByteArray::number(k.size) + " bytes" : head) + "]";
            }
            const QByteArray reason = name(watch.why(uid, line, there ? &st : nullptr));
            printf("= %s:%s%s\n", line.mid(line.lastIndexOf('/') + 1).constData(), out.isEmpty() ? " none" : out.constData(), reason.isEmpty() ? "" : (" (" + reason + ")").constData());
        }
        fflush(stdout);
    });
    puts("= ready");
    fflush(stdout);
    return app.exec();
}
