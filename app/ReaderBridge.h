#pragma once
// READER BRIDGE (R6): opens a comic/manga/PDF item for the QML reader and keeps the open book
// ready. Port of the Electron app's src/main/reader/readerSessions.ts + readerService.ts, with
// the page pictures handed to QML through the "rancha-pages" image provider (PageImageProvider).
//
// Owned by LibraryModel (like FolderImport/BackupBridge), because opening a book needs the real
// ItemRepository (saved reading position, chapter conversion). The interface never learns the
// file's real path: QML asks for "page N" of the open book, not for a file.
#include <QImage>
#include <QCache>
#include <QSet>
#include <QObject>
#include <QSize>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "rancha/item.h"
#include "rancha/item_repository.h"
#include "rancha/page_source.h"

class QPdfDocument;

class ReaderBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Owned by LibraryModel; use LibraryModel.reader")

  Q_PROPERTY(bool active READ active NOTIFY changed)  // a book is open (or being opened)
  Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)  // the current book is still loading
  Q_PROPERTY(QString itemId READ itemId NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  Q_PROPERTY(QString format READ format NOTIFY changed)  // "images" | "pdf"
  Q_PROPERTY(int pageCount READ pageCount NOTIFY changed)
  Q_PROPERTY(int startPage READ startPage NOTIFY changed)  // where reading stopped (0-based)
  Q_PROPERTY(QString direction READ direction WRITE setDirection NOTIFY directionChanged)  // ltr | rtl
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QVariantList chapters READ chapters NOTIFY changed)  // [{name, start, count}]
  Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY bookmarksChanged)  // page indexes
  Q_PROPERTY(int dimensionsVersion READ dimensionsVersion NOTIFY dimensionsChanged)
  Q_PROPERTY(int renderVersion READ renderVersion NOTIFY renderVersionChanged)
  Q_PROPERTY(quint64 serial READ serial NOTIFY changed)  // changes with every book open

 public:
  struct Hooks {
    std::function<std::optional<rancha::Item>(const std::string&)> item;
    std::function<std::optional<rancha::ReadingState>(const std::string&)> readingState;
    std::function<void(const std::string&, const rancha::ReadingState&)> saveReadingState;
    /// Turns a comic made of several chapter folders into a collection (core convertToChapters).
    std::function<void(const std::string&, const std::vector<rancha::Chapter>&, int, const std::string&,
                       const std::optional<std::string>&)>
        convertToChapters;
    /// Makes a cover picture (the first page of a chapter comic); none when covers are unavailable.
    std::function<std::optional<std::string>(const QImage&)> saveCover;
    /// Re-reads the library after a chapter conversion.
    std::function<void()> libraryChanged;
  };

  explicit ReaderBridge(Hooks hooks, QObject* parent = nullptr);
  ~ReaderBridge() override;

  bool active() const;
  bool loading() const { return loading_.load(); }
  QString itemId() const;
  QString title() const;
  QString format() const;
  int pageCount() const;
  int startPage() const;
  QString direction() const;
  void setDirection(const QString& value);
  QString error() const;
  QVariantList chapters() const;
  QVariantList bookmarks() const;
  int dimensionsVersion() const { return dimensionsVersion_.load(); }
  int renderVersion() const { return renderVersion_.load(); }
  quint64 serial() const { return serial_.load(); }

  /// Opens an item synchronously (used by tests and callers that can wait). Returns
  /// { status: "reader" | "chapters" | "missing" | "failed", ... }.
  Q_INVOKABLE QVariantMap open(const QString& itemId);
  /// Opens an item without blocking the UI: scanning the archive/folder, loading a PDF and
  /// reading the cover happen on worker threads. Returns the same immediate statuses; a book
  /// that is still loading reports { status: "reader", loading: true }. When the chapter
  /// conversion finishes, `converted` is emitted instead of opening a page view.
  Q_INVOKABLE QVariantMap openAsync(const QString& itemId);
  Q_INVOKABLE void close();
  Q_INVOKABLE void saveState(int page, int pageCount);

  Q_INVOKABLE void toggleBookmark(int page);
  Q_INVOKABLE void clearBookmarks();

  /// QML asks by page number only; `serial` in the URL keeps a new book from showing old pages.
  Q_INVOKABLE QString pageUrl(int index) const;
  Q_INVOKABLE QString thumbUrl(int index) const;

  // The page arithmetic from rancha::reader_math, so QML and C++ use the same tested rules.
  Q_INVOKABLE int spreadStart(int page, const QString& layout) const;
  Q_INVOKABLE QVariantList pagesInSpread(int start, int count, const QString& layout) const;
  Q_INVOKABLE int nextStart(int start, int count, const QString& layout) const;
  Q_INVOKABLE int prevStart(int start, const QString& layout) const;
  Q_INVOKABLE QString pageLabel(const QVariantList& shown, int count) const;
  Q_INVOKABLE int clampPage(int page, int count) const;
  /// True when the page picture is wider than it is tall (a double-page spread scan).
  Q_INVOKABLE bool pageIsWide(int index) const;

  /// For PageImageProvider. Thread-safe: comic pages are decoded on the calling loader thread
  /// and PDF pages are rendered on the bridge's dedicated PDF thread, without blocking the GUI.
  QImage pageImage(int index, const QSize& requested, bool thumb);
  bool pdfMode() const { return pdfMode_.load(); }

 signals:
  void changed();
  void loadingChanged();
  void directionChanged();
  void closed();  // LibraryModel refreshes the library (the last page marks a book as read)
  void openFailed(const QString& message);
  void converted(const QString& itemId, const QString& name);
  void bookmarksChanged();
  void dimensionsChanged();
  void renderVersionChanged();

 private:
  struct PdfWorker;
  struct LoadResult;
  void reset();
  void setError(const QString& text);
  void finishOpen(std::shared_ptr<void> result);
  void startDimensionPrefetch(const std::shared_ptr<rancha::PageSource>& source, quint64 generation);
  bool coverAlone() const;
  void loadBookmarks(const QString& itemId);
  void saveBookmarks();

  Hooks hooks_;
  mutable std::mutex mutex_;
  std::shared_ptr<rancha::PageSource> source_;
  std::unique_ptr<PdfWorker> pdfWorker_;
  mutable QCache<QString, QImage> pdfCache_;
  QSet<QString> pdfPending_;
  std::atomic<bool> pdfMode_{false};
  std::atomic<bool> loading_{false};
  std::vector<QSizeF> pdfSizes_;
  QString itemId_;
  QString title_;
  QString format_;
  QString direction_ = QStringLiteral("ltr");
  QString error_;
  int pageCount_ = 0;
  int startPage_ = 0;
  std::atomic<quint64> serial_{0};
  std::atomic<quint64> generation_{0};
  mutable std::map<int, bool> wideCache_;
  std::shared_ptr<std::atomic<bool>> dimsAlive_;
  QVariantList chapters_;
  QVariantList bookmarks_;
  std::atomic<int> dimensionsVersion_{0};
  std::atomic<int> renderVersion_{0};
};
