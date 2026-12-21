#include "filmer.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include <QFile>
#include <QFileInfo>

#include <ctime>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace Cam
{
namespace
{
QString avError(int rc)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(rc, buf, sizeof buf);
    return QString::fromUtf8(buf);
}

const AVCodec *videoEncoder(const QString &codec)
{
    if (codec == QLatin1String("av1")) {
        for (const char *name : {"libsvtav1", "libaom-av1"})
            if (const AVCodec *c = avcodec_find_encoder_by_name(name)) return c;
        return nullptr;
    }
    return avcodec_find_encoder_by_name("libvpx-vp9");
}
}

struct Filmer::Impl
{
    FilmSettings settings;
    AVFormatContext *fmt = nullptr;
    AVCodecContext *venc = nullptr, *aenc = nullptr;
    AVStream *vst = nullptr, *ast = nullptr;
    SwsContext *sws = nullptr;
    AVFrame *vframe = nullptr, *aframe = nullptr;
    AVAudioFifo *fifo = nullptr;
    AVPacket *pkt = nullptr;
    int width = 0, height = 0;
    qint64 audioPts = 0;
    qint64 lastVideoPts = -1;

    // The queue
    std::mutex mutex;
    std::condition_variable wake;
    struct Picture { QImage image; qint64 usec; };
    std::deque<Picture> pictures;
    std::vector<float> sound;    // waiting for the thread
    bool ending = false;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> paused{false};
    qint64 startUsec = -1;       // the first picture's time
    qint64 pausedUsec = 0;       // time left out
    qint64 pauseStart = -1;
    std::atomic<qint64> written{0};
    std::atomic<qint64> filmedMs{0};
    QImage poster;
    QString error;
    bool soundStarted = false;

    void free()
    {
        if (sws) sws_freeContext(sws);
        sws = nullptr;
        if (venc) avcodec_free_context(&venc);
        if (aenc) avcodec_free_context(&aenc);
        if (vframe) av_frame_free(&vframe);
        if (aframe) av_frame_free(&aframe);
        if (fifo) av_audio_fifo_free(fifo);
        fifo = nullptr;
        if (pkt) av_packet_free(&pkt);
        if (fmt) {
            if (fmt->pb) avio_closep(&fmt->pb);
            avformat_free_context(fmt);
            fmt = nullptr;
        }
        vst = ast = nullptr;
    }

    bool drain(AVCodecContext *enc, AVStream *st)
    {
        for (;;) {
            const int rc = avcodec_receive_packet(enc, pkt);
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) return true;
            if (rc < 0) { error = avError(rc); return false; }
            av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
            pkt->stream_index = st->index;
            const int w = av_interleaved_write_frame(fmt, pkt);
            if (w < 0) { error = avError(w); return false; }
            if (fmt->pb) written = avio_tell(fmt->pb);
        }
    }

    // On the worker: opens the encoders once the first picture tells the size
    bool open(const QImage &first)
    {
        height = std::min(first.height(), settings.maxHeight);
        width = int(qRound(double(first.width()) * height / std::max(1, first.height())));
        width &= ~1;
        height &= ~1;
        const AVCodec *vc = videoEncoder(settings.codec);
        if (!vc) { error = QObject::tr("This computer can't make %1 films.").arg(settings.codec.toUpper()); return false; }
        venc = avcodec_alloc_context3(vc);
        venc->width = width;
        venc->height = height;
        venc->pix_fmt = AV_PIX_FMT_YUV420P;
        venc->time_base = AVRational{1, 1000};
        venc->framerate = AVRational{30, 1};
        venc->gop_size = 60;
        venc->thread_count = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
        // About 25 MB a minute at 1080p (VP9); AV1 makes smaller files for the same picture
        const double perPixel = settings.codec == QLatin1String("av1") ? 0.9 : 1.6;
        venc->bit_rate = int64_t(double(width) * height * perPixel);
        if (fmt->oformat->flags & AVFMT_GLOBALHEADER) venc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        AVDictionary *opts = nullptr;
        if (qstrcmp(vc->name, "libvpx-vp9") == 0) {
            av_dict_set(&opts, "deadline", "realtime", 0);
            av_dict_set(&opts, "cpu-used", "8", 0);
            av_dict_set(&opts, "row-mt", "1", 0);
            av_dict_set(&opts, "lag-in-frames", "0", 0);
        } else if (qstrcmp(vc->name, "libsvtav1") == 0) {
            av_dict_set(&opts, "preset", "10", 0);
        } else {
            av_dict_set(&opts, "usage", "realtime", 0);
            av_dict_set(&opts, "cpu-used", "8", 0);
            av_dict_set(&opts, "row-mt", "1", 0);
        }
        int rc = avcodec_open2(venc, vc, &opts);
        av_dict_free(&opts);
        if (rc < 0) { error = QObject::tr("The film encoder didn't start (%1).").arg(avError(rc)); return false; }
        vst = avformat_new_stream(fmt, nullptr);
        avcodec_parameters_from_context(vst->codecpar, venc);
        vst->time_base = AVRational{1, 1000};
        vframe = av_frame_alloc();
        vframe->format = AV_PIX_FMT_YUV420P;
        vframe->width = width;
        vframe->height = height;
        av_frame_get_buffer(vframe, 0);
        sws = sws_getContext(first.width(), first.height(), AV_PIX_FMT_BGRA, width, height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);

        if (settings.sound) {
            const AVCodec *ac = avcodec_find_encoder_by_name("libopus");
            if (!ac) ac = avcodec_find_encoder(AV_CODEC_ID_OPUS);
            if (ac) {
                aenc = avcodec_alloc_context3(ac);
                aenc->sample_rate = 48000;
                av_channel_layout_default(&aenc->ch_layout, 2);
                aenc->sample_fmt = AV_SAMPLE_FMT_FLT;
                if (ac->sample_fmts) {
                    bool flt = false;
                    for (const AVSampleFormat *f = ac->sample_fmts; *f != AV_SAMPLE_FMT_NONE; ++f) flt |= *f == AV_SAMPLE_FMT_FLT;
                    if (!flt) aenc->sample_fmt = ac->sample_fmts[0];
                }
                aenc->bit_rate = 128000;
                aenc->time_base = AVRational{1, 48000};
                if (fmt->oformat->flags & AVFMT_GLOBALHEADER) aenc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
                if (aenc->sample_fmt != AV_SAMPLE_FMT_FLT || avcodec_open2(aenc, ac, nullptr) < 0) {
                    avcodec_free_context(&aenc);
                } else {
                    ast = avformat_new_stream(fmt, nullptr);
                    avcodec_parameters_from_context(ast->codecpar, aenc);
                    ast->time_base = AVRational{1, 48000};
                    fifo = av_audio_fifo_alloc(AV_SAMPLE_FMT_FLT, 2, 48000);
                    aframe = av_frame_alloc();
                }
            }
        }
        rc = avio_open(&fmt->pb, settings.path.toLocal8Bit().constData(), AVIO_FLAG_WRITE);
        if (rc < 0) { error = QObject::tr("The film couldn't be saved (%1).").arg(avError(rc)); return false; }
        av_dict_set(&fmt->metadata, "encoder", "Zirah Camera", 0);
        rc = avformat_write_header(fmt, nullptr);
        if (rc < 0) { error = QObject::tr("The film couldn't be started (%1).").arg(avError(rc)); return false; }
        return true;
    }

    bool encodePicture(const Picture &p)
    {
        if (!venc) {
            if (!open(p.image)) return false;
            poster = p.image;
        }
        if (av_frame_make_writable(vframe) < 0) return false;
        const uint8_t *src[4] = {p.image.constBits(), nullptr, nullptr, nullptr};
        const int stride[4] = {int(p.image.bytesPerLine()), 0, 0, 0};
        if (p.image.width() * height != p.image.height() * width && p.image.size() != poster.size()) {
            // The camera changed its size mid-film: start the scaler again
            sws_freeContext(sws);
            sws = sws_getContext(p.image.width(), p.image.height(), AV_PIX_FMT_BGRA, width, height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
            poster = p.image;
        }
        sws_scale(sws, src, stride, 0, p.image.height(), vframe->data, vframe->linesize);
        qint64 pts = p.usec / 1000;
        if (pts <= lastVideoPts) pts = lastVideoPts + 1;
        lastVideoPts = pts;
        vframe->pts = pts;
        filmedMs = pts;
        const int rc = avcodec_send_frame(venc, vframe);
        if (rc < 0) { error = avError(rc); return false; }
        return drain(venc, vst);
    }

    bool encodeSound(bool flush)
    {
        if (!aenc || !fifo) return true;
        const int n = aenc->frame_size > 0 ? aenc->frame_size : 960;
        while (av_audio_fifo_size(fifo) >= n || (flush && av_audio_fifo_size(fifo) > 0)) {
            av_frame_unref(aframe);
            aframe->nb_samples = n;
            aframe->format = AV_SAMPLE_FMT_FLT;
            aframe->sample_rate = 48000;
            av_channel_layout_copy(&aframe->ch_layout, &aenc->ch_layout);
            if (av_frame_get_buffer(aframe, 0) < 0) return false;
            const int got = av_audio_fifo_read(fifo, reinterpret_cast<void **>(aframe->data), n);
            if (got < n) memset(aframe->data[0] + size_t(got) * 2 * sizeof(float), 0, size_t(n - got) * 2 * sizeof(float));
            aframe->pts = audioPts;
            audioPts += n;
            if (avcodec_send_frame(aenc, aframe) < 0) return false;
            if (!drain(aenc, ast)) return false;
        }
        return true;
    }

    void run()
    {
        for (;;) {
            std::deque<Picture> todo;
            std::vector<float> snd;
            bool end = false;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return ending || !pictures.empty() || !sound.empty(); });
                todo.swap(pictures);
                snd.swap(sound);
                end = ending;
            }
            bool ok = true;
            for (const Picture &p : todo)
                if (ok) ok = encodePicture(p);
            if (ok && !snd.empty() && fifo && vst) {
                void *planes[1] = {snd.data()};
                av_audio_fifo_write(fifo, planes, int(snd.size() / 2));
                ok = encodeSound(false);
            }
            if (!ok) {
                running = false;
                return;
            }
            if (end) return;
        }
    }
};

Filmer::Filmer(QObject *parent) : QObject(parent), d(std::make_unique<Impl>()) {}

Filmer::~Filmer()
{
    if (running()) stop();
    d->free();
}

QStringList Filmer::codecs()
{
    QStringList out;
    if (videoEncoder(QStringLiteral("vp9"))) out << QStringLiteral("vp9");
    if (videoEncoder(QStringLiteral("av1"))) out << QStringLiteral("av1");
    return out;
}

bool Filmer::start(const FilmSettings &settings, QString *error)
{
    if (running()) stop();
    d->free();
    d->settings = settings;
    d->error.clear();
    d->written = 0;
    d->filmedMs = 0;
    d->audioPts = 0;
    d->lastVideoPts = -1;
    d->startUsec = -1;
    d->pausedUsec = 0;
    d->pauseStart = -1;
    d->paused = false;
    d->ending = false;
    d->soundStarted = false;
    d->pictures.clear();
    d->sound.clear();
    d->poster = QImage();
    if (avformat_alloc_output_context2(&d->fmt, nullptr, "webm", settings.path.toLocal8Bit().constData()) < 0 || !d->fmt) {
        if (error) *error = tr("This computer can't write WebM films.");
        return false;
    }
    if (!videoEncoder(settings.codec)) {
        if (error) *error = tr("This computer can't make %1 films.").arg(settings.codec.toUpper());
        d->free();
        return false;
    }
    d->pkt = av_packet_alloc();
    d->running = true;
    d->worker = std::thread([this] { d->run(); });
    return true;
}

void Filmer::addPicture(const QImage &picture, qint64 usec)
{
    if (!d->running || d->paused) return;
    std::lock_guard<std::mutex> g(d->mutex);
    if (d->ending) return;
    if (d->startUsec < 0) d->startUsec = usec;
    // Too far behind: this picture is left out
    if (d->pictures.size() >= 6) return;
    d->pictures.push_back({picture, usec - d->startUsec - d->pausedUsec});
    d->wake.notify_one();
}

void Filmer::addSound(const float *samples, int frames)
{
    if (!d->running || d->paused) return;
    std::lock_guard<std::mutex> g(d->mutex);
    // Sound starts with the first picture, so the two line up
    if (d->ending || d->startUsec < 0) return;
    d->sound.insert(d->sound.end(), samples, samples + size_t(frames) * 2);
    d->wake.notify_one();
}

void Filmer::setPaused(bool paused)
{
    std::lock_guard<std::mutex> g(d->mutex);
    if (paused == d->paused) return;
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const qint64 now = qint64(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
    if (paused) d->pauseStart = now;
    else if (d->pauseStart >= 0 && d->startUsec >= 0) d->pausedUsec += now - d->pauseStart;
    d->paused = paused;
}

double Filmer::stop(QString *error)
{
    if (!d->worker.joinable()) return 0;
    {
        std::lock_guard<std::mutex> g(d->mutex);
        d->ending = true;
        d->wake.notify_one();
    }
    d->worker.join();
    bool ok = d->running && d->venc;
    if (ok) {
        ok = d->encodeSound(true);
        if (ok && avcodec_send_frame(d->venc, nullptr) >= 0) ok = d->drain(d->venc, d->vst);
        if (ok && d->aenc && avcodec_send_frame(d->aenc, nullptr) >= 0) ok = d->drain(d->aenc, d->ast);
        if (ok) ok = av_write_trailer(d->fmt) >= 0;
        if (d->fmt && d->fmt->pb) d->written = avio_tell(d->fmt->pb);
    } else if (d->error.isEmpty()) {
        d->error = tr("No pictures came from the camera.");
    }
    d->running = false;
    const double secs = ok ? d->filmedMs / 1000.0 : 0.0;
    if (!ok && error) *error = d->error;
    d->free();
    if (!ok) QFile::remove(d->settings.path);
    return ok ? std::max(secs, 0.001) : 0.0;
}

bool Filmer::running() const { return d->running; }
qint64 Filmer::bytes() const { return d->written; }
double Filmer::seconds() const { return d->filmedMs / 1000.0; }
QImage Filmer::poster() const { return d->poster; }
}
