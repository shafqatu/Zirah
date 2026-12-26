#include "videoview.h"

#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>

#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QTimer>
#include <cmath>

namespace Video
{
namespace
{
// mpv calls these from its own threads: the item is asked for a new frame on the GUI thread
void onUpdate(void *data)
{
    auto *target = static_cast<QPointer<QObject> *>(data);
    if (QObject *o = target->data()) QMetaObject::invokeMethod(o, "update", Qt::QueuedConnection);
}

void onFrame(void *data)
{
    auto *target = static_cast<QPointer<QObject> *>(data);
    if (QObject *o = target->data()) QMetaObject::invokeMethod(o, "frameReady", Qt::QueuedConnection);
}

void *glProc(void *, const char *name)
{
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    return ctx ? reinterpret_cast<void *>(ctx->getProcAddress(QByteArray(name))) : nullptr;
}

class GLRenderer : public QQuickFramebufferObject::Renderer
{
  public:
    explicit GLRenderer(VideoViewGL *item) : m_target(new QPointer<QObject>(item)) {}
    ~GLRenderer() override { freeContext(); delete m_target; }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        QOpenGLFramebufferObjectFormat format;
        format.setAttachment(QOpenGLFramebufferObject::NoAttachment);
        return new QOpenGLFramebufferObject(size, format);
    }

    void synchronize(QQuickFramebufferObject *item) override
    {
        auto *view = static_cast<VideoViewGL *>(item);
        m_wanted = view->owns();
        m_player = view->player();
        m_mpv = m_player ? m_player->handle() : nullptr;
    }

    void render() override
    {
        QOpenGLFramebufferObject *fbo = framebufferObject();
        if (!m_wanted || !m_mpv) {
            freeContext();
            clear(fbo);
            return;
        }
        if (!m_ctx) {
            mpv_opengl_init_params gl{glProc, nullptr};
            int advanced = 0;
            mpv_render_param params[] = {
                {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
                {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
                {MPV_RENDER_PARAM_ADVANCED_CONTROL, &advanced},
                {MPV_RENDER_PARAM_INVALID, nullptr}};
            if (mpv_render_context_create(&m_ctx, m_mpv, params) < 0) {
                // The other view hasn't let go yet: try again shortly
                m_ctx = nullptr;
                clear(fbo);
                if (QObject *o = m_target->data()) QMetaObject::invokeMethod(o, "retryLater", Qt::QueuedConnection);
                return;
            }
            mpv_render_context_set_update_callback(m_ctx, onUpdate, m_target);
            if (m_player) QMetaObject::invokeMethod(m_player.data(), "ensureVideo", Qt::QueuedConnection);
        }
        mpv_opengl_fbo target{int(fbo->handle()), fbo->width(), fbo->height(), 0};
        int flip = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &target},
            {MPV_RENDER_PARAM_FLIP_Y, &flip},
            {MPV_RENDER_PARAM_INVALID, nullptr}};
        mpv_render_context_render(m_ctx, params);
        QQuickOpenGLUtils::resetOpenGLState();
    }

  private:
    void clear(QOpenGLFramebufferObject *fbo)
    {
        if (!fbo) return;
        fbo->bind();
        if (QOpenGLContext *c = QOpenGLContext::currentContext()) {
            auto *f = c->functions();
            f->glClearColor(0, 0, 0, 1);
            f->glClear(GL_COLOR_BUFFER_BIT);
        }
        QQuickOpenGLUtils::resetOpenGLState();
    }
    void freeContext()
    {
        if (m_ctx) {
            mpv_render_context_free(m_ctx);
            m_ctx = nullptr;
        }
    }
    QPointer<QObject> *m_target;
    mpv_render_context *m_ctx = nullptr;
    mpv_handle *m_mpv = nullptr;
    QPointer<Player> m_player;
    bool m_wanted = false;
};
}

// ---- with a GPU ----------------------------------------------------------------------------------

VideoViewGL::VideoViewGL(QQuickItem *parent) : QQuickFramebufferObject(parent) {}

QQuickFramebufferObject::Renderer *VideoViewGL::createRenderer() const
{
    return new GLRenderer(const_cast<VideoViewGL *>(this));
}

void VideoViewGL::setPlayer(Player *p)
{
    if (m_player == p) return;
    if (m_player) disconnect(m_player, nullptr, this, nullptr);
    m_player = p;
    if (m_player) connect(m_player, &Player::drawerChanged, this, &QQuickItem::update);
    claim();
    emit playerChanged();
}

void VideoViewGL::setActive(bool on)
{
    if (m_active == on) return;
    if (!on && owns()) m_player->letGoOfVideo();   // (before its render context goes)
    m_active = on;
    claim();
    emit activeChanged();
}

void VideoViewGL::claim()
{
    if (m_player && m_active) m_player->setDrawer(this);
    update();
}

void VideoViewGL::retryLater()
{
    QTimer::singleShot(60, this, [this] { update(); });
}

// ---- without one ---------------------------------------------------------------------------------

VideoViewSW::VideoViewSW(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

VideoViewSW::~VideoViewSW()
{
    freeContext();
}

void VideoViewSW::setPlayer(Player *p)
{
    if (m_player == p) return;
    if (m_player) disconnect(m_player, nullptr, this, nullptr);
    freeContext();
    m_player = p;
    if (m_player) connect(m_player, &Player::drawerChanged, this, [this] {
        if (!owns()) freeContext();
        else makeContext();
        m_dirty = true;
        update();
    });
    claim();
    emit playerChanged();
}

void VideoViewSW::setActive(bool on)
{
    if (m_active == on) return;
    if (!on && owns()) m_player->letGoOfVideo();   // (before its render context goes)
    m_active = on;
    if (!on) freeContext();
    claim();
    emit activeChanged();
}

void VideoViewSW::claim()
{
    if (m_player && m_active) m_player->setDrawer(this);
    makeContext();
    m_dirty = true;
    update();
}

void VideoViewSW::makeContext()
{
    if (m_ctx || !owns() || !m_player->handle()) return;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_SW)},
        {MPV_RENDER_PARAM_INVALID, nullptr}};
    if (mpv_render_context_create(&m_ctx, m_player->handle(), params) < 0) {
        // The other view hasn't let go yet
        m_ctx = nullptr;
        QTimer::singleShot(60, this, [this] { makeContext(); update(); });
        return;
    }
    m_cbTarget = new QPointer<QObject>(this);
    mpv_render_context_set_update_callback(m_ctx, onFrame, m_cbTarget);
    m_dirty = true;
    m_player->ensureVideo();
}

void VideoViewSW::freeContext()
{
    if (m_ctx) {
        mpv_render_context_free(m_ctx);
        m_ctx = nullptr;
    }
    delete m_cbTarget;
    m_cbTarget = nullptr;
}

void VideoViewSW::frameReady()
{
    m_dirty = true;
    update();
}

void VideoViewSW::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        m_dirty = true;
        update();
    }
}

QSGNode *VideoViewSW::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (width() < 2 || height() < 2 || !window()) { delete node; return nullptr; }
    const qreal dpr = window()->effectiveDevicePixelRatio();
    const int w = std::max(2, int(std::ceil(width() * dpr)));
    const int h = std::max(2, int(std::ceil(height() * dpr)));
    bool fresh = false;
    if (m_ctx) {
        const uint64_t flags = mpv_render_context_update(m_ctx);
        if ((flags & MPV_RENDER_UPDATE_FRAME) || m_dirty || m_image.size() != QSize(w, h)) {
            if (m_image.size() != QSize(w, h)) m_image = QImage(w, h, QImage::Format_RGB32);
            int size[2] = {w, h};
            size_t stride = size_t(m_image.bytesPerLine());
            mpv_render_param params[] = {
                {MPV_RENDER_PARAM_SW_SIZE, size},
                {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("bgr0")},
                {MPV_RENDER_PARAM_SW_STRIDE, &stride},
                {MPV_RENDER_PARAM_SW_POINTER, m_image.bits()},
                {MPV_RENDER_PARAM_INVALID, nullptr}};
            mpv_render_context_render(m_ctx, params);
            // mpv leaves the fourth byte at 0; Qt copies it as the alpha of
            // the window's buffer, and the compositor would blend the video
            // with what's behind the window
            for (int y = 0; y < m_image.height(); ++y) {
                auto *line = reinterpret_cast<quint32 *>(m_image.scanLine(y));
                for (int x = 0, n = m_image.width(); x < n; ++x) line[x] |= 0xff000000u;
            }
            fresh = true;

        }
    } else if (m_image.size() != QSize(w, h) || m_dirty) {
        m_image = QImage(w, h, QImage::Format_RGB32);
        m_image.fill(Qt::black);
        fresh = true;
    }
    m_dirty = false;
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        fresh = true;
    }
    if (fresh || !node->texture()) {
        QImage shown = m_image;
        shown.setDevicePixelRatio(dpr);
        node->setTexture(window()->createTextureFromImage(shown));
    }
    node->setRect(QRectF(0, 0, m_image.width() / dpr, m_image.height() / dpr));
    node->setFiltering(QSGTexture::Linear);
    return node;
}
}
