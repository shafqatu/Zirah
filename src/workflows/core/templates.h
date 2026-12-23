#pragma once
// The gallery (0.9.7): 22 ready workflows in 5 groups. Adding one asks two
// or three questions ("Where do your scans land?") and puts the answers in
// its boxes and starters, so nobody has to open a box to use one. What it
// makes is an ordinary workflow, allowed (you added it), yours to change.
#include "flow.h"

#include <QList>
#include <QPair>
#include <QString>
#include <QVariant>
#include <functional>

namespace wf
{
struct TemplateQuestion
{
    QString id;
    QString text;                                // "Where do your scans land?"
    QString type;                                // folder | text | lines | when | keys | box | network | drive | number | toggle
    QVariant answer;                             // filled in already
    QList<QPair<QString, QString>> targets;      // (box id or "starter:KIND", setting)
    QString drop;                                // toggle: the box taken out when it's off
};

struct Template
{
    QString id, group, title, sub, fx, hue;
    QList<TemplateQuestion> questions;
    std::function<Flow()> make;                  // with the answers filled in already
};

struct TemplateGroup { QString id, title, hue; };

const QList<TemplateGroup> &templateGroups();
const QList<Template> &templates();
const Template *findTemplate(const QString &id);
// Its workflow with these answers (missing ones: as filled in already); an
// id not among `takenIds`
Flow templateFlow(const Template &t, const QVariantMap &answers, const QStringList &takenIds);
// For the gallery: groups with counts, and each template with its questions
// and its small diagram (nodes, wires: as the library's cards have them)
QVariantList templateGroupsForQml();
QVariantList templatesForQml();
// The small diagram of a workflow, as the library's cards draw it
QVariantMap miniOf(const Flow &flow);
}
