#pragma once
// SUBTITLES: find subtitles for the video that is open.
//
// Sources:
//   * Local: subtitle files next to the video (any language) and the subtitles already downloaded into the data
//     folder's "subtitles" folder.
//   * Online: SubDL.com (REST API v2) using the user's own free API key from Settings > Video player.
//     Searching sends only the words typed, the chosen languages and the User-Agent "Rancha v1.0".
// A result can be loaded as the main subtitle or as the second track (dual subtitles: e.g. English + Persian).
// Downloaded files stay in the data folder, never in the user's video folders.
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class SubtitleBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QString status READ status NOTIFY statusChanged)       // idle | searching | done | error
  Q_PROPERTY(QString error READ error NOTIFY statusChanged)
  Q_PROPERTY(bool searching READ searching NOTIFY statusChanged)
  Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
  Q_PROPERTY(QVariantList localResults READ localResults NOTIFY localChanged)
  Q_PROPERTY(QString downloadStatus READ downloadStatus NOTIFY downloadChanged)  // idle | downloading | done | error
  Q_PROPERTY(QString downloadError READ downloadError NOTIFY downloadChanged)

 public:
  explicit SubtitleBridge(QObject* parent = nullptr);

  QString status() const { return status_; }
  QString error() const { return error_; }
  bool searching() const { return searching_; }
  QVariantList results() const { return results_; }
  QVariantList localResults() const { return localResults_; }
  QString downloadStatus() const { return downloadStatus_; }
  QString downloadError() const { return downloadError_; }

  // A starting search text for the open video: its clean title (or file name without episode tags).
  Q_INVOKABLE QString suggestedQuery() const;
  // All local subtitle files found for the open video, plus the downloaded ones.
  Q_INVOKABLE void refreshLocal();
  // languages: comma-separated language codes, e.g. "en" or "en,fa".
  Q_INVOKABLE void search(const QString& query, const QString& languages);
  Q_INVOKABLE void clearResults();
  // Load a local result by index as the main or second subtitle track.
  Q_INVOKABLE bool loadLocal(int index, bool asSecondary);
  // Download an online result by index and load it as the main or second subtitle track.
  Q_INVOKABLE void download(int index, bool asSecondary);

 signals:
  void statusChanged();
  void resultsChanged();
  void localChanged();
  void downloadChanged();
  void notice(const QString& message);

 private:
  QString subDlApiKey() const;
  void startSubDlSearch(const QString& query, const QString& languages, int gen);
  void finishSearch(int gen, const QVariantList& rows, const QString& error);
  void downloadSubDl(int index, bool asSecondary);
  bool extractSubtitleArchive(const QByteArray& bytes, const QVariantMap& row, int season, int episode,
                              QByteArray& outBytes, QString& outExt, QString& error);
  bool saveSubtitleBytes(const QByteArray& bytes, const QString& fileName, bool asSecondary);
  void finishDownloadError(const QString& error);

  QNetworkAccessManager* net_ = nullptr;
  int searchGen_ = 0;
  QString status_ = QStringLiteral("idle");
  QString error_;
  bool searching_ = false;
  QVariantList results_;
  QVariantList localResults_;
  QString downloadStatus_ = QStringLiteral("idle");
  QString downloadError_;
};
