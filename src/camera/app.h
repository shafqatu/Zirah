#pragma once
// Zirah Camera's state for the window (canvas board "Zirah Camera"):
// Photo, Video, QR code and Mirror; the timer (off, 3 or 10 s); every camera
// with a live picture; the front camera shown as in a mirror but saved the
// right way round (Flip); photos to Pictures › Camera as JPEG (the camera's
// name and the time, never a location), films to Videos › Camera as WebM
// (VP9 + Opus; AV1 as the option); codes read on this computer.
//
// "--take" is Contacts' "Take one…": a small window that hands back one
// picture and nothing else (Contacts never gets the camera).
#include "filmer.h"
#include "shots.h"

#include <QElapsedTimer>
#include <QObject>
#include <QSettings>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace Cam
{
class CameraApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraApp)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)
    Q_PROPERTY(Shots *shots READ shots CONSTANT)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QVariantList cameras READ cameras NOTIFY camerasChanged)
    Q_PROPERTY(QString camera READ camera WRITE setCamera NOTIFY camerasChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY camerasChanged)
    // live, starting, none (no camera), off (Privacy turned it off), nopipewire, error
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(QString sizeText READ sizeText NOTIFY stateChanged)
    Q_PROPERTY(bool flip READ flip WRITE setFlip NOTIFY settingsChanged)
    Q_PROPERTY(bool grid READ grid WRITE setGrid NOTIFY settingsChanged)
    Q_PROPERTY(int timer READ timer WRITE setTimer NOTIFY settingsChanged)
    Q_PROPERTY(int countdown READ countdown NOTIFY countdownChanged)
    Q_PROPERTY(double light READ light WRITE setLight NOTIFY settingsChanged)
    Q_PROPERTY(QString codec READ codec WRITE setCodec NOTIFY settingsChanged)
    Q_PROPERTY(int filmHeight READ filmHeight WRITE setFilmHeight NOTIFY settingsChanged)
    Q_PROPERTY(QString microphone READ microphone WRITE setMicrophone NOTIFY settingsChanged)
    Q_PROPERTY(bool sound READ sound WRITE setSound NOTIFY settingsChanged)
    Q_PROPERTY(QStringList codecs READ codecs CONSTANT)
    Q_PROPERTY(QVariantList microphones READ microphones NOTIFY camerasChanged)
    Q_PROPERTY(QString photoText READ photoText NOTIFY stateChanged)
    Q_PROPERTY(QString filmText READ filmText NOTIFY settingsChanged)
    Q_PROPERTY(QString soundText READ soundText NOTIFY settingsChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY recordingChanged)
    Q_PROPERTY(QString recTime READ recTime NOTIFY recTick)
    Q_PROPERTY(QString recSize READ recSize NOTIFY recTick)
    Q_PROPERTY(QVariantList levels READ levels NOTIFY recTick)
    // The code found (Codes::describe), {} while looking
    Q_PROPERTY(QVariantMap code READ code NOTIFY codeChanged)
    // Its corners on the picture, 0..1: [x0, y0, x1, y1, x2, y2, x3, y3]
    Q_PROPERTY(QVariantList codeBox READ codeBox NOTIFY codeChanged)
    // Contacts' "Take one…": whose picture ("" = the full app)
    Q_PROPERTY(QString takeFor READ takeFor CONSTANT)

  public:
    static CameraApp *instance();
    static CameraApp *create(QQmlEngine *, QJSEngine *) { return instance(); }
    static QStringList steps();

    void setDemo(const QVariantMap &demo);
    void setTakeFor(const QString &name) { m_takeFor = name; }
    void startCamera();

    QVariantMap demo() const { return m_demo; }
    Shots *shots() { return &m_shots; }
    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    QVariantList cameras() const { return m_cameras; }
    QString camera() const { return m_camera; }
    void setCamera(const QString &name);
    QVariantMap current() const;
    QString state() const { return m_state; }
    QString stateText() const { return m_stateText; }
    QString sizeText() const;
    bool flip() const { return m_flip; }
    void setFlip(bool on);
    bool grid() const { return m_grid; }
    void setGrid(bool on);
    int timer() const { return m_timer; }
    void setTimer(int s);
    int countdown() const { return m_countdown; }
    double light() const { return m_light; }
    void setLight(double v);
    QString codec() const { return m_codec; }
    void setCodec(const QString &c);
    int filmHeight() const { return m_filmHeight; }
    void setFilmHeight(int h);
    QString microphone() const { return m_microphone; }
    void setMicrophone(const QString &m);
    bool sound() const { return m_sound; }
    void setSound(bool on);
    QStringList codecs() const;
    QVariantList microphones() const;
    QString photoText() const;
    QString filmText() const;
    QString soundText() const;
    bool recording() const { return m_filmer.running() || m_demoRec; }
    bool paused() const { return m_paused; }
    QString recTime() const;
    QString recSize() const;
    QVariantList levels() const { return m_levels; }
    QVariantMap code() const { return m_code; }
    QVariantList codeBox() const { return m_codeBox; }
    QString takeFor() const { return m_takeFor; }

    // The shutter: a photo (after the timer), or start/stop filming
    Q_INVOKABLE void shutter();
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void cancelTimer();
    Q_INVOKABLE void togglePause();
    // Codes
    Q_INVOKABLE void dismissCode();
    Q_INVOKABLE QString codeAction(const QString &action);
    Q_INVOKABLE void readPicture(const QString &pathOrUrl);
    // Shots and places
    Q_INVOKABLE QString openShot(const QString &path);
    Q_INVOKABLE QString showShot(const QString &path);
    Q_INVOKABLE QString openPrivacy();
    // Contacts' Take one: saves the picture, says where on stdout, and quits
    Q_INVOKABLE void takeAndHandOver();
    Q_INVOKABLE void cancelTake();
    // After "Don't allow" or the top bar's Stop: start the camera again (asks again where it asks)
    Q_INVOKABLE void tryAgain();

  signals:
    void modeChanged();
    void camerasChanged();
    void stateChanged();
    void settingsChanged();
    void countdownChanged();
    void recordingChanged();
    void recTick();
    void codeChanged();
    void flashed();
    // A shot was saved: {path, name, size ("1.9 MB"), video, url}
    void saved(const QVariantMap &shot);
    void message(const QString &text);

  private:
    CameraApp();
    void devicesChanged();
    void setState(const QString &state, const QString &text = QString());
    bool savePhoto(const QImage &picture, const QString &path, QString *error);
    void startFilming();
    void stopFilming();
    void scanForCodes();
    void restartScan();
    QImage pictureNow() const;
    QString cameraLabel() const;

    QVariantMap m_demo;
    bool m_demoRec = false;
    Shots m_shots;
    QSettings m_settings;
    QString m_mode = QStringLiteral("photo");
    QVariantList m_cameras;
    QString m_camera;
    QString m_state = QStringLiteral("starting");
    QString m_stateText;
    bool m_flip = true;
    bool m_flipSet = false;
    bool m_grid = false;
    int m_timer = 0;
    int m_countdown = 0;
    QTimer m_countdownTimer;
    double m_light = 0.6;
    QString m_codec = QStringLiteral("vp9");
    int m_filmHeight = 1080;
    QString m_microphone;
    bool m_sound = true;
    Filmer m_filmer;
    bool m_paused = false;
    QString m_filmPath;
    QTimer m_recTimer;
    QVariantList m_levels;
    QVariantMap m_code;
    QVariantList m_codeBox;
    QTimer m_scanTimer;
    bool m_scanning = false;
    QTimer m_startTimer;
    QString m_takeFor;
};
}
