#pragma once
// Small blocking fetches for zirah-site (a command-line program; the event
// loop runs while it waits). Only https, bounded sizes, a Firefox-like name.
#include <QByteArray>
#include <QString>
#include <QUrl>

#include <functional>

namespace zirah::sites
{
struct Fetched
{
    QByteArray body;
    QUrl finalUrl;      // after redirects
    QString contentType;
    QString error;      // empty when it worked
};

// What's fetched: a web page asked for as Firefox asks when you open it (its
// usual headers: some sites, WhatsApp's for one, refuse anything less), of
// which the first maxBytes are enough (a page's icons are named in its head);
// anything else (a file, an image) must fit in maxBytes whole.
enum class FetchFor { File, Page };

/** GET an https address; stops at maxBytes; progress(done, total) while it reads. */
Fetched fetch(const QUrl &url, qint64 maxBytes, int timeoutMs, const std::function<void(qint64, qint64)> &progress = {},
              FetchFor what = FetchFor::File);
}
