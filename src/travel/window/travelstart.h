#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What the window was opened for (main.cpp), for Main.qml.
#include <QObject>
#include <QQmlEngine>
#include <QString>

class TravelStart : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString page READ page CONSTANT)
    Q_PROPERTY(QString sample READ sample CONSTANT)      // ZIRAH_TRAVEL_SAMPLE: made-up things, for pictures

  public:
    using QObject::QObject;
    QString page() const { return s_page; }
    QString sample() const { return qEnvironmentVariable("ZIRAH_TRAVEL_SAMPLE"); }
    static QString s_page;
};
