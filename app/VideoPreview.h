#pragma once
// Video preview thumbnails for the seek bar.
//
// A separate libmpv handle (vo=null, paused) decodes one small frame for the requested time on a worker thread,
// so hovering the seek bar never touches the playback handle or interrupts playback. The frame is scaled and
// cached as a small JPEG in the user's cache folder; rapid hover requests are coalesced to the newest time.
#include <QObject>
#include <QString>

class VideoPreview : public QObject {
  Q_OBJECT

 public:
  explicit VideoPreview(QObject* parent = nullptr);
  ~VideoPreview() override;

  // Ask for a thumbnail at `seconds` of `path`. Repeated calls replace the pending request.
  void request(const QString& path, double seconds);
  // Stop holding the current file (called when the player closes or changes file).
  void unload();

 signals:
  // fileUrl is a file:// URL of the generated JPEG.
  void ready(double seconds, const QString& fileUrl);

 private:
  class Worker;
  Worker* worker_ = nullptr;
};
