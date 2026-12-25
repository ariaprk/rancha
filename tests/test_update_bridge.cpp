// Local end-to-end tests for app/UpdateBridge.cpp: a real QTcpServer on 127.0.0.1 stands in for
// GitHub, so no internet is needed. They cover the full check -> download -> install flow, the
// pre-download size fields, cancelling and resuming with Range/206 through a redirect, an
// interrupted connection retrying and resuming, and a permanent HTTP error producing a visible
// failure message instead of silently resetting. Set RANCHA_UPDATE_SLOW_TEST=1 to also run the
// ~50 s retry-exhaustion case.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <functional>

#include "UpdateBridge.h"
#include "TrayBridge.h"
#include "check.h"

// UpdateBridge only asks TrayBridge to quit when restarting; the tests never restart Rancha, so
// minimal stand-ins are enough and the real tray/music stack does not need to be linked.
TrayBridge* TrayBridge::instance() { return nullptr; }
void TrayBridge::quitApp() {}

namespace {

constexpr qint64 kHeldPart = 256 * 1024;
constexpr qint64 kFailChunk = 64 * 1024;

bool waitFor(const std::function<bool()>& ready, int timeoutMs = 5000) {
  QElapsedTimer timer;
  timer.start();
  while (!ready()) {
    if (timer.elapsed() > timeoutMs) return false;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(2);
  }
  return true;
}

QByteArray readAll(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return file.readAll();
}

bool writeAll(const QString& path, const QByteArray& bytes) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
  return file.write(bytes) == bytes.size();
}

QByteArray makeFakeAppImage() {
  const int size = 700 * 1024 + 123;
  QByteArray bytes(size, '\0');
  bytes[0] = '\x7f';
  bytes[1] = 'E';
  bytes[2] = 'L';
  bytes[3] = 'F';
  for (int i = 4; i < size; ++i) bytes[i] = static_cast<char>((i * 31 + 7) & 0xff);
  return bytes;
}

// Keeps every test file inside the gitignored .devtools folder (never /tmp).
struct TestWorkspace {
  QString root;
  QString config;
  QString fakeAppImage;

  explicit TestWorkspace(const QString& base) {
    root = QDir(base).filePath(QStringLiteral("update-bridge-tests-%1").arg(QCoreApplication::applicationPid()));
    config = QDir(root).filePath(QStringLiteral("config"));
    fakeAppImage = QDir(root).filePath(QStringLiteral("app/Rancha-fake.AppImage"));
    QDir().mkpath(config);
    QDir().mkpath(QDir(root).filePath(QStringLiteral("data")));
    QDir().mkpath(QDir(root).filePath(QStringLiteral("cache")));
    QDir().mkpath(QFileInfo(fakeAppImage).absolutePath());
    qputenv("XDG_CONFIG_HOME", config.toUtf8());
    qputenv("XDG_DATA_HOME", QDir(root).filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_CACHE_HOME", QDir(root).filePath(QStringLiteral("cache")).toUtf8());
    qputenv("APPIMAGE", fakeAppImage.toUtf8());
  }
  ~TestWorkspace() { QDir(root).removeRecursively(); }

  QString updatesDir() const { return QDir(config).filePath(QStringLiteral("rancha/updates")); }

  void reset() {
    QDir(updatesDir()).removeRecursively();
    QFile::remove(fakeAppImage + QStringLiteral(".backup"));
    writeAll(fakeAppImage, QByteArrayLiteral("original-appimage-bytes"));
  }
};

class UpdateServer : public QObject {
 public:
  enum class Mode { Basic, ResumeRedirect, FailOnce, Exhaust, Http404 };

  UpdateServer(Mode mode, QByteArray asset, QString version) : mode_(mode), asset_(std::move(asset)), version_(std::move(version)) {
    if (!server_.listen(QHostAddress::LocalHost, 0)) return;
    QJsonObject release;
    release.insert(QStringLiteral("tag_name"), QStringLiteral("v") + version_);
    release.insert(QStringLiteral("name"), QStringLiteral("Rancha ") + version_);
    release.insert(QStringLiteral("body"), QStringLiteral("Local update test release."));
    release.insert(QStringLiteral("html_url"), QStringLiteral("http://127.0.0.1:%1/releases").arg(port()));
    release.insert(QStringLiteral("draft"), false);
    release.insert(QStringLiteral("prerelease"), false);
    QJsonObject file;
    file.insert(QStringLiteral("name"), QStringLiteral("Rancha-%1-linux-x86_64.AppImage").arg(version_));
    file.insert(QStringLiteral("browser_download_url"), QStringLiteral("http://127.0.0.1:%1/download").arg(port()));
    file.insert(QStringLiteral("size"), static_cast<double>(asset_.size()));
    file.insert(QStringLiteral("digest"),
                QStringLiteral("sha256:") + QString::fromLatin1(QCryptographicHash::hash(asset_, QCryptographicHash::Sha256).toHex()));
    release.insert(QStringLiteral("assets"), QJsonArray{file});
    releasesBody_ = QJsonDocument(QJsonArray{release}).toJson(QJsonDocument::Compact);

    connect(&server_, &QTcpServer::newConnection, this, [this] {
      while (server_.hasPendingConnections()) attach(server_.nextPendingConnection());
    });
  }

  bool listening() const { return server_.isListening(); }
  quint16 port() const { return server_.serverPort(); }
  QString releasesUrl() const { return QStringLiteral("http://127.0.0.1:%1/releases").arg(port()); }

  int downloadRequests() const { return downloadRequests_; }
  int assetRequests() const { return assetRequests_; }
  bool sawRangeRequest() const { return sawRange_; }
  qint64 lastRangeStart() const { return lastRangeStart_; }

 private:
  void attach(QTcpSocket* socket) {
    buffers_.insert(socket, QByteArray());
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
      auto it = buffers_.find(socket);
      if (it == buffers_.end()) return;
      it->append(socket->readAll());
      const int end = it->indexOf("\r\n\r\n");
      if (end < 0) return;
      const QByteArray head = it->left(end);
      buffers_.erase(it);
      handleRequest(socket, head);
    });
  }

  static QByteArray reason(int code) {
    if (code == 200) return "OK";
    if (code == 206) return "Partial Content";
    if (code == 302) return "Found";
    if (code == 404) return "Not Found";
    if (code == 416) return "Range Not Satisfiable";
    return "Error";
  }

  void respond(QTcpSocket* socket, int code, const QByteArray& body, const QByteArray& extra = {}) {
    QByteArray out = "HTTP/1.1 " + QByteArray::number(code) + " " + reason(code) + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "Connection: close\r\n";
    out += extra;
    out += "\r\n";
    socket->write(out);
    socket->write(body);
    socket->disconnectFromHost();
  }

  void redirect(QTcpSocket* socket) {
    const QByteArray location = "Location: http://127.0.0.1:" + QByteArray::number(port()) + "/asset\r\n";
    respond(socket, 302, {}, location);
  }

  void sendPartialResponse(QTcpSocket* socket, bool partialContent, qint64 start, qint64 sendBytes, bool holdOpen) {
    const qint64 total = asset_.size();
    const QByteArray body = asset_.mid(start, sendBytes);
    QByteArray headers;
    headers += "Content-Type: application/octet-stream\r\n";
    headers += "Connection: close\r\n";
    if (partialContent)
      headers += "Content-Range: bytes " + QByteArray::number(start) + "-" + QByteArray::number(total - 1) + "/" +
                 QByteArray::number(total) + "\r\n";
    QByteArray out = "HTTP/1.1 " + QByteArray::number(partialContent ? 206 : 200) + " " + reason(partialContent ? 206 : 200) + "\r\n";
    out += "Content-Length: " + QByteArray::number(total - (partialContent ? start : 0)) + "\r\n";
    out += headers;
    out += "\r\n";
    socket->write(out);
    socket->write(body);
    socket->flush();
    if (!holdOpen) {
      QTimer::singleShot(200, socket, [socket] { socket->disconnectFromHost(); });
    }
  }

  void handleAsset(QTcpSocket* socket, qint64 rangeStart) {
    const qint64 total = asset_.size();
    if (rangeStart > 0 && rangeStart >= total) {
      const QByteArray extra = "Content-Range: bytes */" + QByteArray::number(total) + "\r\n";
      respond(socket, 416, {}, extra);
      return;
    }
    const bool ranged = rangeStart > 0;
    switch (mode_) {
      case Mode::ResumeRedirect:
        if (!ranged) {
          sendPartialResponse(socket, false, 0, kHeldPart, true);
        } else {
          sendPartialResponse(socket, true, rangeStart, total - rangeStart, false);
        }
        return;
      case Mode::FailOnce:
        if (!ranged) {
          sendPartialResponse(socket, false, 0, kHeldPart, false);
        } else {
          sendPartialResponse(socket, true, rangeStart, total - rangeStart, false);
        }
        return;
      case Mode::Exhaust: {
        const qint64 remaining = total - (ranged ? rangeStart : 0);
        sendPartialResponse(socket, ranged, ranged ? rangeStart : 0, qMin(kFailChunk, remaining), false);
        return;
      }
      case Mode::Basic:
        if (ranged) {
          sendPartialResponse(socket, true, rangeStart, total - rangeStart, false);
        } else {
          respond(socket, 200, asset_);
        }
        return;
      case Mode::Http404:
        respond(socket, 404, "not found");
        return;
    }
  }

  void handleRequest(QTcpSocket* socket, const QByteArray& head) {
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
    const QByteArray path = requestLine.value(1);
    QHash<QByteArray, QByteArray> headers;
    for (int i = 1; i < lines.size(); ++i) {
      const QByteArray line = lines.at(i).trimmed();
      const int colon = line.indexOf(':');
      if (colon <= 0) continue;
      headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }
    qint64 rangeStart = -1;
    if (headers.contains("range")) {
      const QByteArray range = headers.value("range");
      if (range.startsWith("bytes=")) {
        const QByteArray first = range.mid(6).split('-').value(0);
        bool ok = false;
        const qint64 value = first.toLongLong(&ok);
        if (ok && value >= 0) rangeStart = value;
      }
      sawRange_ = true;
      lastRangeStart_ = rangeStart;
    }

    if (path == "/releases") {
      respond(socket, 200, releasesBody_, "Content-Type: application/json\r\n");
      return;
    }
    if (path == "/download") {
      ++downloadRequests_;
      if (mode_ == Mode::Http404) {
        respond(socket, 404, "not found");
        return;
      }
      if (mode_ == Mode::ResumeRedirect || mode_ == Mode::FailOnce || mode_ == Mode::Exhaust) {
        redirect(socket);
        return;
      }
      handleAsset(socket, rangeStart);
      return;
    }
    if (path == "/asset") {
      ++assetRequests_;
      handleAsset(socket, rangeStart);
      return;
    }
    respond(socket, 404, "not found");
  }

  QTcpServer server_;
  Mode mode_;
  QByteArray asset_;
  QString version_;
  QByteArray releasesBody_;
  QHash<QTcpSocket*, QByteArray> buffers_;
  int downloadRequests_ = 0;
  int assetRequests_ = 0;
  bool sawRange_ = false;
  qint64 lastRangeStart_ = -1;
};

void setUpdateUrl(const UpdateServer& server) {
  qputenv("RANCHA_UPDATE_URL", server.releasesUrl().toUtf8());
}

void testBasicDownload(TestWorkspace& workspace, const QByteArray& asset) {
  workspace.reset();
  UpdateServer server(UpdateServer::Mode::Basic, asset, QStringLiteral("9.9.1"));
  CHECK(server.listening());
  setUpdateUrl(server);

  UpdateBridge bridge;
  int foundSignals = 0;
  int readySignals = 0;
  int failedSignals = 0;
  bool sawDownloading = false;
  bool sawProgressBytes = false;
  QObject::connect(&bridge, &UpdateBridge::updateFound, [&] { ++foundSignals; });
  QObject::connect(&bridge, &UpdateBridge::updateReady, [&] { ++readySignals; });
  QObject::connect(&bridge, &UpdateBridge::downloadFailed, [&] { ++failedSignals; });
  QObject::connect(&bridge, &UpdateBridge::changed, [&] {
    if (bridge.status() == QLatin1String("downloading") && bridge.totalBytes() == asset.size()) {
      sawDownloading = true;
      if (bridge.receivedBytes() > 0) sawProgressBytes = true;
    }
  });

  bridge.checkNow();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  CHECK(foundSignals == 1);
  CHECK(bridge.updateAvailable());
  CHECK(bridge.updateSize() == asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.receivedBytes() == 0);
  CHECK(bridge.downloadProgress() == 0.0);
  CHECK(bridge.errorMessage().isEmpty());

  bridge.downloadUpdate();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("ready"); }, 10000));
  CHECK(readySignals == 1);
  CHECK(failedSignals == 0);
  CHECK(sawDownloading);
  CHECK(sawProgressBytes);
  CHECK(bridge.receivedBytes() == asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.downloadProgress() == 1.0);
  CHECK(bridge.errorMessage().isEmpty());
  CHECK(bridge.isUpdateReady());
  CHECK(server.downloadRequests() == 1);
  CHECK(readAll(workspace.fakeAppImage) == asset);
  CHECK(readAll(workspace.fakeAppImage + QStringLiteral(".backup")) == QByteArrayLiteral("original-appimage-bytes"));
}

void testCancelAndResume(TestWorkspace& workspace, const QByteArray& asset) {
  workspace.reset();
  UpdateServer server(UpdateServer::Mode::ResumeRedirect, asset, QStringLiteral("9.9.2"));
  setUpdateUrl(server);

  UpdateBridge bridge;
  int failedSignals = 0;
  QObject::connect(&bridge, &UpdateBridge::downloadFailed, [&] { ++failedSignals; });
  bridge.checkNow();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  CHECK(bridge.updateSize() == asset.size());

  bridge.downloadUpdate();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("downloading") && bridge.receivedBytes() >= 128 * 1024; }));
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.downloadProgress() > 0.0 && bridge.downloadProgress() < 1.0);

  bridge.cancelDownload();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  CHECK(!bridge.downloading());
  CHECK(bridge.receivedBytes() > 0);
  CHECK(bridge.receivedBytes() < asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.errorMessage().isEmpty());
  CHECK(failedSignals == 0);
  const qint64 kept = bridge.receivedBytes();

  // A fresh check must still show the kept partial download and its total size before resuming.
  bridge.checkNow();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  CHECK(bridge.updateSize() == asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.receivedBytes() == kept);
  CHECK(bridge.downloadProgress() > 0.0 && bridge.downloadProgress() < 1.0);

  bridge.downloadUpdate();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("ready"); }, 10000));
  CHECK(server.sawRangeRequest());
  CHECK(server.lastRangeStart() == kept);
  CHECK(bridge.receivedBytes() == asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.downloadProgress() == 1.0);
  CHECK(bridge.errorMessage().isEmpty());
  CHECK(readAll(workspace.fakeAppImage) == asset);
}

void testRetryAfterInterruptedConnection(TestWorkspace& workspace, const QByteArray& asset) {
  workspace.reset();
  UpdateServer server(UpdateServer::Mode::FailOnce, asset, QStringLiteral("9.9.3"));
  setUpdateUrl(server);

  UpdateBridge bridge;
  int failedSignals = 0;
  QObject::connect(&bridge, &UpdateBridge::downloadFailed, [&] { ++failedSignals; });
  bridge.checkNow();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  bridge.downloadUpdate();

  CHECK(waitFor([&] { return bridge.retrying(); }, 5000));
  CHECK(bridge.retryCount() == 1);
  CHECK(bridge.retryLimit() == 5);
  CHECK(bridge.retrySecondsLeft() > 0 && bridge.retrySecondsLeft() <= 10);
  CHECK(bridge.status() == QLatin1String("downloading"));
  CHECK(bridge.receivedBytes() > 0);
  CHECK(bridge.receivedBytes() < asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.errorMessage().isEmpty());
  CHECK(failedSignals == 0);

  CHECK(waitFor([&] { return bridge.status() == QLatin1String("ready"); }, 15000));
  CHECK(server.downloadRequests() >= 2);
  CHECK(server.sawRangeRequest());
  CHECK(server.lastRangeStart() > 0);
  CHECK(failedSignals == 0);
  CHECK(bridge.receivedBytes() == asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.errorMessage().isEmpty());
  CHECK(readAll(workspace.fakeAppImage) == asset);
}

void testPermanentHttpErrorShowsMessage(TestWorkspace& workspace, const QByteArray& asset) {
  workspace.reset();
  UpdateServer server(UpdateServer::Mode::Http404, asset, QStringLiteral("9.9.4"));
  setUpdateUrl(server);

  UpdateBridge bridge;
  int failedSignals = 0;
  QObject::connect(&bridge, &UpdateBridge::downloadFailed, [&] { ++failedSignals; });
  bridge.checkNow();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  bridge.downloadUpdate();

  CHECK(waitFor([&] { return bridge.status() == QLatin1String("failed"); }));
  CHECK(failedSignals == 1);
  CHECK(bridge.errorMessage().contains(QStringLiteral("HTTP 404")));
  CHECK(bridge.errorMessage().contains(QStringLiteral("Could not download the update")));
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.receivedBytes() == 0);
  CHECK(bridge.updateAvailable());
  CHECK(!bridge.downloading());
  CHECK(!bridge.retrying());
}

void testRetriesExhaustedKeepsPartialAndMessage(TestWorkspace& workspace, const QByteArray& asset) {
  workspace.reset();
  UpdateServer server(UpdateServer::Mode::Exhaust, asset, QStringLiteral("9.9.5"));
  setUpdateUrl(server);

  UpdateBridge bridge;
  int failedSignals = 0;
  QObject::connect(&bridge, &UpdateBridge::downloadFailed, [&] { ++failedSignals; });
  bridge.checkNow();
  CHECK(waitFor([&] { return bridge.status() == QLatin1String("available"); }));
  bridge.downloadUpdate();

  CHECK(waitFor([&] { return bridge.status() == QLatin1String("failed"); }, 75000));
  CHECK(failedSignals == 1);
  CHECK(server.downloadRequests() >= 6);
  CHECK(bridge.status() == QLatin1String("failed"));
  CHECK(!bridge.errorMessage().isEmpty());
  CHECK(bridge.errorMessage().contains(QStringLiteral("Could not download the update")));
  CHECK(bridge.updateAvailable());
  CHECK(!bridge.downloading());
  CHECK(!bridge.retrying());
  CHECK(bridge.retryCount() == 0);
  CHECK(bridge.receivedBytes() > 0);
  CHECK(bridge.receivedBytes() < asset.size());
  CHECK(bridge.totalBytes() == asset.size());
  CHECK(bridge.downloadProgress() > 0.0 && bridge.downloadProgress() < 1.0);
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  TestWorkspace workspace(QStringLiteral(RANCHA_PROJECT_SOURCE_DIR "/.devtools"));
  const QByteArray asset = makeFakeAppImage();

  testBasicDownload(workspace, asset);
  testCancelAndResume(workspace, asset);
  testRetryAfterInterruptedConnection(workspace, asset);
  testPermanentHttpErrorShowsMessage(workspace, asset);
  if (!qEnvironmentVariableIsEmpty("RANCHA_UPDATE_SLOW_TEST")) {
    testRetriesExhaustedKeepsPartialAndMessage(workspace, asset);
  }

  if (testing::failures() > 0) {
    std::fprintf(stderr, "%d of %d checks failed\n", testing::failures(), testing::checks());
    return 1;
  }
  std::printf("%d checks passed\n", testing::checks());
  return 0;
}
