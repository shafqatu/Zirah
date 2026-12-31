// SPDX-License-Identifier: GPL-3.0-or-later
// Zirah Remote's second step (secondstep.h): RFC 6238's own examples, each
// code once, a phone's clock a little off, and what isn't six numbers
#include "../secondstep.h"

#include <QTest>

class SecondStep : public QObject
{
    Q_OBJECT
    // RFC 6238 Appendix B's SHA-1 secret
    const QByteArray rfc = QByteArrayLiteral("12345678901234567890");

private slots:
    void theRfcsCodes()
    {
        // (its 8-digit codes, cut to the last six)
        QCOMPARE(secondstep::codeAt(rfc, 59), QStringLiteral("287082"));
        QCOMPARE(secondstep::codeAt(rfc, 1111111109), QStringLiteral("081804"));
        QCOMPARE(secondstep::codeAt(rfc, 1111111111), QStringLiteral("050471"));
        QCOMPARE(secondstep::codeAt(rfc, 1234567890), QStringLiteral("005924"));
        QCOMPARE(secondstep::codeAt(rfc, 2000000000), QStringLiteral("279037"));
    }

    void eachCodeOnce()
    {
        QCOMPARE(secondstep::check(rfc, QStringLiteral("287082"), 59, -1), qint64(1));
        // used: never again, nor any before it
        QCOMPARE(secondstep::check(rfc, QStringLiteral("287082"), 59, 1), qint64(-1));
        QCOMPARE(secondstep::check(rfc, QStringLiteral("287082"), 59, 5), qint64(-1));
        // the next one is still good
        QCOMPARE(secondstep::check(rfc, secondstep::codeAt(rfc, 60), 60, 1), qint64(2));
    }

    void aClockALittleOff()
    {
        // one step either way, no more
        QCOMPARE(secondstep::check(rfc, QStringLiteral("287082"), 89, -1), qint64(1));
        QCOMPARE(secondstep::check(rfc, secondstep::codeAt(rfc, 89), 59, -1), qint64(2));
        QCOMPARE(secondstep::check(rfc, QStringLiteral("287082"), 119, -1), qint64(-1));
        QCOMPARE(secondstep::check(rfc, secondstep::codeAt(rfc, 150), 59, -1), qint64(-1));
    }

    void onlySixNumbers()
    {
        QCOMPARE(secondstep::check(rfc, QStringLiteral("287 082"), 59, -1), qint64(1));
        QCOMPARE(secondstep::check(rfc, QStringLiteral(" 287082 "), 59, -1), qint64(1));
        for (const QString &bad : {QStringLiteral(""), QStringLiteral("28708"), QStringLiteral("2870820"), QStringLiteral("28708a"),
                                   QStringLiteral("287-082"), QStringLiteral("２８７０８２"), QStringLiteral("94287082")})
            QCOMPARE(secondstep::check(rfc, bad, 59, -1), qint64(-1));
        // a secret that isn't 20 bytes, or a time before the first step
        QCOMPARE(secondstep::check(rfc.left(19), QStringLiteral("287082"), 59, -1), qint64(-1));
        QCOMPARE(secondstep::check(rfc, secondstep::codeAt(rfc, 10), 10, -1), qint64(-1));
    }

    void whatThePhoneReads()
    {
        QCOMPARE(secondstep::typed(rfc), QStringLiteral("GEZD GNBV GY3T QOJQ GEZD GNBV GY3T QOJQ"));
        const QString link = secondstep::link(rfc, QStringLiteral("alex"), QStringLiteral("zirah-office"));
        QVERIFY2(link.startsWith(QLatin1String("otpauth://totp/Zirah:alex@zirah-office?")), qPrintable(link));
        QVERIFY(link.contains(QLatin1String("secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ")));
        QVERIFY(link.contains(QLatin1String("issuer=Zirah")));
        // (six digits and 30 s are what every app assumes: not written)
        QVERIFY(!link.contains(QLatin1String("digits=")) && !link.contains(QLatin1String("period=")));
    }

    void newSecrets()
    {
        const QByteArray a = secondstep::makeKey(), b = secondstep::makeKey();
        QCOMPARE(a.size(), secondstep::kKeyBytes);
        QCOMPARE(b.size(), secondstep::kKeyBytes);
        QVERIFY(a != b);
    }
};

QTEST_GUILESS_MAIN(SecondStep)
#include "tst_secondstep.moc"
