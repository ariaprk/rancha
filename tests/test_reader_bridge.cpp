// Tests for app/ReaderBridge.cpp: opening a folder of pictures / a CBZ / a PDF, remembering the
// reading position and direction, rendering pages, and turning a multi-folder comic into a
// collection. These need Qt (QImage, QPdfDocument, QPdfWriter), so they live in their own small
// executable that is only built when the Qt app is built.
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSize>
#include <QTemporaryDir>
#include <QVariantMap>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ReaderBridge.h"
#include "check.h"
#include "rancha/reader_math.h"

namespace {

rancha::Item readable(const std::string& id, const std::string& name, const std::string& target) {
  rancha::Item item;
  item.id = id;
  item.kind = rancha::ItemKind::Readable;
  item.name = name;
  item.target = target;
  return item;
}

bool writePng(const QString& path, const QColor& color) {
  QImage image(40, 60, QImage::Format_RGB32);
  image.fill(color);
  return image.save(path, "PNG");
}

QString pagePath(const QTemporaryDir& dir, const QString& name) {
  const QString path = dir.filePath(name);
  QDir().mkpath(QFileInfo(path).absolutePath());
  return path;
}

// A stand-in for the real library: the bridge only ever talks to it through ReaderBridge::Hooks.
struct FakeLibrary {
  std::map<std::string, rancha::Item> items;
  std::map<std::string, rancha::ReadingState> states;
  int saves = 0;
  rancha::ReadingState lastSave;
  int convertCalls = 0;
  std::vector<rancha::Chapter> chapters;
  int resume = -1;
  std::string resumeDirection;
  std::optional<std::string> keepCover;
  int coverCalls = 0;
  int libraryChangedCalls = 0;

  ReaderBridge::Hooks hooks() {
    ReaderBridge::Hooks hooks;
    hooks.item = [this](const std::string& id) -> std::optional<rancha::Item> {
      const auto found = items.find(id);
      if (found == items.end()) return std::nullopt;
      return found->second;
    };
    hooks.readingState = [this](const std::string& id) -> std::optional<rancha::ReadingState> {
      const auto found = states.find(id);
      if (found == states.end()) return std::nullopt;
      return found->second;
    };
    hooks.saveReadingState = [this](const std::string& id, const rancha::ReadingState& state) {
      ++saves;
      lastSave = state;
      states[id] = state;
    };
    hooks.convertToChapters = [this](const std::string&, const std::vector<rancha::Chapter>& list, int resumePage,
                                     const std::string& direction, const std::optional<std::string>& cover) {
      ++convertCalls;
      chapters = list;
      resume = resumePage;
      resumeDirection = direction;
      keepCover = cover;
    };
    hooks.saveCover = [this](const QImage& image) -> std::optional<std::string> {
      ++coverCalls;
      if (image.isNull()) return std::nullopt;
      return std::string("cover.jpg");
    };
    hooks.libraryChanged = [this] { ++libraryChangedCalls; };
    return hooks;
  }
};

void testFolderBook() {
  QTemporaryDir dir;
  CHECK(dir.isValid());
  CHECK(writePng(pagePath(dir, "p1.png"), Qt::red));
  CHECK(writePng(pagePath(dir, "p2.png"), Qt::green));
  CHECK(writePng(pagePath(dir, "p3.png"), Qt::blue));
  CHECK(writePng(pagePath(dir, "Thumbs.png"), Qt::gray));  // still a page: only names starting with '.'/thumbs.db are skipped

  FakeLibrary library;
  library.items["comic"] = readable("comic", "My Comic", dir.path().toStdString());
  ReaderBridge bridge(library.hooks());

  const QVariantMap opened = bridge.open("comic");
  CHECK(opened.value("status").toString() == "reader");
  CHECK(bridge.active());
  CHECK(bridge.itemId() == "comic");
  CHECK(bridge.title() == "My Comic");
  CHECK(bridge.format() == "images");
  CHECK(bridge.pageCount() == 4);
  CHECK(bridge.startPage() == 0);
  CHECK(bridge.error().isEmpty());

  // A real page comes out, and a thumbnail is smaller than the original.
  const QImage page = bridge.pageImage(0, QSize(), false);
  CHECK(!page.isNull());
  CHECK(page.width() == 40 && page.height() == 60);
  const QImage thumb = bridge.pageImage(1, QSize(), true);
  CHECK(!thumb.isNull());
  CHECK(thumb.width() * 60 == thumb.height() * 40);  // same 2:3 shape as the page
  CHECK(thumb.width() <= 320);
  CHECK(bridge.pageImage(99, QSize(), false).isNull());
  CHECK(bridge.pageImage(-1, QSize(), false).isNull());

  // Progress is saved through the library hook, and a reopened book starts there.
  const QString firstUrl = bridge.pageUrl(0);
  bridge.saveState(2, 4);
  CHECK(library.saves == 1);
  CHECK(library.lastSave.page == 2);
  CHECK(library.lastSave.pageCount == 4);

  bridge.close();
  CHECK(!bridge.active());
  CHECK(library.libraryChangedCalls == 0);  // LibraryModel refreshes on the closed() signal, not here

  const QVariantMap again = bridge.open("comic");
  CHECK(again.value("status").toString() == "reader");
  CHECK(bridge.startPage() == 2);
  CHECK(bridge.pageUrl(0) != firstUrl);  // the serial keeps QML's picture cache from reusing old pages
}

void testDirectionAndMath() {
  QTemporaryDir dir;
  CHECK(writePng(pagePath(dir, "1.png"), Qt::red));
  CHECK(writePng(pagePath(dir, "2.png"), Qt::green));
  CHECK(writePng(pagePath(dir, "3.png"), Qt::blue));
  CHECK(writePng(pagePath(dir, "4.png"), Qt::yellow));
  CHECK(writePng(pagePath(dir, "5.png"), Qt::cyan));

  FakeLibrary library;
  library.items["manga"] = readable("manga", "Manga", dir.path().toStdString());
  library.states["manga"] = rancha::ReadingState{1, 5, "rtl"};
  ReaderBridge bridge(library.hooks());

  CHECK(bridge.open("manga").value("status").toString() == "reader");
  CHECK(bridge.direction() == "rtl");
  CHECK(bridge.startPage() == 1);

  int directionSignals = 0;
  QObject::connect(&bridge, &ReaderBridge::directionChanged, [&] { ++directionSignals; });
  bridge.setDirection("ltr");
  CHECK(bridge.direction() == "ltr");
  CHECK(directionSignals == 1);
  bridge.setDirection("ltr");  // unchanged: no second signal
  CHECK(directionSignals == 1);
  bridge.saveState(0, 5);
  CHECK(library.lastSave.direction == "ltr");

  // The bridge exposes the same tested arithmetic the QML uses.
  CHECK(bridge.spreadStart(1, "double") == 1);
  CHECK(bridge.spreadStart(2, "double") == 1);
  CHECK(bridge.spreadStart(3, "single") == 3);
  const QVariantList pair = bridge.pagesInSpread(1, 5, "double");
  CHECK(pair.size() == 2 && pair[0].toInt() == 1 && pair[1].toInt() == 2);
  CHECK(bridge.nextStart(1, 5, "double") == 3);
  CHECK(bridge.prevStart(3, "double") == 1);
  CHECK(bridge.pageLabel(pair, 5) == QString::fromStdString(rancha::pageLabel({1, 2}, 5)));
  CHECK(bridge.clampPage(99, 5) == 4);
  CHECK(bridge.clampPage(-3, 5) == 0);
}

void testChapterArchive() {
  // pages.zip has loose pages plus a "Chapter 2" folder, so opening it converts it into a
  // collection. The bridge reports that instead of opening a book.
  FakeLibrary library;
  library.items["zip"] = readable("zip", "Zip Comic", (std::filesystem::path(RANCHA_TEST_FIXTURES_DIR) / "pages.zip").string());
  ReaderBridge bridge(library.hooks());

  const QVariantMap opened = bridge.open("zip");
  CHECK(opened.value("status").toString() == "chapters");
  CHECK(!bridge.active());
  CHECK(library.convertCalls == 1);
  CHECK(library.chapters.size() == 2);
  CHECK(library.resume == 0);
  CHECK(!library.resumeDirection.empty());
  CHECK(library.libraryChangedCalls == 1);
  // The first page of pages.zip is fake JPEG bytes, so no cover can be made here.
  CHECK(!library.keepCover.has_value());
}

void testChapterFolder() {
  QTemporaryDir dir;
  CHECK(writePng(pagePath(dir, "Chapter 1/p1.png"), Qt::red));
  CHECK(writePng(pagePath(dir, "Chapter 2/p1.png"), Qt::blue));

  FakeLibrary library;
  library.items["folder"] = readable("folder", "Folder Comic", dir.path().toStdString());
  library.states["folder"] = rancha::ReadingState{1, 2, "rtl"};  // stopped inside chapter 2
  ReaderBridge bridge(library.hooks());

  CHECK(bridge.open("folder").value("status").toString() == "chapters");
  CHECK(library.convertCalls == 1);
  CHECK(library.chapters.size() == 2);
  CHECK(library.chapters[0].name == "Chapter 1");
  CHECK(library.chapters[0].count == 1);
  CHECK(library.chapters[1].name == "Chapter 2");
  CHECK(library.resume == 1);
  CHECK(library.resumeDirection == "rtl");
  CHECK(library.keepCover.has_value());
  CHECK(library.coverCalls == 1);
  CHECK(library.libraryChangedCalls == 1);
  CHECK(!bridge.active());
}

void testPdfBook() {
  QTemporaryDir dir;
  const QString path = dir.filePath("book.pdf");
  {
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setResolution(72);
    QPainter painter(&writer);
    CHECK(painter.isActive());
    painter.fillRect(QRectF(0, 0, 100, 100), Qt::red);
    writer.newPage();
    painter.fillRect(QRectF(0, 0, 100, 100), Qt::blue);
  }
  CHECK(QFileInfo::exists(path));

  FakeLibrary library;
  library.items["pdf"] = readable("pdf", "A PDF", path.toStdString());
  ReaderBridge bridge(library.hooks());

  const QVariantMap opened = bridge.open("pdf");
  CHECK(opened.value("status").toString() == "reader");
  CHECK(bridge.active());
  CHECK(bridge.format() == "pdf");
  CHECK(bridge.pageCount() == 2);

  const QImage page = bridge.pageImage(0, QSize(200, 280), false);
  CHECK(!page.isNull());
  CHECK(page.width() > 0 && page.height() > 0);
  const QImage thumb = bridge.pageImage(1, QSize(), true);
  CHECK(!thumb.isNull());
  CHECK(bridge.pageImage(9, QSize(), false).isNull());

  bridge.saveState(1, 2);
  CHECK(library.lastSave.page == 1);
  CHECK(library.lastSave.pageCount == 2);
}

void testWidePages() {
  QTemporaryDir dir;
  CHECK(dir.isValid());
  for (int i = 0; i < 6; ++i) {
    const bool wide = i == 3;
    QImage image(wide ? 120 : 80, wide ? 80 : 120, QImage::Format_RGB32);
    image.fill(Qt::red);
    CHECK(image.save(pagePath(dir, QString("%1.png").arg(i + 1)), "PNG"));
  }
  FakeLibrary library;
  library.items["comic"] = readable("comic", "Comic", dir.path().toStdString());
  ReaderBridge bridge(library.hooks());
  CHECK(bridge.open("comic").value("status").toString() == "reader");

  CHECK(bridge.pageIsWide(3));
  CHECK(!bridge.pageIsWide(0) && !bridge.pageIsWide(2) && !bridge.pageIsWide(5));
  CHECK(!bridge.pageIsWide(99));  // out of range: not wide
  // 0 | 1,2 | 3 (wide, alone) | 4 (alone) | 5
  CHECK(bridge.spreadStart(3, "double") == 3);
  CHECK(bridge.spreadStart(4, "double") == 4);
  CHECK(bridge.spreadStart(2, "double") == 1);
  CHECK((bridge.pagesInSpread(1, 6, "double") == QVariantList{1, 2}));
  CHECK((bridge.pagesInSpread(3, 6, "double") == QVariantList{3}));
  CHECK((bridge.pagesInSpread(4, 6, "double") == QVariantList{4}));
  CHECK(bridge.nextStart(3, 6, "double") == 4);
  CHECK(bridge.prevStart(4, "double") == 3);
  const QString label = bridge.pageLabel(QVariantList{3}, 6);
  CHECK(label == QStringLiteral("4 / 6"));
  // Single and strip layouts ignore the picture shape.
  CHECK((bridge.pagesInSpread(3, 6, "single") == QVariantList{3}));
}

void testFailures() {
  QTemporaryDir dir;
  CHECK(writePng(pagePath(dir, "1.png"), Qt::red));

  FakeLibrary library;
  library.items["collection"] = rancha::Item{.id = "collection", .kind = rancha::ItemKind::Collection, .name = "Folder"};
  library.items["no-target"] = rancha::Item{.id = "no-target", .kind = rancha::ItemKind::Readable, .name = "Empty"};
  library.items["gone"] = readable("gone", "Gone", dir.filePath("missing.cbz").toStdString());
  ReaderBridge bridge(library.hooks());

  CHECK(bridge.open("collection").value("status").toString() == "failed");
  CHECK(!bridge.active());
  CHECK(!bridge.error().isEmpty());

  CHECK(bridge.open("no-target").value("status").toString() == "failed");
  CHECK(!bridge.active());

  const QVariantMap gone = bridge.open("gone");
  CHECK(gone.value("status").toString() == "missing");
  CHECK(gone.value("path").toString() == dir.filePath("missing.cbz"));
  CHECK(!bridge.active());

  CHECK(bridge.open("does-not-exist").value("status").toString() == "failed");
  CHECK(!bridge.active());
}

}  // namespace

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));
  QGuiApplication app(argc, argv);

  testFolderBook();
  testDirectionAndMath();
  testChapterArchive();
  testChapterFolder();
  testPdfBook();
  testWidePages();
  testFailures();

  if (testing::failures() > 0) {
    std::fprintf(stderr, "%d of %d checks failed\n", testing::failures(), testing::checks());
    return 1;
  }
  std::printf("%d checks passed\n", testing::checks());
  return 0;
}
