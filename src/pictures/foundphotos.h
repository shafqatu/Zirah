// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Pictures found by what's in them, and the albums that make themselves
// (canvas board SearchMeaningAround; docs/design.md, "Search by meaning").
// Zirah's search does it all: this only asks it, through its narrow door
// (src/search/service/picturesdoor.h), as Pictures is sealed and has no
// session bus. Nothing is written into a picture, and no one is recognised.
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

#include <functional>

namespace Pictures
{
class FoundPhotos : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Found)
    QML_SINGLETON
    // "" until the first answer; ready, off, pictures (its picture part is off),
    // model (being fetched), none (search isn't running)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QVariantList albums READ albums NOTIFY changed)   // [{id, label, files, covers: [{thumb, path}]}]
    Q_PROPERTY(int looked READ looked NOTIFY changed)            // pictures looked at so far
    // What's shown instead of the albums: an album, or what words found
    Q_PROPERTY(QString title READ title NOTIFY shownChanged)
    Q_PROPERTY(bool words READ words NOTIFY shownChanged)        // (title is what was typed)
    Q_PROPERTY(QVariantList photos READ photos NOTIFY shownChanged)   // [{path, name, thumb, closeness}]
    Q_PROPERTY(int total READ total NOTIFY shownChanged)
    Q_PROPERTY(QString note READ note NOTIFY shownChanged)       // why there's nothing, or what was left out
    Q_PROPERTY(bool busy READ busy NOTIFY shownChanged)

  public:
    explicit FoundPhotos(QObject *parent = nullptr) : QObject(parent) {}

    QString state() const { return m_state; }
    QVariantList albums() const { return m_albums; }
    int looked() const { return m_looked; }
    QString title() const { return m_title; }
    bool words() const { return m_words; }
    QVariantList photos() const { return m_photos; }
    int total() const { return m_total; }
    QString note() const { return m_note; }
    bool busy() const { return m_busy; }

    Q_INVOKABLE void load();
    Q_INVOKABLE void find(const QString &words);
    Q_INVOKABLE void openAlbum(const QString &id, const QString &label);
    Q_INVOKABLE void back();
    Q_INVOKABLE QStringList paths() const;
    /** The desktop's search box, with this picture in it */
    Q_INVOKABLE void findSimilar(const QString &path);
    /** Control Panel › Search, to turn it on */
    Q_INVOKABLE void openSettings();

  signals:
    void changed();
    void shownChanged();

  private:
    void ask(const QJsonObject &question, const std::function<void(const QJsonObject &)> &then);
    void show(const QJsonObject &answer);
    QString m_state, m_title, m_note;
    QVariantList m_albums, m_photos;
    int m_looked = 0, m_total = 0;
    bool m_words = false, m_busy = false;
    quint64 m_turn = 0;
};
}
