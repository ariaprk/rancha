#include "VideoSurface.h"

#include <QByteArray>
#include <QDebug>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>

#include <cstdint>

#include "VideoPlayer.h"

#if RANCHA_HAVE_MPV
#include <mpv/render.h>
#include <mpv/render_gl.h>
#endif

namespace {

#if RANCHA_HAVE_MPV
void* mpvGetProcAddress(void*, const char* name) {
  QOpenGLContext* context = QOpenGLContext::currentContext();
  if (!context || !name) return nullptr;
  return reinterpret_cast<void*>(context->getProcAddress(QByteArray(name)));
}
#endif

class SurfaceRenderer final : public QQuickFramebufferObject::Renderer {
 public:
  explicit SurfaceRenderer(mpv_handle* handle) : mpv_(handle) {}
  ~SurfaceRenderer() override {
#if RANCHA_HAVE_MPV
    if (context_) {
      mpv_render_context_set_update_callback(context_, nullptr, nullptr);
      mpv_render_context_free(context_);
      context_ = nullptr;
      VideoPlayer::renderContextDead();
    }
#endif
  }

  void synchronize(QQuickFramebufferObject* item) override {
    auto* surface = static_cast<VideoSurface*>(item);
    VideoPlayer* player = surface ? surface->player() : nullptr;
    if (!player) player = VideoPlayer::instance();
#if RANCHA_HAVE_MPV
    if (player && player->handle()) mpv_ = player->handle();
#else
    (void)player;
#endif
  }

  QOpenGLFramebufferObject* createFramebufferObject(const QSize& size) override {
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::NoAttachment);
    return new QOpenGLFramebufferObject(size, format);
  }

  void render() override {
    QOpenGLFramebufferObject* target = framebufferObject();
    if (!target) return;
    QOpenGLContext* glContext = QOpenGLContext::currentContext();
    if (!glContext) return;
    QOpenGLFunctions* gl = glContext->functions();
    gl->glViewport(0, 0, target->width(), target->height());
    gl->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
#if RANCHA_HAVE_MPV
    if (!context_ && mpv_) createContext();
    if (!context_) return;
    mpv_render_context_update(context_);
    mpv_opengl_fbo fbo{static_cast<int>(target->handle()), target->width(), target->height(), 0};
    int flipY = 0;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &fbo},
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    mpv_render_context_render(context_, params);
    mpv_render_context_report_swap(context_);
#endif
  }

 private:
#if RANCHA_HAVE_MPV
  void createContext() {
    if (!mpv_) return;
    mpv_opengl_init_params init{mpvGetProcAddress, nullptr};
    int advancedControl = 1;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &init},
        {MPV_RENDER_PARAM_ADVANCED_CONTROL, &advancedControl},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    int rc = mpv_render_context_create(&context_, mpv_, params);
    if (rc < 0) {
      qWarning("VideoSurface: mpv_render_context_create failed: %s (%d)", mpv_error_string(rc), rc);
      context_ = nullptr;
      return;
    }
    VideoPlayer::renderContextAlive();
    mpv_render_context_set_update_callback(
        context_, [](void*) { VideoPlayer::requestFrame(); }, nullptr);
  }
#endif

  mpv_handle* mpv_ = nullptr;
#if RANCHA_HAVE_MPV
  mpv_render_context* context_ = nullptr;
#endif
};

}  // namespace

VideoSurface::VideoSurface(QQuickItem* parent) : QQuickFramebufferObject(parent) {
  setFlag(ItemHasContents, true);
  setMirrorVertically(false);
  setTextureFollowsItemSize(true);
}

void VideoSurface::setPlayer(VideoPlayer* player) {
  if (player_ == player) return;
  if (player_) disconnect(player_, nullptr, this, nullptr);
  player_ = player;
  if (player_) connect(player_, &VideoPlayer::frameReady, this, [this] { update(); }, Qt::DirectConnection);
  emit playerChanged();
  update();
}

QQuickFramebufferObject::Renderer* VideoSurface::createRenderer() const {
  mpv_handle* h = player_ ? player_->handle() : (VideoPlayer::instance() ? VideoPlayer::instance()->handle() : nullptr);
  return new SurfaceRenderer(h);
}
