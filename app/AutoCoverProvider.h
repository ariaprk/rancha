#pragma once
#include <QQuickImageProvider>
#include <QString>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>
#include "rancha/auto_covers.h"
#include "rancha/item.h"

// Automatic covers (R8, port of autoCovers.ts and the renderer's cover queue): a comic, manga or PDF without a
// chosen cover shows its first page; a movie, series or anime episode shows a frame of the video. The picture is made
// once (scaled to at most 600 x 900, JPEG) and kept in the "cover-cache" folder under the name the core gives it
// (rancha/auto_covers.h), so it is made again only when the book/video file changes. A file whose picture cannot be
// read is remembered and not tried again until the app restarts.
//
// QML asks for "image://rancha-autocover/<name>/<target>" (urlFor), with the target in base64url so any path
// fits in a URL. Loading runs off the GUI thread (Qt's image loading threads are the queue).
class AutoCoverProvider : public QQuickImageProvider {
 public:
  AutoCoverProvider();
  QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

  /// The cover URL for an item that wants an automatic cover, "" when it does not (or the book is missing).
  static QString urlFor(const rancha::Item& item);
  /// Deletes cached covers of items that no longer exist. Returns how many files were removed.
  static int sweep(const std::vector<std::string>& itemIds);

 private:
  QImage make(const std::string& name, const std::string& target);

  std::unique_ptr<rancha::AutoCoverStore> store_;  // null when the folder could not be made
  std::mutex mutex_;                               // guards failed_ (requests come from several threads)
  std::unordered_set<std::string> failed_;
};
