#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The fixed lists: what "What it knows" groups a person's files by, and the
// albums Zirah Pictures makes by itself. Everyday words and nothing else:
// no faces, no names of people, no places, and nothing guessed about the
// person (the user's pick, 18 Dec 2026). Each is a few English phrases the
// model turns into numbers once; a file belongs to the closest one when it's
// close enough, else to none.
#include "vectors.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace zirah::meaning
{
struct Topic
{
    const char *id;         // trips, sea, …: kept in the index
    const char *label;      // shown, translated
    QStringList phrases;    // what the model is asked
    bool album;             // one of Pictures' albums
    bool group;             // one of the groups on "What it knows"
    float x, y;             // where its group sits on the map (0…1): related ones beside each other
    const char *colour;     // its dots
    float leastPaper, leastPicture;   // a file's closeness must reach this
};
const QList<Topic> &topics();
QString topicLabel(const Topic &t);
int topicIndex(const QString &id);

/** The phrases' own directions, in topics()' order; filled by the service once the model has answered */
struct TopicSpace
{
    QList<QList<Vec>> phrases;
    bool ready() const { return phrases.size() == topics().size(); }
    /** The closest group for a file's numbers; -1 for none. how: its closeness */
    int closest(const Vec &v, bool picture, float *how = nullptr) const;
    /** Every album a picture belongs in, and how closely: a dog on the beach is in Dogs and in The sea */
    QList<QPair<int, float>> albums(const Vec &v) const;
};
}
