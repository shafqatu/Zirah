#pragma once
// Notes' side of zirah-notes-pictures (pictures/main.cpp): the helper that
// turns a note's pictures into plain pixels behind walls. One helper for
// pictures on this computer (no network) and one for pictures on the
// internet; each starts when first needed and stays while the window is open.
#include <QHash>
#include <QImage>
#include <QObject>
#include <QUrl>

class QProcess;

class PictureHelper : public QObject
{
    Q_OBJECT
  public:
    explicit PictureHelper(bool web, QObject *parent = nullptr);
    ~PictureHelper() override;

    /** A picture file's bytes (at most 25 MB). */
    void requestBytes(int id, const QByteArray &bytes);
    /** A picture on the internet (--web only). */
    void requestUrl(int id, const QUrl &url);

  signals:
    /** The picture's pixels, or a null image and why ("toobig", "failed", "offline"). */
    void done(int id, const QImage &image, const QString &error);

  private:
    bool ensureStarted();
    void readOutput();
    void stopped();

    bool m_web;
    QProcess *m_proc = nullptr;
    QByteArray m_buffer;
    int m_headerId = -1;
    qint64 m_need = -1;
    int m_w = 0, m_h = 0;
    qreal m_dpr = 1;
    QList<int> m_inFlight;
    int m_starts = 0;
};
