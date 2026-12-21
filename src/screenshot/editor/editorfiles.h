#pragma once
// File helpers for the screenshot editor's QML: names, sizes, where the
// edited copy goes, places to save to.
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class EditorFiles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

  public:
    using QObject::QObject;

    Q_INVOKABLE static QString localPath(const QString &pathOrUrl);
    Q_INVOKABLE static QString fileName(const QString &path);
    Q_INVOKABLE static QString baseName(const QString &path);       // without the extension
    Q_INVOKABLE static QString suffix(const QString &path);         // "png"
    Q_INVOKABLE static QString folderOf(const QString &path);
    Q_INVOKABLE static QString join(const QString &folder, const QString &name);
    Q_INVOKABLE static bool exists(const QString &path);
    Q_INVOKABLE static bool isFolder(const QString &path);
    Q_INVOKABLE static bool canWriteIn(const QString &folder);
    Q_INVOKABLE static qint64 fileSize(const QString &path);
    Q_INVOKABLE static QString sizeText(qint64 bytes);              // "318 KB"
    Q_INVOKABLE static QString formatName(const QString &path);     // "PNG", "JPEG", "WebP"
    Q_INVOKABLE static QString homePath();
    Q_INVOKABLE static QString displayPath(const QString &path);    // ~/Pictures/…
    // "Shot.png" → "Shot (edited).png" in the same folder, or "Shot (edited 2).png"
    // when that's taken; pictures Zirah can't write keep their name with .png
    Q_INVOKABLE static QString editedPathFor(const QString &source);
    // A private copy for handing to another app (pin, mail): $XDG_RUNTIME_DIR/zirah-screenshot/<name>
    Q_INVOKABLE static QString tempPathFor(const QString &name);
    // Where Save As offers to save: [{ label, path }]
    Q_INVOKABLE static QVariantList places(const QString &source);
    // A name that's safe as a file name: no slashes, not empty
    Q_INVOKABLE static QString cleanName(const QString &name);
};
