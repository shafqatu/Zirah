// SPDX-License-Identifier: GPL-3.0-or-later
#include "shop.h"
#include "lendinfo.h"
#include "logbook.h"
#include "repaircheckup.h"

#include <QCoreApplication>

static RepairShop *g_shop = nullptr;

namespace
{
const QStringList kShopPages{QStringLiteral("hardware"), QStringLiteral("drivers"), QStringLiteral("firmware")};
}

RepairShop::RepairShop(QObject *parent) : QObject(parent)
{
    LendInfo *lend = LendInfo::create(nullptr, nullptr);
    connect(lend, &LendInfo::statusChanged, this, &RepairShop::read);
    read();
}

RepairShop *RepairShop::instance()
{
    if (!g_shop) g_shop = new RepairShop(qApp);
    QJSEngine::setObjectOwnership(g_shop, QJSEngine::CppOwnership);
    return g_shop;
}

void RepairShop::read()
{
    const LendInfo *lend = LendInfo::instance();
    const QVariantMap st = lend->status();
    const QVariantMap sw = st.value(QStringLiteral("switches")).toMap();
    const bool repair = lend->borrower() && st.value(QStringLiteral("preset")).toString() == QLatin1String("repair");
    const bool tests = sw.value(QStringLiteral("tests")).toBool(), addons = sw.value(QStringLiteral("addons")).toBool(),
               firmware = sw.value(QStringLiteral("firmware")).toBool();
    const QString note = repair ? st.value(QStringLiteral("note")).toString().trimmed() : QString();
    const QString owner = repair ? lend->ownerFirst() : QString();
    const QString name = repair ? lend->name() : QString();
    const QString lending = repair ? st.value(QStringLiteral("id")).toString() : QString();
    if (repair == m_repair && tests == m_tests && addons == m_addons && firmware == m_firmware && note == m_note && owner == m_owner
        && name == m_name && lending == m_lending)
        return;
    m_repair = repair;
    m_tests = tests;
    m_addons = addons;
    m_firmware = firmware;
    m_note = note;
    m_owner = owner;
    m_name = name;
    m_lending = lending;
    emit changed();
}

bool RepairShop::allows(const QString &page) const
{
    if (page == QLatin1String("hardware")) return tests();
    if (page == QLatin1String("drivers")) return addons();
    if (page == QLatin1String("firmware")) return firmware();
    return !kShopPages.contains(page);
}

QString RepairShop::firstPage() const
{
    if (tests()) return QStringLiteral("hardware");
    if (addons()) return QStringLiteral("drivers");
    if (firmware()) return QStringLiteral("firmware");
    return QStringLiteral("checkup");
}

QJsonObject RepairShop::results() const
{
    return doctor::repair::read().value(QLatin1String("tests")).toObject();
}

void RepairShop::save(const QJsonObject &all)
{
    QJsonObject a = all;
    if (!m_lending.isEmpty()) a.insert(QStringLiteral("lending"), m_lending);
    if (!m_name.isEmpty()) a.insert(QStringLiteral("shop"), m_name);
    doctor::repair::write(a);
}

void RepairShop::log(const QString &title, const QString &text)
{
    // A result isn't a change: nothing to undo, and it stays as long as the log keeps entries
    LogBook::instance()->record(QJsonObject{{QStringLiteral("title"), title},
                                            {QStringLiteral("text"), text},
                                            {QStringLiteral("shop"), true},
                                            {QStringLiteral("undo"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("none")}}},
                                            {QStringLiteral("until"), 0}});
}

void RepairShop::recordTest(const QString &test, const QString &name, QJsonObject result)
{
    if (!m_repair) return;
    result.insert(QStringLiteral("test"), test);
    save(doctor::repair::withTest(doctor::repair::read(), test, result));
    log(tr("%1: %2").arg(name, result.value(QLatin1String("value")).toString()), result.value(QLatin1String("text")).toString());
}

void RepairShop::recordAddon(const QString &addon, const QString &title)
{
    if (!m_repair) return;
    save(doctor::repair::withEvent(doctor::repair::read(), QStringLiteral("addons"),
                                   QJsonObject{{QStringLiteral("name"), addon}, {QStringLiteral("title"), title}}));
    // Add-ons join at a start (only language packs at once), and a lent computer isn't restarted
    log(tr("Installed the %1").arg(title), tr("Signed by Zirah. It comes in when %1 next starts the computer, and %1 keeps it or removes it.").arg(m_owner));
}

void RepairShop::recordFirmware(const QString &device, const QString &id, const QString &from, const QString &to, const QString &error)
{
    if (!m_repair) return;
    save(doctor::repair::withEvent(doctor::repair::read(), QStringLiteral("firmware"),
                                   QJsonObject{{QStringLiteral("device"), device}, {QStringLiteral("id"), id}, {QStringLiteral("from"), from},
                                               {QStringLiteral("to"), to}, {QStringLiteral("ok"), error.isEmpty()}, {QStringLiteral("error"), error}}));
    if (error.isEmpty())
        log(tr("Updated the firmware of %1: %2 → %3").arg(device, from, to), tr("From the maker, through Zirah. Firmware can’t be undone."));
    else
        log(tr("The firmware of %1 wasn’t updated").arg(device), error);
}
