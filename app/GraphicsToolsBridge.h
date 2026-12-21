#pragma once
// DXVK / VKD3D-Proton manager (R10x): lists the GitHub releases, downloads one into Rancha's tools folder
// (<tools folder>/dxvk/<tag>, <tools folder>/vkd3d/<tag>) and removes installed versions. The release parsing and
// URL checks are in rancha/graphics_tools.h. Requests carry a generic User-Agent and only GitHub hosts are used.
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "rancha/graphics_tools.h"
#include "rancha/wine.h"

class QNetworkReply;
class QThread;

class GraphicsToolsBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)
  Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
  Q_PROPERTY(QString toolsFolder READ toolsFolder CONSTANT)
  // {dxvk: [tag...], vkd3d: [tag...]} newest first (installed versions).
  Q_PROPERTY(QVariantMap versions READ versionsMap NOTIFY revisionChanged)
  // {active, tool, tag, stage ("downloading" | "unpacking" | "done" | "failed" | "cancelled"), received, total, error}
  Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)

 public:
  explicit GraphicsToolsBridge(QObject* parent = nullptr);
  ~GraphicsToolsBridge() override;

  bool available() const;
  int revision() const { return revision_; }
  QString toolsFolder() const { return QString::fromStdString(host_.toolsFolder); }
  QVariantMap versionsMap() const;
  QVariantMap job() const { return job_; }

  // {fetched, loading, error, releases: [{tag, folder, size, date, notes, prerelease, installed, busy}]}
  Q_INVOKABLE QVariantMap releases(const QString& toolId) const;
  Q_INVOKABLE void refresh(const QString& toolId);
  Q_INVOKABLE QString install(const QString& toolId, const QString& tag);
  Q_INVOKABLE QString remove(const QString& toolId, const QString& version);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void dismiss();

 signals:
  void revisionChanged();
  void jobChanged();

 private:
  struct Listing {
    bool fetched = false;
    bool loading = false;
    QString error;
    std::vector<rancha::GraphicsRelease> releases;
  };
  struct Work {
    std::atomic<bool> cancel{false};
    std::atomic<bool> unpacking{false};
    std::atomic<std::uint64_t> done{0};
    std::uint64_t fileSize = 0;
    QString error;
    bool cancelled = false;
  };

  QNetworkReply* get(const QUrl& url, std::shared_ptr<bool> blocked);
  void setJob(const QString& tool, const QString& tag, const QString& stage, qint64 received, qint64 total,
              const QString& error = {});
  void finishDownload(QNetworkReply* reply, const QString& part, rancha::GraphicsLayer layer,
                      rancha::GraphicsRelease release, bool blocked);
  void unpack(const QString& part, rancha::GraphicsLayer layer, const QString& tag);
  void rescan();

  QNetworkAccessManager network_;
  rancha::WineHost host_;
  std::map<QString, Listing> listings_;
  QVariantMap job_;
  QPointer<QNetworkReply> reply_;
  std::unique_ptr<QFile> file_;
  QThread* worker_ = nullptr;
  std::shared_ptr<Work> work_;
  QTimer tick_;
  QElapsedTimer lastEmit_;
  QVariantMap versions_;
  int revision_ = 0;
  bool busy_ = false;
  bool cancelRequested_ = false;
  qint64 jobTotal_ = 0;
};
