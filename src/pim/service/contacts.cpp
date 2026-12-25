// zirah-pim: address books and cards (the full socket's contacts questions,
// Mail's address completion, Nearby Share's names)
#include "service.h"

#include "accountsfile.h"
#include "vcard.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QSslCertificate>
#include <QStandardPaths>

namespace
{
// Card colours: the same person always gets the same one
const char *const kTints[] = {"#2563EB", "#DB2777", "#16A34A", "#D97706", "#7C3AED", "#0891B2", "#DC2626", "#4F46E5", "#0D9488", "#C2410C"};
QString tintFor(const QString &uid)
{
    uint h = qHash(uid);
    return QString::fromLatin1(kTints[h % (sizeof kTints / sizeof *kTints)]);
}

// When each such address's certificate runs out (Contacts' "Encrypted mail" card)
QHash<QString, qint64> &certificateUntil()
{
    static QHash<QString, qint64> until;
    return until;
}

// Addresses with a certificate kept (Certificates › People): Mail can encrypt to them
QSet<QString> encryptable()
{
    static QSet<QString> cache;
    static qint64 when = 0;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (now - when < 60) return cache;
    when = now;
    cache.clear();
    certificateUntil().clear();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/certificates/people";
    const QStringList files = QDir(dir).entryList({"*.pem"}, QDir::Files);
    for (const QString &f : files.mid(0, 2000)) {
        QFile file(dir + '/' + f);
        if (!file.open(QIODevice::ReadOnly)) continue;
        for (const QSslCertificate &c : QSslCertificate::fromData(file.read(256 * 1024), QSsl::Pem)) {
            if (c.expiryDate() < QDateTime::currentDateTime()) continue;
            QStringList emails = c.subjectAlternativeNames().values(QSsl::EmailEntry);
            emails += c.subjectInfo(QSslCertificate::EmailAddress);
            for (const QString &e : emails) {
                cache.insert(e.toLower());
                certificateUntil()[e.toLower()] = qMax(certificateUntil().value(e.toLower()), c.expiryDate().toSecsSinceEpoch());
            }
        }
    }
    return cache;
}

QDate nextBirthday(const QString &bd, int *turns)
{
    int month = 0, day = 0, year = 0;
    if (bd.startsWith("--")) { month = bd.mid(2, 2).toInt(); day = bd.mid(5, 2).toInt(); }
    else { year = bd.left(4).toInt(); month = bd.mid(5, 2).toInt(); day = bd.mid(8, 2).toInt(); }
    if (month < 1 || month > 12 || day < 1) return {};
    const QDate today = QDate::currentDate();
    QDate d(today.year(), month, day);
    if (!d.isValid()) d = QDate(today.year(), month, 28);
    if (d < today) {
        d = QDate(today.year() + 1, month, day);
        if (!d.isValid()) d = QDate(today.year() + 1, month, 28);
    }
    if (turns) *turns = year > 1800 ? d.year() - year : 0;
    return d;
}
}

QJsonArray PimService::addressBooksInfo() const
{
    QJsonArray out;
    QList<pim::Collection> list = m_store.collections("contacts");
    std::stable_sort(list.begin(), list.end(), [](const pim::Collection &a, const pim::Collection &b) {
        if (a.sort != b.sort) return a.sort < b.sort;
        return a.name.localeAwareCompare(b.name) < 0;
    });
    for (const pim::Collection &c : list) {
        const QJsonObject a = account(c.account);
        const bool local = c.source == "local";
        out << QJsonObject{{"id", c.id}, {"account", c.account}, {"name", c.name}, {"color", c.color},
                           {"group", local ? QStringLiteral("local") : c.account},
                           {"groupWords", local ? tr("On this computer")
                                                : a.value("email").toString() + QStringLiteral(" · ") + pim::accountLabel(a)},
                           {"accountKind", local ? QStringLiteral("local") : a.value("kind").toString()},
                           {"readOnly", c.readOnly}, {"count", m_store.countCards(c.id)}, {"source", c.source}};
    }
    return out;
}

QJsonObject PimService::cardSummary(const pim::CardRow &r) const
{
    auto c = m_store.collection(r.collection);
    const QString first = r.emails.section('\n', 0, 0);
    const QStringList words = r.name.split(' ', Qt::SkipEmptyParts);
    QString initials = words.isEmpty() ? QStringLiteral("?") : (words.first().left(1) + (words.size() > 1 ? words.last().left(1) : QString())).toUpper();
    const QString letter = r.sortKey.isEmpty() ? QStringLiteral("#") : r.sortKey.left(1).toUpper();
    QJsonObject o{{"uid", r.uid}, {"name", r.name.isEmpty() ? (first.isEmpty() ? tr("(no name)") : first) : r.name},
                  {"org", r.org}, {"email", first}, {"phone", r.phones.section('\n', 0, 0)}, {"book", r.collection},
                  {"bookName", c ? c->name : QString()}, {"bookColor", c ? c->color : QString()}, {"favourite", r.favourite},
                  {"hasPhoto", r.hasPhoto}, {"initials", initials}, {"tint", tintFor(r.uid)}, {"birthday", r.birthday},
                  {"letter", letter.at(0).isLetter() ? letter : QStringLiteral("#")}, {"sortKey", r.sortKey}};
    const QStringList linked = m_store.linkedTo(r.uid);
    if (!linked.isEmpty()) o["linked"] = int(linked.size());
    bool enc = false;
    const QSet<QString> certs = encryptable();
    for (const QString &e : r.emails.split('\n', Qt::SkipEmptyParts))
        if (certs.contains(e)) enc = true;
    o["encrypted"] = enc;
    if (!r.birthday.isEmpty()) {
        int turns = 0;
        const QDate d = nextBirthday(r.birthday, &turns);
        if (d.isValid()) {
            o["nextBirthday"] = d.toString(Qt::ISODate);
            o["birthdayIn"] = int(QDate::currentDate().daysTo(d));
            if (turns) o["turns"] = turns;
        }
    }
    return o;
}

QJsonObject PimService::peopleList(const QJsonObject &req) const
{
    const QString book = req.value("book").toString("all");
    const QString text = req.value("text").toString().trimmed().toLower();
    QStringList books;
    QHash<QString, bool> enabled;
    for (const pim::Collection &c : m_store.collections("contacts")) enabled.insert(c.id, c.enabled);
    const QList<pim::CardRow> all = m_store.cards({});
    // Linked cards show once: the first of a linked set (by sort) stands for the others
    QSet<QString> hidden;
    QJsonObject counts{{"all", 0}, {"favourites", 0}, {"birthdays", 0}, {"encrypted", 0}, {"noemail", 0}};
    QJsonObject perBook;
    QList<QJsonObject> rows;
    const QDate today = QDate::currentDate();
    for (const pim::CardRow &r : all) {
        if (r.dirty == 2) continue;
        perBook[r.collection] = perBook.value(r.collection).toInt() + 1;
        if (hidden.contains(r.uid)) continue;
        const QStringList linked = m_store.linkedTo(r.uid);
        for (const QString &l : linked) hidden.insert(l);
        const QJsonObject s = cardSummary(r);
        counts["all"] = counts.value("all").toInt() + 1;
        const bool fav = r.favourite;
        const bool thisMonth = !r.birthday.isEmpty() && s.contains("nextBirthday")
                               && QDate::fromString(s.value("nextBirthday").toString(), Qt::ISODate).month() == today.month()
                               && s.value("birthdayIn").toInt() <= 31;
        const bool enc = s.value("encrypted").toBool();
        const bool noEmail = r.emails.isEmpty();
        if (fav) counts["favourites"] = counts.value("favourites").toInt() + 1;
        if (thisMonth) counts["birthdays"] = counts.value("birthdays").toInt() + 1;
        if (enc) counts["encrypted"] = counts.value("encrypted").toInt() + 1;
        if (noEmail) counts["noemail"] = counts.value("noemail").toInt() + 1;
        bool show = book == "all" || (book == "favourites" && fav) || (book == "birthdays" && thisMonth) || (book == "encrypted" && enc)
                    || (book == "noemail" && noEmail) || book == r.collection;
        if (!show && book != "all") {
            // A linked card shown for a book its partner is in
            for (const QString &l : linked)
                if (auto other = m_store.card(l); other && other->collection == book) show = true;
        }
        if (!show) continue;
        if (!text.isEmpty() && !r.name.toLower().contains(text) && !r.emails.contains(text) && !r.org.toLower().contains(text)
            && !QString(r.phones).remove(' ').contains(QString(text).remove(' ')))
            continue;
        rows << s;
    }
    std::stable_sort(rows.begin(), rows.end(), [&book](const QJsonObject &a, const QJsonObject &b) {
        if (book == "birthdays") return a.value("birthdayIn").toInt() < b.value("birthdayIn").toInt();
        return a.value("sortKey").toString().localeAwareCompare(b.value("sortKey").toString()) < 0;
    });
    QJsonArray people;
    for (const auto &r : rows) people << r;
    counts["books"] = perBook;
    return {{"people", people}, {"counts", counts}};
}

QJsonObject PimService::cardDetails(const QString &uid) const
{
    auto r = m_store.card(uid);
    if (!r || r->dirty == 2) return {};
    QJsonObject d = pim::vcard::read(r->vcf);
    const QJsonObject s = cardSummary(*r);
    for (const char *k : {"book", "bookName", "bookColor", "favourite", "hasPhoto", "initials", "tint", "nextBirthday", "birthdayIn",
                          "turns", "encrypted"})
        if (s.contains(k)) d[k] = s.value(k);
    auto c = m_store.collection(r->collection);
    d["readOnly"] = c && c->readOnly;
    d["accountKind"] = c ? account(c->account).value("kind").toString(c->source) : QString();
    d["version"] = d.value("version").toString("3.0");
    QJsonArray linked;
    for (const QString &l : m_store.linkedTo(uid))
        if (auto o = m_store.card(l)) {
            auto oc = m_store.collection(o->collection);
            linked << QJsonObject{{"uid", o->uid}, {"book", o->collection}, {"bookName", oc ? oc->name : QString()}};
        }
    d["linked"] = linked;
    // What's coming up with this person (events they're invited to), and the last time Mail wrote to them
    QStringList emails;
    for (const QJsonValue &v : d.value("emails").toArray()) emails << v.toObject().value("value").toString().toLower();
    if (!emails.isEmpty()) {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QJsonArray coming;
        QList<QJsonObject> found;
        for (const pim::EventRow &e : m_store.eventsBetween(now, now + 60 * 86400, {})) {
            bool with = false;
            for (const QString &m : emails)
                if (e.ics.toLower().contains(("mailto:" + m).toUtf8())) with = true;
            if (!with) continue;
            auto ec = m_store.collection(e.collection);
            if (!ec) continue;
            for (const auto &o : pim::ical::expand(e.ics, now, now + 60 * 86400)) {
                found << occurrenceJson(o, *ec);
                break;
            }
        }
        std::sort(found.begin(), found.end(), [](const QJsonObject &a, const QJsonObject &b) { return a.value("start").toDouble() < b.value("start").toDouble(); });
        for (const auto &o : found.mid(0, 3)) coming << o;
        d["coming"] = coming;
        for (const QJsonObject &w : m_store.written(emails.first(), 1))
            if (w.value("email").toString() == emails.first()) d["lastWritten"] = w.value("last");
        // The certificate Mail would encrypt with
        encryptable();
        for (const QString &m : emails)
            if (const qint64 until = certificateUntil().value(m)) {
                d["certificateUntil"] = double(until);
                d["certificateEmail"] = m;
                break;
            }
    }
    // Nearby Share's devices linked to this person
    QJsonArray devices;
    for (const QJsonObject &dev : m_store.devicesOf(uid)) devices << dev;
    for (const QString &l : m_store.linkedTo(uid))
        for (const QJsonObject &dev : m_store.devicesOf(l)) devices << dev;
    d["devices"] = devices;
    return d;
}

QByteArray PimService::safePhoto(const QByteArray &bytes) const
{
    // Read here and written again (a picture can't carry anything else along); 512 pixels at most
    if (bytes.isEmpty() || bytes.size() > 12 * 1024 * 1024) return {};
    QBuffer in;
    in.setData(bytes);
    in.open(QIODevice::ReadOnly);
    QImageReader reader(&in);
    reader.setAllocationLimit(128);
    const QSize size = reader.size();
    if (size.isValid() && (size.width() > 8000 || size.height() > 8000)) return {};
    QImage img = reader.read();
    if (img.isNull()) return {};
    if (img.width() > 512 || img.height() > 512) img = img.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray out;
    QBuffer b(&out);
    b.open(QIODevice::WriteOnly);
    img.convertToFormat(QImage::Format_RGB32).save(&b, "JPEG", 86);
    return out;
}

void PimService::saveCard(const QJsonObject &req, Reply reply)
{
    const QString uid = req.value("uid").toString();
    QString book = req.value("book").toString();
    QJsonObject fields = req.value("fields").toObject();
    const bool setPhoto = req.contains("photo");
    QByteArray photo;
    if (setPhoto && !req.value("photo").toString().isEmpty()) {
        photo = safePhoto(QByteArray::fromBase64(req.value("photo").toString().toLatin1()));
        if (photo.isEmpty()) { reply({{"error", tr("That picture couldn’t be read.")}}); return; }
    }
    std::optional<pim::CardRow> old;
    if (!uid.isEmpty()) {
        old = m_store.card(uid);
        if (!old) { reply({{"error", tr("This card isn’t there any more.")}}); return; }
        if (book.isEmpty()) book = old->collection;
    }
    if (book.isEmpty()) book = "local:contacts";
    auto c = m_store.collection(book);
    if (!c || c->kind != "contacts" || c->readOnly) { reply({{"error", tr("Choose an address book you can change.")}}); return; }
    pim::CardRow row;
    if (old && old->collection == c->id) {
        row = *old;
        row.vcf = pim::vcard::edit(old->vcf, fields, photo, setPhoto);
        if (!setPhoto) photo = m_store.photo(uid);
    } else {
        // New, or moved to another address book: written whole (Google wants 3.0)
        QString newUid;
        if (old) {
            fields = pim::vcard::read(old->vcf);
            // (one copy of the fields: begin() and end() of two temporaries crashed here)
            const QJsonObject changes = req.value("fields").toObject();
            for (auto it = changes.begin(); it != changes.end(); ++it) fields[it.key()] = it.value();
            if (!setPhoto) photo = m_store.photo(uid);
        }
        fields.remove("uid");
        row.vcf = pim::vcard::make(fields, photo, c->source == "local" ? QStringLiteral("4.0") : QStringLiteral("3.0"), &newUid);
        row.uid = newUid;
        row.collection = c->id;
    }
    if (row.vcf.isEmpty()) { reply({{"error", tr("The card couldn’t be written.")}}); return; }
    row.dirty = c->source == "local" ? 0 : 1;
    if (!setPhoto && photo.isEmpty()) photo = pim::vcard::photoOf(row.vcf);
    m_store.putCard(row, photo);
    if (old && old->collection != c->id) {
        // Moved: the old one goes (from its server too)
        auto oc = m_store.collection(old->collection);
        if (oc && oc->source != "local" && !old->href.isEmpty()) {
            old->dirty = 2;
            m_store.putCard(*old, {});
        } else m_store.removeCard(old->collection, old->uid);
        if (old->favourite) m_store.setFavourite(row.uid, true);
    }
    changed("contacts");
    if (c->source == "dav" || c->source == "graph") syncAccount(c->account, false);
    reply({{"ok", true}, {"uid", row.uid}, {"book", c->id}});
}

void PimService::deleteCard(const QJsonObject &req, Reply reply)
{
    auto r = m_store.card(req.value("uid").toString());
    if (!r) { reply({{"ok", true}}); return; }
    auto c = m_store.collection(r->collection);
    if (c && c->readOnly) { reply({{"error", tr("“%1” can’t be changed here.").arg(c->name)}}); return; }
    if (c && c->source != "local" && !r->href.isEmpty()) {
        r->dirty = 2;
        m_store.putCard(*r, {});
        syncAccount(c->account, false);
    } else m_store.removeCard(r->collection, r->uid);
    m_store.unlink(r->uid);
    changed("contacts");
    reply({{"ok", true}});
}

QJsonObject PimService::cardsImportPreview(const QByteArray &data, const QString &format) const
{
    if (data.size() > 32 * 1024 * 1024) return {{"error", tr("The file is too big (32 MB at most).")}};
    QList<QJsonObject> cards;
    QList<QByteArray> photos;
    QString version;
    bool pictures = false;
    if (format == "csv") {
        QString error;
        cards = pim::vcard::fromCsv(data, &error);
        if (cards.isEmpty()) return {{"error", error.isEmpty() ? tr("No people found in this file.") : error}};
        version = "CSV";
    } else {
        for (const QByteArray &one : pim::vcard::split(data)) {
            QJsonObject o = pim::vcard::read(one);
            if (o.isEmpty()) continue;
            if (version.isEmpty()) version = "vCard " + o.value("version").toString("3.0");
            const bool hasPic = !pim::vcard::photoOf(one).isEmpty();
            pictures = pictures || hasPic;
            o["hasPhoto"] = hasPic;
            cards << o;
        }
        if (cards.isEmpty()) return {{"error", tr("This file has no contacts (.vcf).")}};
    }
    // What's new, what fills in something already here, what's here already, what has no name
    QHash<QString, pim::CardRow> byKey;
    for (const pim::CardRow &r : m_store.cards({})) {
        if (r.dirty == 2) continue;
        const QJsonObject o = pim::vcard::read(r.vcf);
        for (const QString &k : pim::vcard::matchKeys(o)) byKey.insert(k, r);
        byKey.insert("n:" + r.name.toLower(), r);
    }
    QJsonArray items;
    int fresh = 0, fill = 0, same = 0, noName = 0, withPics = 0;
    for (const QJsonObject &o : cards) {
        const QString name = o.value("name").toString().trimmed();
        QString state = "new", detail;
        const QString email = o.value("emails").toArray().isEmpty() ? QString() : o.value("emails").toArray().first().toObject().value("value").toString();
        const QString phone = o.value("phones").toArray().isEmpty() ? QString() : o.value("phones").toArray().first().toObject().value("value").toString();
        detail = !email.isEmpty() ? email : phone;
        if (o.value("hasPhoto").toBool()) { detail += detail.isEmpty() ? tr("picture") : tr(" · picture"); ++withPics; }
        // No name (nor company): left out, as the design says; a bare number isn't a person yet
        if (name.isEmpty() && o.value("org").toString().trimmed().isEmpty()) state = "noname";
        else {
            std::optional<pim::CardRow> match;
            for (const QString &k : pim::vcard::matchKeys(o))
                if (byKey.contains(k)) { match = byKey.value(k); break; }
            if (!match && !name.isEmpty() && byKey.contains("n:" + name.toLower())) match = byKey.value("n:" + name.toLower());
            if (match) {
                const QJsonObject have = pim::vcard::read(match->vcf);
                int missing = 0;
                QStringList haveKeys = pim::vcard::matchKeys(have);
                for (const QString &k : pim::vcard::matchKeys(o)) if (!haveKeys.contains(k)) ++missing;
                if (have.value("birthday").toString().isEmpty() && !o.value("birthday").toString().isEmpty()) ++missing;
                if (!match->hasPhoto && o.value("hasPhoto").toBool()) ++missing;
                state = missing ? "fill" : "same";
                if (missing) detail = missing == 1 ? tr("fills in 1 field") : tr("fills in %1 fields").arg(missing);
                else detail = tr("same as yours");
            }
        }
        if (state == "new") ++fresh;
        else if (state == "fill") ++fill;
        else if (state == "same") ++same;
        else ++noName;
        if (items.size() < 400)
            items << QJsonObject{{"name", name.isEmpty() ? tr("(no name)") : name}, {"detail", detail}, {"state", state},
                                 {"initials", pim::vcard::initials(o)}};
    }
    return {{"count", int(cards.size())}, {"fresh", fresh}, {"fill", fill}, {"same", same}, {"noname", noName},
            {"pictures", withPics}, {"version", version}, {"items", items}};
}

QJsonObject PimService::cardsImport(const QByteArray &data, const QString &format, const QString &book)
{
    auto c = m_store.collection(book.isEmpty() ? QStringLiteral("local:contacts") : book);
    if (!c || c->kind != "contacts" || c->readOnly) return {{"error", tr("Choose an address book you can add to.")}};
    struct In { QJsonObject fields; QByteArray photo; };
    QList<In> list;
    if (format == "csv") {
        QString error;
        for (const QJsonObject &o : pim::vcard::fromCsv(data, &error)) list << In{o, {}};
    } else {
        for (const QByteArray &one : pim::vcard::split(data)) {
            const QJsonObject o = pim::vcard::read(one);
            if (!o.isEmpty()) list << In{o, safePhoto(pim::vcard::photoOf(one))};
        }
    }
    QHash<QString, pim::CardRow> byKey;
    for (const pim::CardRow &r : m_store.cards({})) {
        if (r.dirty == 2) continue;
        for (const QString &k : pim::vcard::matchKeys(pim::vcard::read(r.vcf))) byKey.insert(k, r);
        byKey.insert("n:" + r.name.toLower(), r);
    }
    int added = 0, filled = 0;
    m_store.begin();
    for (In &in : list) {
        QJsonObject f = in.fields;
        const QString name = f.value("name").toString().trimmed();
        if (name.isEmpty() && f.value("org").toString().trimmed().isEmpty()) continue;   // no name: left out (the preview says so)
        std::optional<pim::CardRow> match;
        for (const QString &k : pim::vcard::matchKeys(f))
            if (byKey.contains(k)) { match = byKey.value(k); break; }
        if (!match && !name.isEmpty() && byKey.contains("n:" + name.toLower())) match = byKey.value("n:" + name.toLower());
        if (match) {
            // Only what's missing is added; nothing is overwritten
            auto row = m_store.card(match->collection, match->uid);
            if (!row) continue;
            auto mc = m_store.collection(row->collection);
            if (!mc || mc->readOnly) continue;
            const QJsonObject have = pim::vcard::read(row->vcf);
            QJsonObject change;
            const QStringList haveKeys = pim::vcard::matchKeys(have);
            for (const char *list : {"emails", "phones"}) {
                QJsonArray merged = have.value(list).toArray();
                bool more = false;
                for (const QJsonValue &v : f.value(list).toArray()) {
                    const QJsonObject one{{list, QJsonArray{v}}};
                    const QStringList k = pim::vcard::matchKeys(one);
                    if (!k.isEmpty() && !haveKeys.contains(k.first())) { merged << v; more = true; }
                }
                if (more) change[list] = merged;
            }
            if (have.value("birthday").toString().isEmpty() && !f.value("birthday").toString().isEmpty()) change["birthday"] = f.value("birthday");
            if (have.value("org").toString().isEmpty() && !f.value("org").toString().isEmpty()) change["org"] = f.value("org");
            const bool addPhoto = !row->hasPhoto && !in.photo.isEmpty();
            if (change.isEmpty() && !addPhoto) continue;
            row->vcf = pim::vcard::edit(row->vcf, change, in.photo, addPhoto);
            if (mc->source != "local") row->dirty = 1;
            m_store.putCard(*row, addPhoto ? in.photo : m_store.photo(row->uid));
            ++filled;
            continue;
        }
        f.remove("uid");
        QString uid;
        pim::CardRow row;
        row.collection = c->id;
        row.vcf = pim::vcard::make(f, in.photo, c->source == "local" ? QStringLiteral("4.0") : QStringLiteral("3.0"), &uid);
        row.uid = uid;
        row.dirty = c->source == "local" ? 0 : 1;
        m_store.putCard(row, in.photo);
        for (const QString &k : pim::vcard::matchKeys(f)) byKey.insert(k, row);
        ++added;
    }
    m_store.commit();
    changed("contacts");
    if (c->source == "dav" || c->source == "graph") syncAccount(c->account, false);
    return {{"ok", true}, {"added", added}, {"filled", filled}, {"book", c->id}, {"bookName", c->name}};
}

QJsonObject PimService::cardsExport(const QJsonObject &req) const
{
    QStringList uids;
    for (const QJsonValue &v : req.value("uids").toArray()) uids << v.toString();
    const QString book = req.value("book").toString();
    const QString version = req.value("version").toString("4.0");
    const bool photos = req.value("photos").toBool(true);
    const bool csv = req.value("format").toString() == "csv";
    QByteArray out;
    QList<QJsonObject> rows;
    int count = 0;
    for (const pim::CardRow &r : m_store.cards(book.isEmpty() || book == "all" ? QStringList() : QStringList{book})) {
        if (r.dirty == 2) continue;
        if (!uids.isEmpty() && !uids.contains(r.uid)) continue;
        ++count;
        if (csv) rows << pim::vcard::read(r.vcf);
        else {
            QByteArray one = pim::vcard::convert(r.vcf, version, photos);
            if (photos && !r.hasPhoto) one = pim::vcard::convert(r.vcf, version, false);
            if (photos && r.hasPhoto && pim::vcard::photoOf(r.vcf).isEmpty()) {
                // The picture came from the store (a Graph contact's): put it in
                const QJsonObject f = pim::vcard::read(r.vcf);
                QString uid;
                QJsonObject g = f;
                one = pim::vcard::make(g, m_store.photo(r.uid), version, &uid);
            }
            out += one;
            if (!out.endsWith("\r\n")) out += "\r\n";
        }
    }
    if (csv) out = pim::vcard::toCsv(rows);
    return {{"text", QString::fromUtf8(out)}, {"count", count}};
}

QJsonArray PimService::duplicates() const
{
    // The same address or phone number on two cards in different address books
    QJsonArray out;
    QHash<QString, pim::CardRow> seen;
    QSet<QString> pairs;
    for (const pim::CardRow &r : m_store.cards({})) {
        if (r.dirty == 2) continue;
        const QStringList linked = m_store.linkedTo(r.uid);
        for (const QString &k : pim::vcard::matchKeys(pim::vcard::read(r.vcf))) {
            if (!seen.contains(k)) { seen.insert(k, r); continue; }
            const pim::CardRow &o = seen[k];
            if (o.uid == r.uid || linked.contains(o.uid) || m_store.markedNotSame(o.uid, r.uid)) continue;
            const QString pair = o.uid < r.uid ? o.uid + '|' + r.uid : r.uid + '|' + o.uid;
            if (pairs.contains(pair)) continue;
            pairs.insert(pair);
            out << QJsonObject{{"a", cardSummary(o)}, {"b", cardSummary(r)},
                               {"why", k.startsWith("e:") ? tr("Both have %1.").arg(k.mid(2)) : tr("Both have the same phone number.")},
                               {"sameBook", o.collection == r.collection}};
            if (out.size() >= 100) return out;
        }
    }
    return out;
}

QJsonObject PimService::mergeCards(const QJsonObject &req)
{
    const QString a = req.value("a").toString(), b = req.value("b").toString();
    auto ra = m_store.card(a), rb = m_store.card(b);
    if (!ra || !rb) return {{"error", tr("One of the cards isn’t there any more.")}};
    if (req.value("how").toString() == "link") {
        m_store.link(a, b);
        changed("contacts");
        return {{"ok", true}};
    }
    // Merge into `into` (a by default): everything of the other added, then the other goes
    const bool intoB = req.value("into").toString() == b;
    pim::CardRow keep = intoB ? *rb : *ra, drop = intoB ? *ra : *rb;
    auto kc = m_store.collection(keep.collection);
    if (!kc || kc->readOnly) return {{"error", tr("That address book can’t be changed here.")}};
    const QJsonObject have = pim::vcard::read(keep.vcf), other = pim::vcard::read(drop.vcf);
    QJsonObject change;
    const QStringList haveKeys = pim::vcard::matchKeys(have);
    for (const char *list : {"emails", "phones", "addresses", "urls"}) {
        QJsonArray merged = have.value(list).toArray();
        bool more = false;
        for (const QJsonValue &v : other.value(list).toArray()) {
            bool dup = false;
            for (const QJsonValue &h : merged)
                if (h.toObject().value("value").toString().trimmed().compare(v.toObject().value("value").toString().trimmed(), Qt::CaseInsensitive) == 0) dup = true;
            if (!dup) { merged << v; more = true; }
        }
        if (more) change[list] = merged;
    }
    for (const char *one : {"birthday", "org", "title", "note", "nickname"})
        if (have.value(one).toString().isEmpty() && !other.value(one).toString().isEmpty()) change[one] = other.value(one);
    const QByteArray otherPhoto = m_store.photo(drop.uid);
    const bool addPhoto = !keep.hasPhoto && !otherPhoto.isEmpty();
    if (!change.isEmpty() || addPhoto) {
        keep.vcf = pim::vcard::edit(keep.vcf, change, otherPhoto, addPhoto);
        if (kc->source != "local") keep.dirty = 1;
        m_store.putCard(keep, addPhoto ? otherPhoto : m_store.photo(keep.uid));
    }
    QJsonObject del{{"uid", drop.uid}};
    deleteCard(del, [](const QJsonObject &) {});
    if (kc->source == "dav" || kc->source == "graph") syncAccount(kc->account, false);
    changed("contacts");
    return {{"ok", true}, {"uid", keep.uid}};
}

QJsonArray PimService::complete(const QString &typed, int limit) const
{
    // Who matches what was typed: Contacts first, then people Mail wrote to (8 at most for Mail)
    QJsonArray out;
    const QString t = typed.trimmed().toLower();
    if (t.size() < 1) return out;
    QSet<QString> emails;
    const QSet<QString> certs = encryptable();
    struct Hit { int rank; QJsonObject o; };
    QList<Hit> hits;
    for (const pim::CardRow &r : m_store.cards({})) {
        if (r.dirty == 2 || r.emails.isEmpty()) continue;
        const QString name = r.name.toLower();
        int nameRank = -1;
        if (name.startsWith(t)) nameRank = 0;
        else {
            for (const QString &w : name.split(' ', Qt::SkipEmptyParts))
                if (w.startsWith(t)) { nameRank = 1; break; }
        }
        auto c = m_store.collection(r.collection);
        for (const QString &e : r.emails.split('\n', Qt::SkipEmptyParts)) {
            int rank = nameRank;
            if (rank < 0 && e.startsWith(t)) rank = 2;
            if (rank < 0) continue;
            if (emails.contains(e)) continue;
            emails.insert(e);
            hits << Hit{rank + (r.favourite ? 0 : 1) * 0, QJsonObject{{"name", r.name}, {"email", e}, {"source", "contact"},
                                                                   {"book", c ? c->name : QString()}, {"uid", r.uid},
                                                                   {"initials", cardSummary(r).value("initials")},
                                                                   {"tint", tintFor(r.uid)}, {"encrypted", certs.contains(e)}}};
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.rank < b.rank; });
    for (const Hit &h : hits) {
        if (out.size() >= limit) return out;
        out << h.o;
    }
    for (const QJsonObject &w : m_store.written(t, limit)) {
        if (out.size() >= limit) break;
        const QString e = w.value("email").toString();
        if (emails.contains(e)) continue;
        emails.insert(e);
        const qint64 last = pim::ical::seconds(w.value("last"));
        out << QJsonObject{{"name", w.value("name").toString()}, {"email", e}, {"source", "written"},
                           {"last", double(last)}, {"encrypted", certs.contains(e)},
                           {"initials", w.value("name").toString().isEmpty() ? e.left(1).toUpper() : w.value("name").toString().left(1).toUpper()},
                           {"tint", tintFor(e)}};
    }
    return out;
}

QJsonObject PimService::deviceName(const QString &key) const
{
    const QString uid = m_store.deviceCard(key);
    if (uid.isEmpty()) return {{"known", false}};
    auto r = m_store.card(uid);
    if (!r || r->dirty == 2) return {{"known", false}};
    const QJsonObject s = cardSummary(*r);
    QJsonObject o{{"known", true}, {"uid", uid}, {"name", r->name}, {"initials", s.value("initials")}, {"tint", s.value("tint")},
                  {"org", r->org}};
    if (r->hasPhoto) o["photo"] = QString::fromLatin1(m_store.photo(uid).toBase64());
    return o;
}
