// The part of language.cpp for programs with windows: the letters Arabic
// script is drawn in, and windows turned round.
#include "language.h"
#include "turner.h"

#include <QFontDatabase>
#include <QGuiApplication>

namespace zirah::language
{
static void letters()
{
    // Nastaliq for someone who reads Urdu first, unless they chose Naskh
    QString kind = qEnvironmentVariable("ZIRAH_LETTERS");
    if (kind != u"nastaliq" && kind != u"naskh") {
        kind = QStringLiteral("naskh");
        QString wanted = qEnvironmentVariable("LANGUAGE");
        if (wanted.isEmpty()) wanted = qEnvironmentVariable("LC_ALL", qEnvironmentVariable("LANG"));
        const QStringList languages = wanted.split(u':');
        for (const QString &l : languages) {
            const QString code = l.section(u'_', 0, 0).section(u'.', 0, 0);
            if (code == u"ur") { kind = QStringLiteral("nastaliq"); break; }
            if (code == u"ps" || code == u"ar" || code == u"fa" || code == u"sd") break;
        }
    }
    const QString nastaliq = QStringLiteral("Zirah Nastaliq"), naskh = QStringLiteral("Zirah Naskh");
    QFontDatabase::setApplicationFallbackFontFamilies(QChar::Script_Arabic, kind == u"nastaliq" ? QStringList{nastaliq, naskh} : QStringList{naskh, nastaliq});
}

void startWindows()
{
    if (!qobject_cast<QGuiApplication *>(QCoreApplication::instance())) return;
    letters();
    if (!rightToLeft()) return;
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    (new Turner(QCoreApplication::instance()))->start();
}
}

static void zirahLanguage()
{
    zirah::language::start();
    zirah::language::startWindows();
}
Q_COREAPP_STARTUP_FUNCTION(zirahLanguage)

