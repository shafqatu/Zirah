#pragma once
// How a recording is stored. The person's rule for this app: "store as much as
// possible using less storage", so the default is Voice (Opus, mono, 24 kbit/s,
// silence costing almost nothing), and the bigger formats are there for music,
// for editing without loss, and for old devices.
//
//   voice     Opus mono 24 kbit/s VBR, VOIP mode, voice signal, DTX     (default)
//   smallest  Opus mono 12 kbit/s, the same otherwise
//   music     Opus stereo 96 kbit/s, audio mode
//   lossless  FLAC level 8 (24-bit when the source gives more than 16)
//   m4a-voice AAC-LC in MP4, mono 48 kbit/s, for old devices (Voice and Smallest as M4A)
//   m4a       AAC-LC in MP4, 64 kbit/s a channel, for old devices (Music as M4A)
//   wav       PCM 16/24-bit, for old devices and other editors (RF64 when large)
//
// The MB-an-hour figures are what the self-test measured on a speech-like
// signal with pauses and a music-like one (zirah-recorder --selftest).
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QVariantList>

namespace Rec
{
struct Preset
{
    enum Codec { Opus, Flac, Aac, Pcm };
    QString id;
    QString name;        // "Voice"
    QString detail;      // "Opus · mono · 24 kbit/s"
    QString extension;   // "opus"
    Codec codec = Opus;
    int channels = 1;    // 0: the source's own (one or two)
    int bitrate = 0;     // bits a second (Opus, AAC; AAC's is per channel); 0 for lossless
    bool voice = false;  // Opus: VOIP mode and the voice signal hint
    bool oldDevices = false;
    double speechMBh = 0;   // measured MB an hour: speech with pauses (mono source)
    double musicMBh = 0;    //                       music (stereo source)
    bool lossless() const { return codec == Flac || codec == Pcm; }
    // Trims and cuts copy packets (no re-encoding) for the lossy formats
    bool cutsByCopy() const { return codec == Opus || codec == Aac; }
    // What the preset is for decides the figure shown first
    double typicalMBh() const { return voice ? speechMBh : musicMBh; }
};

const QList<Preset> &presets();
const Preset *presetById(const QString &id);
const Preset &defaultPreset();
// The preset for a quality (voice, smallest, music, lossless) and a file kind
// (opus, m4a, flac, wav), as the Quality panel offers them
const Preset &presetFor(const QString &quality, const QString &kind);
// The preset a file was most likely made with (for re-encoding after noise
// reduction when the index doesn't say): codec, channels and bitrate
const Preset &presetForStream(const QString &codec, int channels, qint64 bitrate);

/**
 * The presets for QML, with what each costs and how many hours fit on the
 * disk that holds ~/Music/Recordings.
 */
class Presets : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Presets)
    QML_SINGLETON
    // [{id, name, detail, extension, lossless, oldDevices, mbPerHour, speechMBh, musicMBh, hoursLeft}]
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    Q_PROPERTY(qint64 freeBytes READ freeBytes NOTIFY changed)
    Q_PROPERTY(QString freeText READ freeText NOTIFY changed)

  public:
    static Presets *instance();
    static Presets *create(QQmlEngine *, QJSEngine *);

    QVariantList list() const;
    qint64 freeBytes() const { return m_free; }
    QString freeText() const;

    // MB an hour for this preset; channels 1 or 2 matter for the lossless ones
    Q_INVOKABLE double mbPerHour(const QString &id, int channels = 0) const;
    // Hours that still fit on the disk, at that rate
    Q_INVOKABLE double hoursLeft(const QString &id, int channels = 0) const;
    // "About 9 MB an hour · 2,300 hours left"
    Q_INVOKABLE QString estimateText(const QString &id, int channels = 0) const;
    Q_INVOKABLE void refresh();   // the disk's free space again

  signals:
    void changed();

  private:
    explicit Presets(QObject *parent = nullptr);
    qint64 m_free = 0;
};
}
