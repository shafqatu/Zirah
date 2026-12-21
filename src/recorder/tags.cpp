#include "tags.h"

#include <taglib/fileref.h>
#include <taglib/flacfile.h>
#include <taglib/infotag.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/opusfile.h>
#include <taglib/tpropertymap.h>
#include <taglib/vorbisfile.h>
#include <taglib/wavfile.h>
#include <taglib/xiphcomment.h>

#include <QFile>
#include <QFileInfo>

namespace Rec::Tags
{
namespace
{
TagLib::String ts(const QString &s)
{
    return TagLib::String(s.toUtf8().constData(), TagLib::String::UTF8);
}
QString qs(const TagLib::String &s)
{
    return QString::fromUtf8(s.toCString(true));
}

// Our keys → TagLib's property names
const QList<QPair<QString, const char *>> &common()
{
    static const QList<QPair<QString, const char *>> keys = {
        {"title", "TITLE"}, {"artist", "ARTIST"}, {"album", "ALBUM"}, {"date", "DATE"}, {"comment", "COMMENT"}};
    return keys;
}

QString ext(const QString &path)
{
    return QFileInfo(path).suffix().toLower();
}

// The file's Vorbis comment block (Ogg Opus, Ogg Vorbis, FLAC), or nothing
TagLib::Ogg::XiphComment *xiphOf(TagLib::File *f)
{
    if (auto *o = dynamic_cast<TagLib::Ogg::Opus::File *>(f)) return o->tag();
    if (auto *v = dynamic_cast<TagLib::Ogg::Vorbis::File *>(f)) return v->tag();
    if (auto *fl = dynamic_cast<TagLib::FLAC::File *>(f)) return fl->xiphComment(true);
    return nullptr;
}
}

QVariantMap defaults(const QString &title, const QString &date)
{
    return {{"title", title}, {"album", QObject::tr("Recordings")}, {"date", date}, {"encoder", QStringLiteral("Zirah Recorder")}};
}

QVariantMap read(const QString &path)
{
    QVariantMap out;
    const QByteArray file = QFile::encodeName(path);
    TagLib::FileRef ref(file.constData(), false);
    if (ref.isNull()) return out;
    const TagLib::PropertyMap props = ref.file()->properties();
    for (const auto &[key, name] : common()) {
        const auto it = props.find(name);
        if (it != props.end() && !it->second.isEmpty()) out.insert(key, qs(it->second.front()));
    }
    // The encoder lives in a different place in each format
    if (auto *x = xiphOf(ref.file())) {
        const auto fields = x->fieldListMap();
        const auto it = fields.find("ENCODER");
        if (it != fields.end() && !it->second.isEmpty()) out.insert("encoder", qs(it->second.front()));
    } else if (auto *mp4 = dynamic_cast<TagLib::MP4::File *>(ref.file())) {
        if (mp4->tag() && mp4->tag()->contains("\251too")) out.insert("encoder", qs(mp4->tag()->item("\251too").toStringList().toString()));
    } else if (auto *wav = dynamic_cast<TagLib::RIFF::WAV::File *>(ref.file())) {
        if (wav->hasInfoTag()) {
            const QString isft = qs(wav->InfoTag()->fieldText("ISFT"));
            if (!isft.isEmpty()) out.insert("encoder", isft);
        }
    }
    return out;
}

bool write(const QString &path, const QVariantMap &tags, QString *error)
{
    auto fail = [error, &path](const QString &why) {
        if (error) *error = why.isEmpty() ? QObject::tr("The tags of “%1” couldn't be saved.").arg(QFileInfo(path).fileName()) : why;
        return false;
    };
    const QByteArray file = QFile::encodeName(path);
    TagLib::FileRef ref(file.constData(), false);
    if (ref.isNull() || !ref.file()->isValid()) return fail(QObject::tr("TagLib can't read “%1”.").arg(QFileInfo(path).fileName()));
    TagLib::File *f = ref.file();
    if (f->readOnly()) return fail(QObject::tr("“%1” can't be changed.").arg(QFileInfo(path).fileName()));

    // setProperties drops what it doesn't map (a WAV's ISFT): the encoder is put back after
    QVariantMap all = tags;
    if (!all.contains("encoder")) {
        const QVariantMap now = read(path);
        if (now.contains("encoder")) all.insert("encoder", now.value("encoder"));
    }
    TagLib::PropertyMap props = f->properties();
    for (const auto &[key, name] : common()) {
        if (!tags.contains(key)) continue;
        const QString v = tags.value(key).toString();
        if (v.isEmpty()) props.erase(name);
        else props.replace(name, TagLib::StringList(ts(v)));
    }
    f->setProperties(props);

    if (all.contains("encoder")) {
        const QString enc = all.value("encoder").toString();
        if (auto *x = xiphOf(f)) {
            x->removeFields("ENCODER");
            if (!enc.isEmpty()) x->addField("ENCODER", ts(enc), true);
        } else if (auto *mp4 = dynamic_cast<TagLib::MP4::File *>(f)) {
            if (enc.isEmpty()) mp4->tag()->removeItem("\251too");
            else mp4->tag()->setItem("\251too", TagLib::MP4::Item(TagLib::StringList(ts(enc))));
        } else if (auto *wav = dynamic_cast<TagLib::RIFF::WAV::File *>(f)) {
            wav->InfoTag()->setFieldText("ISFT", ts(enc));
        }
    }
    if (auto *wav = dynamic_cast<TagLib::RIFF::WAV::File *>(f)) {
        // WAV: the INFO list (what most players read) and an ID3 tag beside it
        if (!wav->save(TagLib::RIFF::WAV::File::AllTags, TagLib::File::StripNone)) return fail({});
        return true;
    }
    if (!f->save()) return fail({});
    return true;
}

bool chaptersInComments(const QString &path)
{
    const QString e = ext(path);
    return e == QLatin1String("opus") || e == QLatin1String("ogg") || e == QLatin1String("oga") || e == QLatin1String("flac");
}

bool writeChapters(const QString &path, const Markers &markers, QString *error)
{
    if (!chaptersInComments(path)) return true;
    const QByteArray file = QFile::encodeName(path);
    TagLib::FileRef ref(file.constData(), false);
    TagLib::Ogg::XiphComment *x = ref.isNull() ? nullptr : xiphOf(ref.file());
    if (!x) {
        if (error) *error = QObject::tr("TagLib can't read “%1”.").arg(QFileInfo(path).fileName());
        return false;
    }
    // Out with the old chapters, in with these
    QList<TagLib::String> old;
    for (const auto &[key, values] : x->fieldListMap())
        if (key.upper().startsWith("CHAPTER")) old << key;
    for (const TagLib::String &k : old) x->removeFields(k);
    Markers sorted = markers;
    sortMarkers(sorted);
    for (int i = 0; i < sorted.size(); ++i) {
        const QString n = QStringLiteral("CHAPTER%1").arg(i + 1, 3, 10, QLatin1Char('0'));
        x->addField(ts(n), ts(chapterTime(sorted[i].time)), true);
        x->addField(ts(n + QStringLiteral("NAME")), ts(sorted[i].name), true);
    }
    if (!ref.file()->save()) {
        if (error) *error = QObject::tr("The markers of “%1” couldn't be saved.").arg(QFileInfo(path).fileName());
        return false;
    }
    return true;
}
}
