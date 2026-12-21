// SPDX-License-Identifier: GPL-3.0-or-later
#include "topics.h"

#include <QCoreApplication>

#include <algorithm>

namespace zirah::meaning
{
namespace
{
// Closer than this, or it isn't about it (measured on the made-up set, docs/design.md)
constexpr float kPaper = 0.30f, kPicture = 0.25f;
}

const QList<Topic> &topics()
{
    static const QList<Topic> list{
        {"trips", QT_TRANSLATE_NOOP("QObject", "Trips"),
         {"a hotel booking", "a train or plane ticket", "plans for a holiday trip", "what to pack for a journey"}, false, true, 0.387f, 0.261f, "#2563EB", kPaper, kPicture},
        {"sea", QT_TRANSLATE_NOOP("QObject", "The sea"), {"the sea and a beach", "waves on the shore"}, true, true, 0.541f, 0.218f, "#0891B2", kPaper, kPicture},
        {"snow", QT_TRANSLATE_NOOP("QObject", "Snow"), {"snow in winter", "mountains covered in snow"}, true, true, 0.660f, 0.345f, "#64748B", kPaper, kPicture},
        {"dogs", QT_TRANSLATE_NOOP("QObject", "Dogs"), {"a dog", "a puppy playing"}, true, true, 0.820f, 0.261f, "#B45309", kPaper, kPicture},
        {"home", QT_TRANSLATE_NOOP("QObject", "Home and rent"),
         {"a rental contract for a flat", "a letter from the landlord about the rent", "home insurance", "the electricity bill"}, false, true, 0.141f, 0.725f, "#0F766E", kPaper, kPicture},
        {"money", QT_TRANSLATE_NOOP("QObject", "Money"), {"an invoice", "a bank statement", "taxes", "a budget with costs"}, false, true, 0.313f, 0.669f, "#16A34A", kPaper, kPicture},
        {"school", QT_TRANSLATE_NOOP("QObject", "School"), {"lessons at school", "homework and exams", "a class timetable"}, false, true, 0.493f, 0.761f, "#7C3AED", kPaper, kPicture},
        {"food", QT_TRANSLATE_NOOP("QObject", "Food"), {"a recipe for cooking", "a plate of food", "baking a cake"}, false, true, 0.682f, 0.746f, "#DC2626", kPaper, kPicture},
        {"family", QT_TRANSLATE_NOOP("QObject", "Family"),
         {"a children's birthday party", "a wedding", "a family celebration", "looking after the children"}, false, true, 0.867f, 0.704f, "#DB2777", kPaper, kPicture},
        {"code", QT_TRANSLATE_NOOP("QObject", "Code"), {"source code of a program", "a script with functions and variables"}, false, true, 0.149f, 0.289f, "#475569", kPaper, kPicture},
        {"cakes", QT_TRANSLATE_NOOP("QObject", "Cakes"), {"a cake", "a birthday cake with candles"}, true, false, 0, 0, "#f472b6", kPaper, kPicture},
        {"flowers", QT_TRANSLATE_NOOP("QObject", "Flowers"), {"flowers", "a bunch of flowers in a vase"}, true, false, 0, 0, "#ec4899", kPaper, kPicture},
        {"nightsky", QT_TRANSLATE_NOOP("QObject", "Night sky"), {"stars in the night sky", "the moon at night"}, true, false, 0, 0, "#6366f1", kPaper, kPicture},
        {"papers", QT_TRANSLATE_NOOP("QObject", "Papers and receipts"),
         {"a photo of a printed receipt", "a letter or a form on paper", "a page of a document"}, true, false, 0, 0, "#a8a29e", kPaper, kPicture},
        {"screenshots", QT_TRANSLATE_NOOP("QObject", "Screenshots"),
         {"a screenshot of a computer program", "a window with buttons and menus on a screen"}, true, false, 0, 0, "#3b82f6", kPaper, kPicture}};
    return list;
}

QString topicLabel(const Topic &t) { return QCoreApplication::translate("QObject", t.label); }

int topicIndex(const QString &id)
{
    const QList<Topic> &all = topics();
    for (int i = 0; i < all.size(); ++i)
        if (id == QLatin1String(all[i].id)) return i;
    return -1;
}

namespace
{
float nearest(const Vec &v, const QList<Vec> &phrases)
{
    float close = -1;
    for (const Vec &p : phrases) close = std::max(close, closeness(v, p));
    return close;
}
}

int TopicSpace::closest(const Vec &v, bool picture, float *how) const
{
    const QList<Topic> &all = topics();
    int best = -1;
    float most = 0;
    for (int i = 0; i < all.size() && i < phrases.size(); ++i) {
        if (!all[i].group) continue;
        const float close = nearest(v, phrases[i]);
        if (close < (picture ? all[i].leastPicture : all[i].leastPaper) || close <= most) continue;
        most = close;
        best = i;
    }
    if (how) *how = most;
    return best;
}

QList<QPair<int, float>> TopicSpace::albums(const Vec &v) const
{
    QList<QPair<int, float>> out;
    const QList<Topic> &all = topics();
    for (int i = 0; i < all.size() && i < phrases.size(); ++i) {
        if (!all[i].album) continue;
        const float close = nearest(v, phrases[i]);
        if (close >= all[i].leastPicture) out.append({i, close});
    }
    return out;
}
}
