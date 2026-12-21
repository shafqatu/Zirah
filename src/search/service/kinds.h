#pragma once
// What kind of thing a file is, from its name: what the box shows beside it
// (PDF, Spreadsheet, Photo…), which filter finds it (kind:pdf) and which of
// the sealed reader's readers reads it. Header only.
#include <QHash>
#include <QtGlobal>
#include <QString>

namespace kinds
{
struct Kind
{
    const char *reader;   // text, markdown, code, pdf, office, ebook, photo, music, "" (names only)
    const char *group;    // what Control Panel › Search counts it as: text, pdf, office, code, ebook, photo, music, video, other
    const char *label;    // shown beside a result
    const char *filter;   // kind:WORD finds it (document, pdf, picture, music, video, sheet, slides, text, code, ebook, archive, app)
};

inline const QHash<QString, Kind> &table()
{
    static const QHash<QString, Kind> t{
        {"txt", {"text", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},           {"log", {"text", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},
        {"md", {"markdown", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},         {"markdown", {"markdown", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},
        {"rst", {"text", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},            {"org", {"text", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},
        {"csv", {"text", "office", QT_TRANSLATE_NOOP("QObject", "Spreadsheet"), "sheet"}},  {"tsv", {"text", "office", QT_TRANSLATE_NOOP("QObject", "Spreadsheet"), "sheet"}},
        {"tex", {"text", "text", QT_TRANSLATE_NOOP("QObject", "Text"), "text"}},            {"srt", {"text", "text", QT_TRANSLATE_NOOP("QObject", "Subtitles"), "text"}},
        {"pdf", {"pdf", "pdf", QT_TRANSLATE_NOOP("QObject", "PDF"), "pdf"}},
        {"docx", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Document"), "document"}}, {"docm", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Document"), "document"}},
        {"dotx", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Document"), "document"}}, {"odt", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Document"), "document"}},
        {"xlsx", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Spreadsheet"), "sheet"}}, {"xlsm", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Spreadsheet"), "sheet"}},
        {"ods", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Spreadsheet"), "sheet"}},
        {"pptx", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Presentation"), "slides"}}, {"ppsx", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Presentation"), "slides"}},
        {"odp", {"office", "office", QT_TRANSLATE_NOOP("QObject", "Presentation"), "slides"}},
        {"doc", {"", "office", QT_TRANSLATE_NOOP("QObject", "Document"), "document"}},      {"xls", {"", "office", QT_TRANSLATE_NOOP("QObject", "Spreadsheet"), "sheet"}},
        {"ppt", {"", "office", QT_TRANSLATE_NOOP("QObject", "Presentation"), "slides"}},    {"rtf", {"text", "office", QT_TRANSLATE_NOOP("QObject", "Document"), "document"}},
        {"epub", {"ebook", "ebook", QT_TRANSLATE_NOOP("QObject", "E-book"), "ebook"}},
        {"c", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},   {"h", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},     {"cpp", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"hpp", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"cc", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},    {"py", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"js", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},  {"ts", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},    {"qml", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"rs", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},  {"go", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},    {"java", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"kt", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},  {"swift", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"rb", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"php", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"sh", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},    {"zsh", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"css", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"html", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Web page"), "code"}}, {"htm", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Web page"), "code"}},
        {"json", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"yaml", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"yml", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"toml", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"xml", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"sql", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"ini", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"cmake", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}}, {"mk", {"code", "code", QT_TRANSLATE_NOOP("QObject", "Code"), "code"}},
        {"jpg", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Photo"), "picture"}},  {"jpeg", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Photo"), "picture"}},
        {"png", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}}, {"webp", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}},
        {"heic", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Photo"), "picture"}}, {"heif", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Photo"), "picture"}},
        {"avif", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}}, {"gif", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}},
        {"tif", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}}, {"tiff", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}},
        {"bmp", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}}, {"jxl", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Picture"), "picture"}},
        {"svg", {"", "photo", QT_TRANSLATE_NOOP("QObject", "Drawing"), "picture"}},
        {"cr2", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Camera raw"), "picture"}}, {"nef", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Camera raw"), "picture"}},
        {"arw", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Camera raw"), "picture"}}, {"dng", {"photo", "photo", QT_TRANSLATE_NOOP("QObject", "Camera raw"), "picture"}},
        {"mp3", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Song"), "music"}},  {"flac", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Song"), "music"}}, {"m4a", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Song"), "music"}},
        {"ogg", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Song"), "music"}},  {"opus", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Recording"), "music"}}, {"wav", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Sound"), "music"}},
        {"aac", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Song"), "music"}},  {"wma", {"music", "music", QT_TRANSLATE_NOOP("QObject", "Song"), "music"}},
        {"mp4", {"", "video", QT_TRANSLATE_NOOP("QObject", "Video"), "video"}}, {"mkv", {"", "video", QT_TRANSLATE_NOOP("QObject", "Video"), "video"}}, {"mov", {"", "video", QT_TRANSLATE_NOOP("QObject", "Video"), "video"}},
        {"webm", {"", "video", QT_TRANSLATE_NOOP("QObject", "Video"), "video"}}, {"avi", {"", "video", QT_TRANSLATE_NOOP("QObject", "Video"), "video"}}, {"m4v", {"", "video", QT_TRANSLATE_NOOP("QObject", "Video"), "video"}},
        {"zip", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}}, {"tar", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}}, {"gz", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}},
        {"xz", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}}, {"7z", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}},   {"rar", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}},
        {"zst", {"", "other", QT_TRANSLATE_NOOP("QObject", "Archive"), "archive"}},
        {"fxboard", {"", "other", QT_TRANSLATE_NOOP("QObject", "Whiteboard"), "document"}}, {"zirahpasswords", {"", "other", QT_TRANSLATE_NOOP("QObject", "Passwords export"), ""}},
        {"deb", {"", "other", QT_TRANSLATE_NOOP("QObject", "Package"), "app"}}, {"appimage", {"", "other", QT_TRANSLATE_NOOP("QObject", "App"), "app"}}, {"rpm", {"", "other", QT_TRANSLATE_NOOP("QObject", "Package"), "app"}},
        {"flatpakref", {"", "other", QT_TRANSLATE_NOOP("QObject", "App"), "app"}},
    };
    return t;
}

inline Kind of(const QString &name)
{
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
        const auto it = table().constFind(name.mid(dot + 1).toLower());
        if (it != table().constEnd()) return *it;
    }
    return {"", "other", QT_TRANSLATE_NOOP("QObject", "File"), ""};
}

/** Disk images and machines: names only, never opened (Control Panel › Search › Left out) */
inline bool namesOnlyByKind(const QString &name)
{
    static const QStringList ext{".iso", ".img", ".qcow2", ".vmdk", ".vdi", ".vhd", ".vhdx", ".raw"};
    for (const QString &e : ext)
        if (name.endsWith(e, Qt::CaseInsensitive)) return true;
    return false;
}
}
