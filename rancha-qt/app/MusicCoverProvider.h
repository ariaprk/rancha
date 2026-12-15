#pragma once
// "image://rancha-songcover/<url-encoded file path>[#version]": the picture embedded in a song file (R11), read with
// TagLib on Qt's image thread. The now-playing pane, the queue, the song list and the tag editor use it. A song
// without a picture gives an empty image (QML then shows its placeholder). Append "#<n>" to read the file again
// after its cover was changed (MusicPlayer.coverVersion).
#include <QQuickImageProvider>

class MusicCoverProvider : public QQuickImageProvider {
 public:
  MusicCoverProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
