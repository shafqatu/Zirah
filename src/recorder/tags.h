#pragma once
// A recording's tags through TagLib: title, artist, album ("Recordings"
// unless changed), date, comment and the encoder ("Zirah Recorder").
// Markers are chapters: Vorbis comments (CHAPTER001=00:01:02.500,
// CHAPTER001NAME=…) in Ogg Opus and FLAC; MP4 chapters are written by the
// muxer (media.h); WAV keeps them only in the recorder's index.
#include "basics.h"

#include <QString>
#include <QVariantMap>

namespace Rec::Tags
{
// The keys used everywhere: title, artist, album, date, comment, encoder
QVariantMap read(const QString &path);
// Sets the given keys ("" clears one); other tags are kept. In place.
bool write(const QString &path, const QVariantMap &tags, QString *error = nullptr);
// Ogg and FLAC: replaces the chapter comments. Other formats: true, nothing done.
bool writeChapters(const QString &path, const Markers &markers, QString *error = nullptr);
// Whether the file's own chapters can be rewritten in place (Ogg, FLAC)
bool chaptersInComments(const QString &path);
// The tags a new recording gets
QVariantMap defaults(const QString &title, const QString &date);
}
