// zirah-phone-unit: the phone link's logic without a phone (QEMU has no
// Bluetooth): ANCS bytes, bMessages and vCards, the pairing key, the vault,
// packets. Run: zirah-phone-unit (prints each check; exit 0 when all pass).
#include "ancs.h"
#include "bmessage.h"
#include "identity.h"
#include "packet.h"
#include "vault.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSslCertificate>
#include <QTemporaryDir>

#include <cstdio>

namespace
{
int passed = 0, failed = 0;
void check(bool ok, const char *what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    (ok ? passed : failed)++;
}

QByteArray le16(quint16 v) { return QByteArray().append(char(v)).append(char(v >> 8)); }
QByteArray attr(quint8 id, const QByteArray &v) { return QByteArray(1, char(id)) + le16(quint16(v.size())) + v; }

void packets()
{
    phone::Packet p(QStringLiteral("kdeconnect.ping"), {{"message", "hi"}});
    const QByteArray line = p.serialize();
    check(line.endsWith('\n') && line.count('\n') == 1, "a packet is one line");
    phone::Packet q;
    check(phone::Packet::parse(line, &q) && q.type == p.type && q.body.value("message").toString() == "hi", "a packet reads back");
    check(!phone::Packet::parse("{\"type\": 3}", &q) && !phone::Packet::parse("not json", &q), "a broken packet is refused");
    p.payloadSize = 10;
    p.transfer = {{"port", 1739}};
    check(phone::Packet::parse(p.serialize(), &q) && q.hasPayload() && q.payloadSize == 10, "a payload's size and port read back");
    check(phone::validDeviceId("740bd4b9b4184ee497d6caf1da8151be") && phone::validDeviceId("740bd4b9_b418_4ee4_97d6_caf1da8151be"), "device ids of 32–38 are good");
    check(!phone::validDeviceId("short") && !phone::validDeviceId("740bd4b9b4184ee497d6caf1da8151be/../x"), "other device ids are refused");
    check(phone::cleanName("Sam's (work) phone!") == "Sams work phone" && phone::cleanName(QString(50, u'x')).size() == 32, "names lose \"',;:.!?()[]<> and keep 32");
    check(phone::cleanName(QStringLiteral("Alex’s Zirah")) == QStringLiteral("Alex’s Zirah"), "the typographic apostrophe stays");
}

void pairing()
{
    QByteArray k1, c1, k2, c2;
    check(phone::Identity::make("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", &k1, &c1) && phone::Identity::make("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", &k2, &c2), "keys and certificates are made");
    const QSslCertificate a(c1, QSsl::Pem), b(c2, QSsl::Pem);
    check(a.subjectInfo(QSslCertificate::CommonName).value(0) == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "the certificate's Common Name is the device id");
    check(QSslKey(k1, QSsl::Ec).algorithm() == QSsl::Ec, "the key is EC (P-256)");
    const QString v1 = phone::verificationKey(a, b, 1764849600), v2 = phone::verificationKey(b, a, 1764849600);
    check(v1 == v2, "both screens show the same key");
    check(v1.size() == 8 && v1 == v1.toUpper() && QByteArray::fromHex(v1.toLatin1()).size() == 4, "the key is 8 hex characters, upper case");
    check(phone::verificationKey(a, b, 1764849601) != v1, "another time, another key");
    check(phone::freshPairing(1000, 1000 + 1800) && !phone::freshPairing(1000, 1000 + 1801) && !phone::freshPairing(0, 10), "requests older than 30 minutes are thrown away");
    // The identity kept on disk comes back the same
    QTemporaryDir dir;
    phone::Identity i1, i2;
    check(i1.load(dir.path()) && i2.load(dir.path()) && i1.id() == i2.id() && i1.certificate() == i2.certificate(), "the identity is made once and kept");
    check((QFile(dir.path() + "/private.pem").permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0, "the private key is the owner's only");
}

void ancsBytes()
{
    using namespace phone::ancs;
    SourceEvent e;
    check(parseSource(QByteArray::fromHex("0018040201020304"), &e) && e.event == Added && e.flags == (PositiveAction | NegativeAction) && e.category == Social
              && e.count == 2 && e.uid == 0x04030201,
          "a Notification Source event reads");
    check(!parseSource(QByteArray::fromHex("00180402010203"), &e) && !parseSource(QByteArray::fromHex("0718040201020304"), &e), "short or unknown events are refused");
    check(getNotificationAttributes(0x01020304) == QByteArray::fromHex("00" "04030201" "00" "014000" "024000" "030002" "05" "06" "07"),
          "Get Notification Attributes asks for app, title, subtitle, message (512), date and both actions");
    check(performAction(7, true) == QByteArray::fromHex("020700000000") && performAction(7, false) == QByteArray::fromHex("020700000001"), "actions: positive 0, negative 1");
    check(getAppAttributes("com.example.chat") == QByteArray("\x01" "com.example.chat\0\0", 19), "Get App Attributes: the id, NUL, DisplayName");

    // An answer in pieces of 20 bytes (the smallest LE size), then an app's name
    QByteArray answer = QByteArray(1, 0) + QByteArray::fromHex("2a000000") + attr(0, "com.example.chat") + attr(1, "Sam Lee") + attr(2, "")
                        + attr(3, "Running 10 min late, sorry!") + attr(5, "20261204T183200") + attr(6, "") + attr(7, "Clear");
    Reassembler r;
    for (int i = 0; i < answer.size(); i += 20) r.add(answer.mid(i, 20));
    const QList<Attributes> got = r.takeNotifications();
    check(got.size() == 1 && got.first().uid == 42 && got.first().title == "Sam Lee" && got.first().message == "Running 10 min late, sorry!"
              && got.first().appId == "com.example.chat" && got.first().negative == "Clear",
          "an answer in 20-byte pieces is put back together");
    check(parseDate(got.value(0).date) > 0, "ANCS's date reads");
    r.add(QByteArray("\x01" "com.example.chat\0", 18) + attr(0, "Stellar Chat"));
    const auto apps = r.takeApps();
    check(apps.size() == 1 && apps.first().first == "com.example.chat" && apps.first().second == "Stellar Chat", "an app's display name");
    r.add(QByteArray::fromHex("09ffff"));
    check(r.pending() == 0, "bytes that aren't an answer are dropped");
    // Two answers in one piece, and a title longer than asked for refused
    r.add(answer + answer);
    check(r.takeNotifications().size() == 2, "two answers in one piece");
    QByteArray tooLong = QByteArray(1, 0) + QByteArray::fromHex("01000000") + attr(0, "x") + attr(1, QByteArray(65, 'a'));
    r.add(tooLong);
    check(r.takeNotifications().isEmpty() && r.pending() == 0, "a title longer than asked for is refused");
    // Control characters from the phone are blanked (but line breaks)
    Reassembler r2;
    r2.add(QByteArray(1, 0) + QByteArray::fromHex("05000000") + attr(0, "a") + attr(1, "x\x1b[31my") + attr(2, "") + attr(3, "one\ntwo") + attr(5, "") + attr(6, "") + attr(7, ""));
    const auto n2 = r2.takeNotifications();
    check(n2.size() == 1 && !n2.first().title.contains(QChar(0x1b)) && n2.first().message == "one\ntwo", "control characters are blanked, line breaks kept");
}

void bmessages()
{
    const QByteArray iphone =
        "BEGIN:BMSG\r\nVERSION:1.0\r\nSTATUS:UNREAD\r\nTYPE:SMS_GSM\r\nFOLDER:telecom/msg/inbox\r\n"
        "BEGIN:VCARD\r\nVERSION:2.1\r\nN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:Lee;S=C3=A1m\r\nTEL:+44 7700 900123\r\nEND:VCARD\r\n"
        "BEGIN:BENV\r\nBEGIN:VCARD\r\nVERSION:2.1\r\nN:\r\nTEL:\r\nEND:VCARD\r\n"
        "BEGIN:BBODY\r\nCHARSET:UTF-8\r\nLENGTH:44\r\nBEGIN:MSG\r\nSee you at 6?\r\nI can pick you up\r\nEND:MSG\r\nEND:BBODY\r\nEND:BENV\r\nEND:BMSG\r\n";
    phone::BMessage b;
    check(phone::parseBMessage(iphone, &b), "an iPhone's bMessage reads");
    check(b.from.name == QStringLiteral("Sám Lee") && b.from.numbers.value(0) == "+44 7700 900123", "who sent it (quoted-printable name, N put in order)");
    check(b.body == "See you at 6?\nI can pick you up" && b.folder == "telecom/msg/inbox" && !b.read && b.type == "SMS_GSM", "its words, folder and state");
    check(!phone::parseBMessage("BEGIN:VCARD\r\nEND:VCARD\r\n", &b), "something else isn't a bMessage");

    const QByteArray out = phone::makeBMessage("+447700900123", "Sam Lee", "Yes, 6 is fine\nEND:MSG\nsee you");
    phone::BMessage back;
    check(phone::parseBMessage(out, &back) && back.to.value(0).numbers.value(0) == "+447700900123" && back.to.value(0).name == "Sam Lee",
          "a reply's bMessage names who it's to");
    check(back.body.contains("Yes, 6 is fine") && back.body.contains("see you") && back.folder == "telecom/msg/outbox", "a line \"END:MSG\" in a reply doesn't end it");
    const int lenAt = out.indexOf("LENGTH:"), msgAt = out.indexOf("BEGIN:MSG"), endAt = out.indexOf("END:MSG\r\nEND:BBODY");
    check(out.mid(lenAt + 7, out.indexOf("\r\n", lenAt) - lenAt - 7).toInt() == endAt + 9 - msgAt, "LENGTH counts BEGIN:MSG to END:MSG");

    const QString cards = "BEGIN:VCARD\nVERSION:3.0\nFN:Priya Shah\nTEL;TYPE=CELL:+44 7700 900456\nTEL;TYPE=WORK:+44 20 7946 0321\nEND:VCARD\n"
                          "BEGIN:VCARD\nVERSION:3.0\nN:Kim;Jordan;;;\nitem1.TEL:07700 900789\nEMAIL:jordan@example.com\nEND:VCARD\n"
                          "BEGIN:VCARD\nVERSION:3.0\nFN:Northwind \n Parcels\nEND:VCARD\n";
    const auto people = phone::parseVCards(cards);
    check(people.size() == 3 && people.at(0).numbers.size() == 2 && people.at(1).name == "Jordan Kim" && people.at(1).numbers.value(0) == "07700 900789",
          "vCards: names, several numbers, N, Apple's item1.");
    check(people.at(2).name == "Northwind Parcels", "a folded line is put back together");
    check(phone::numberKey("+44 7700 900123") == phone::numberKey("07700 900123") && phone::numberKey("+44 7700 900123") != phone::numberKey("+44 7700 900124"),
          "numbers match whichever way they're written");
}

void vault()
{
    phone::Vault v;
    QByteArray key = phone::Vault::newKey();
    QByteArray other = key;
    other[0] = char(other[0] ^ 1);
    v.setKey(key);
    check(key.isEmpty() && v.hasKey(), "the key moves into the vault");
    const QByteArray sealed = v.seal("Dinner on Friday still on?");
    check(sealed.startsWith("FXPH1") && !sealed.contains("Dinner"), "what's kept is encrypted");
    QByteArray plain;
    check(v.open(sealed, &plain) && plain == "Dinner on Friday still on?", "and opens again");
    QByteArray bad = sealed;
    bad[bad.size() - 3] = char(bad[bad.size() - 3] ^ 0x40);
    check(!v.open(bad, &plain), "a changed byte is noticed");
    phone::Vault w;
    w.setKey(other);
    check(!w.open(sealed, &plain), "another key opens nothing");
    QTemporaryDir dir;
    const QString f = dir.path() + "/x.fxph";
    check(v.writeFile(f, "{\"threads\":{}}") && v.readFile(f, &plain) && plain == "{\"threads\":{}}", "files are written and read whole");
    check((QFile(f).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0, "files are the owner's only");
    phone::Vault none;
    check(none.seal("x").isEmpty() && !none.writeFile(dir.path() + "/y", "x") && !QFile::exists(dir.path() + "/y"), "without a key nothing is written");
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    packets();
    pairing();
    ancsBytes();
    bmessages();
    vault();
    std::printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
