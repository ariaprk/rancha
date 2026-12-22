#pragma once
// VIDEO SURFACE: draws libmpv's output through the mpv render API into a Qt Quick FBO item.
#include <QQuickFramebufferObject>
#include <QtQml/qqmlregistration.h>

class VideoPlayer;

class VideoSurface : public QQuickFramebufferObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(VideoPlayer* player READ player WRITE setPlayer NOTIFY playerChanged)

 public:
  explicit VideoSurface(QQuickItem* parent = nullptr);

  VideoPlayer* player() const { return player_; }
  void setPlayer(VideoPlayer* player);

  Renderer* createRenderer() const override;

 signals:
  void playerChanged();

 private:
  VideoPlayer* player_ = nullptr;
};
