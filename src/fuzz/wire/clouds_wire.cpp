// fuzz-clouds-wire: what any local app can send to zirah-clouds' socket
// (src/clouds/common/cloudswire.h). The bytes go into the real
// clouds::takeFrames, whole and in pieces, behind the service's own guard
// (service.cpp, accept(): a buffer over kMaxFrame + 4 closes); each request
// then goes the way onFrame() starts it (its id and op) and its reply, the
// answer with the request's id, through clouds::frame and back through the
// client's takeFrames. The service's handle() isn't pure (rclone, the
// network, files on disk), so it isn't run; clouds::conflictOf, the one pure
// helper beside the wire, gets every text the request carries (it reads file
// names that come from the cloud, which anyone sharing a folder can choose).
#include "cloudswire.h"
#include "wirefeed.h"

#include <QCoreApplication>
#include <QJsonArray>

namespace
{
bool take(QByteArray &buffer, auto onFrame) { return clouds::takeFrames(buffer, onFrame); }

void texts(const QJsonValue &v, int depth)
{
    if (depth > 64) return;
    if (v.isString()) {
        const QString s = v.toString();
        const auto [original, n] = clouds::conflictOf(s);
        // A conflict copy's name gives back a shorter name and a number from 1 on
        if ((n == 0) != original.isEmpty() || n < 0 || (n > 0 && original.size() >= s.size())) std::abort();
        // …and the last part of a path, as Files names the file
        const int slash = int(s.lastIndexOf(u'/'));
        if (slash >= 0) (void)clouds::conflictOf(s.mid(slash + 1));
    } else if (v.isArray()) {
        for (const QJsonValue &x : v.toArray()) texts(x, depth + 1);
    } else if (v.isObject()) {
        const QJsonObject o = v.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            (void)clouds::conflictOf(it.key());
            texts(it.value(), depth + 1);
        }
    }
}

void onFrame(const QJsonObject &req)
{
    // CloudsService::onFrame
    const QJsonValue id = req.value(QLatin1String("id"));
    const QString op = req.value(QLatin1String("op")).toString();
    texts(req, 0);
    QJsonObject answer{{"error", QStringLiteral("There’s no such drive.")}, {"op", op.left(40)}};
    answer.insert(QStringLiteral("id"), id);
    fuzzwire::replyComesBack(answer, [](const QJsonObject &o) { return clouds::frame(o); },
                             [](QByteArray &b, auto fn) { return take(b, fn); });
}
}   // namespace

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    static QCoreApplication app(*argc, *argv);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const qsizetype guard = clouds::kMaxFrame + 4;
    const auto t = [](QByteArray &b, auto fn) { return take(b, fn); };
    const fuzzwire::Outcome whole = fuzzwire::stream(data, size, false, guard, t);
    const fuzzwire::Outcome pieces = fuzzwire::stream(data, size, true, guard, t);
    fuzzwire::sameEitherWay(whole, pieces);
    for (const QJsonObject &req : pieces.frames) onFrame(req);
    return 0;
}
