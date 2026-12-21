#pragma once
// ZIRAH_DIARY_SAMPLE=1: the design's made-up apps, for pictures of the pages
// and for trying them without the service.
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>

/** The exit code, or -1 for a command that isn't part of the pictures. */
int sampleAnswer(const QString &what, const QStringList &args, const QString &day, const std::function<void(const QJsonObject &)> &say);
