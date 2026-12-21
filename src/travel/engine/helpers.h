#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What a trip does outside the packed folders, for real: the keyring (passwords,
// the accounts' and Backup's), accounts signed out and in again, the traces
// (older versions, Search, small pictures, recent files, copied things), root's
// sweep of the empty space. Runs in the trip's own thread; every call waits for
// its answer there.
#include "trip.h"

#include <QJsonArray>

#include <functional>

namespace travel
{
/** One question to a Zirah service's socket (zirah-pim, zirah-clouds: 4 bytes of length, then JSON). */
QJsonObject askSocket(const QString &path, const QJsonObject &request, int timeout = 15000);

/** Firefox's profiles here, the person's own and each web app's: folders under the home folder. */
QList<QByteArray> firefoxProfiles(const QByteArray &home);
/** Programs (by a word of their command's name) of this person that run now. */
bool running(const QStringList &names);

class RealHelpers : public Helpers
{
  public:
    explicit RealHelpers(QByteArray home) : m_home(std::move(home)) {}

    /**
     * The hidden files that go with what was chosen (accounts' settings, Firefox's
     * sign-ins, what the Trash has of these folders), added to the job's items.
     * Programs that would write to them are asked to stop, or it says which to close.
     */
    Outcome prepare(Job *job);
    /** Packing was stopped, or is over: the services that were held go on. */
    void release();

    Outcome passwordsOut(const QByteArray &file, const QByteArray &password, Job *job) override;
    Outcome passwordsForget(const Job &job) override;
    Outcome passwordsBack(const QByteArray &file, const QByteArray &password, QJsonObject *report) override;
    Outcome collect(const QByteArray &parcel, Job *job) override;
    Outcome clear(const QByteArray &parcel, const Job &job) override;
    Outcome putBack(const QByteArray &parcel, const Job &job, QJsonObject *report) override;
    QList<QByteArray> places() const override { return {"/var/lib"}; }       // older versions, the diary
    bool merge(const QByteArray &path, const QByteArray &fromHome) override;
    bool sweep(const std::function<void(qint64, qint64)> &progress, const std::function<bool()> &stop) override;

    /** The small traces again (a program that was open wrote its list once more): at each sign-in while away. */
    void clearTraces(const QStringList &folders);

  private:
    QStringList folders(const Job &job) const;           // whole paths of the person's own packed folders
    QByteArray m_home;
};
}
