// SPDX-License-Identifier: GPL-3.0-or-later
#include "fetcher.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStorageInfo>

#include <sys/stat.h>

namespace zirah::meaning
{
Fetcher::Fetcher(const QString &folder, QObject *parent) : QObject(parent), m_folder(folder)
{
    m_watch.setInterval(30 * 1000);
    connect(&m_watch, &QTimer::timeout, this, [this] {
        const bool metered = m_metered && m_metered();
        if (metered && m_state == QLatin1String("downloading")) {
            drop(true);
            m_state = QStringLiteral("waiting");
            emit changed();
        } else if (!metered && m_state == QLatin1String("waiting")) {
            next();      // the connection is free again, or there's one again
        }
    });
}

Fetcher::~Fetcher() { stop(); }

QString Fetcher::partOf(const PinnedFile &f) const { return m_folder + QStringLiteral("/.") + f.name + QStringLiteral(".part"); }
QString Fetcher::placeOf(const PinnedFile &f) const { return m_folder + QLatin1Char('/') + f.name; }

bool Fetcher::have(const PinnedFile &f) const
{
    // Its fingerprint was checked when it arrived, and the folder is root's
    const QFileInfo fi(placeOf(f));
    return f.bytes > 0 && fi.isFile() && fi.size() == f.bytes;
}

void Fetcher::want(const QList<PinnedFile> &files)
{
    QStringList on;
    for (const PinnedFile &f : std::as_const(m_queue)) on << f.id;
    for (const PinnedFile &f : files)
        if (!on.contains(f.id) && !have(f)) m_queue.append(f);
    if (m_state.isEmpty() || m_state == QLatin1String("failed")) next();
}

void Fetcher::next()
{
    while (!m_queue.isEmpty() && have(m_queue.first())) m_queue.removeFirst();
    m_why.clear();
    m_needs = 0;
    if (m_queue.isEmpty()) {
        const bool was = !m_state.isEmpty();
        m_state.clear();
        m_watch.stop();
        emit changed();
        if (was) emit finished();
        return;
    }
    const PinnedFile f = m_queue.first();
    m_watch.start();
    m_done = QFileInfo(partOf(f)).size();
    if (m_metered && m_metered()) {
        m_state = QStringLiteral("waiting");
        emit changed();
        return;
    }
    // Room for this one and the ones after it, with 1 GB to spare
    qint64 need = (qint64(1) << 30) - m_done;
    for (const PinnedFile &q : std::as_const(m_queue)) need += q.bytes;
    QDir().mkpath(m_folder);
    const qint64 room = QStorageInfo(m_folder).bytesAvailable();
    if (room < need) {
        m_needs = need - room;
        fail(QStringLiteral("space"));
        return;
    }
    m_hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    m_file.setFileName(partOf(f));
    if (!m_file.open(QIODevice::ReadWrite)) { fail(QStringLiteral("write")); return; }
    ::fchmod(m_file.handle(), 0600);
    if (m_file.size() > f.bytes) m_file.resize(0);
    m_file.seek(0);
    while (!m_file.atEnd()) m_hash->addData(m_file.read(8 << 20));
    m_done = m_file.size();
    m_state = QStringLiteral("downloading");
    if (m_done == f.bytes) { ended(); return; }   // all here already: only the check is left

    QNetworkRequest req(f.from);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60 * 1000);
    if (m_done > 0) req.setRawHeader("Range", "bytes=" + QByteArray::number(m_done) + '-');
    m_answered = false;
    m_clock.start();
    m_lastBytes = m_done;
    m_rate = 0;
    m_reply = m_net.get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, &Fetcher::read);
    connect(m_reply, &QNetworkReply::finished, this, &Fetcher::ended);
    emit changed();
}

void Fetcher::read()
{
    if (!m_reply || m_queue.isEmpty()) return;
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 && status != 206) return;   // a page of words about what went wrong: never the file
    if (!m_answered) {
        m_answered = true;
        m_clock.restart();      // the wait for the answer isn't the speed
        // A server that passed over the range sends all of it again
        if (status == 200 && m_done > 0) {
            m_file.resize(0);
            m_hash->reset();
            m_done = 0;
        }
    }
    const QByteArray data = m_reply->readAll();
    if (m_done + data.size() > m_queue.first().bytes) {
        drop(false);
        fail(QStringLiteral("size"));
        return;
    }
    m_file.seek(m_done);
    if (m_file.write(data) != data.size()) { fail(QStringLiteral("write")); return; }
    m_hash->addData(data);
    m_done += data.size();
    if (m_clock.elapsed() >= 1000) {
        // Evened out, or the time left jumps with every second
        const qint64 now = (m_done - m_lastBytes) * 1000 / m_clock.elapsed();
        m_rate = m_rate > 0 ? (m_rate * 3 + now) / 4 : now;
        m_lastBytes = m_done;
        m_clock.restart();
        emit changed();
    }
}

void Fetcher::ended()
{
    if (m_queue.isEmpty()) return;
    if (m_reply) {
        read();
        if (!m_reply) return;   // read() found something wrong
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        r->deleteLater();
        m_file.flush();
        if (r->error() != QNetworkReply::NoError) {
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            // "Range Not Satisfiable": the part here isn't a part of the file there
            if (status == 416) m_file.remove();
            if (status >= 400) fail(QStringLiteral("gone"));
            else later();
            return;
        }
    }
    const PinnedFile f = m_queue.first();
    m_state = QStringLiteral("checking");
    emit changed();
    if (m_done != f.bytes) { later(); return; }   // cut short: goes on from here
    if (m_hash->result().toHex() != f.sha256.toLower()) {
        m_file.remove();
        m_done = 0;
        fail(QStringLiteral("wrong"));
        return;
    }
    m_file.close();
    QFile::remove(placeOf(f));
    if (!QFile::rename(partOf(f), placeOf(f))) { fail(QStringLiteral("write")); return; }
    ::chmod(QFile::encodeName(placeOf(f)).constData(), 0644);
    m_queue.removeFirst();
    emit arrived(f.id);
    next();
}

void Fetcher::drop(bool keepPart)
{
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    if (m_file.isOpen()) m_file.close();
    if (!keepPart && !m_file.fileName().isEmpty()) QFile::remove(m_file.fileName());
}

void Fetcher::fail(const QString &why)
{
    drop(true);
    m_state = QStringLiteral("failed");
    m_why = why;
    m_watch.stop();
    emit changed();
}

// No connection, or it broke off: goes on by itself when it's back
void Fetcher::later()
{
    drop(true);
    m_state = QStringLiteral("waiting");
    m_why = QStringLiteral("offline");
    m_watch.start();
    emit changed();
}

void Fetcher::cancel()
{
    drop(true);
    for (const PinnedFile &f : std::as_const(m_queue)) QFile::remove(partOf(f));
    m_queue.clear();
    m_state.clear();
    m_why.clear();
    m_done = m_rate = 0;
    m_watch.stop();
    emit changed();
}

void Fetcher::stop()
{
    drop(true);
    m_watch.stop();
}
}
