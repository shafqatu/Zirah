#pragma once
// Zirah Recorder as a whole, for QML: the editor the window shares, the
// --screenshot demo (theme, dark, step) with its made-up recordings, and
// small helpers.
#include "editor.h"

#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

namespace Rec
{

class RecorderApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RecorderApp)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)                 // --screenshot: theme, dark, step
    Q_PROPERTY(Rec::EditorSession *editor READ editor CONSTANT)     // the open recording
    Q_PROPERTY(QString version READ version CONSTANT)

  public:
    static RecorderApp *instance();
    static RecorderApp *create(QQmlEngine *, QJSEngine *);

    QVariantMap demo() const { return m_demo; }
    void setDemo(const QVariantMap &demo) { m_demo = demo; }
    EditorSession *editor() const { return m_editor; }
    QString version() const;

    // The steps of the design (canvas board "Recorder"), in its words
    static QStringList steps();
    // Fills the recorder, the list, the editor and the player with sample data for a step
    void setUpDemo(const QString &step);

    // "14:32", "1:02:33"
    Q_INVOKABLE QString minutes(double seconds) const;
    // "0:42.5"
    Q_INVOKABLE QString clock(double seconds) const;

  private:
    explicit RecorderApp(QObject *parent = nullptr);
    QVariantMap m_demo;
    EditorSession *m_editor = nullptr;
};

// Made-up peaks that look like speech (bursts and pauses), for screenshots
QByteArray samplePeaks(double seconds, unsigned seed, double loudness = 1.0);
}
