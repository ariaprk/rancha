#pragma once
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include "rancha/metadata.h"

class QNetworkReply;

// Metadata fetch for the item editor: search a title in the metadata databases, fetch its details and artwork
// (covers and wallpapers), and download the chosen pictures. The core (rancha/metadata.h) builds every request,
// reads every answer and decides which picture hosts may be used; this bridge only moves bytes with Qt Network.
// API keys are read from the shared settings store at the moment of the request, like OnlineArtBridge.
//
// Every call returns a ticket at once and answers later with a signal carrying the same ticket, so the dialog
// can ignore answers that no longer matter.
class MetadataBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

 public:
  explicit MetadataBridge(QObject* parent = nullptr);
  ~MetadataBridge() override;

  /// The databases for this kind of item: [{id, name, needsKey, hasKey}].
  Q_INVOKABLE QVariantList sources(const QString& itemKind) const;

  /// Searches the given sources at once. Answers with searchDone(ticket, [{source, sourceName, id, name, year, note,
  /// thumb}], error). `itemKind` ("video", "readable"...) tells AniList to search anime or manga only.
  /// `error` is empty when at least one source answered; otherwise it is the first readable error.
  Q_INVOKABLE int search(const QString& term, const QStringList& sourceIds, const QString& itemKind);
  /// Fetches the details and artwork of one title. Answers with detailsDone(ticket, {title, description, tags,
  /// info, covers: [...], wallpapers: [...]}, error).
  Q_INVOKABLE int details(const QString& sourceId, const QString& id);
  /// Downloads one picture to a temporary file. Answers with downloadDone(ticket, fileUrl, error); the temporary
  /// files are deleted when the app closes.
  Q_INVOKABLE int download(const QString& sourceId, const QString& url);

 signals:
  void searchDone(int ticket, const QVariantList& candidates, const QString& error);
  void detailsDone(int ticket, const QVariantMap& details, const QString& error);
  void downloadDone(int ticket, const QString& url, const QString& error);

 private:
  using JsonDone = std::function<void(const nlohmann::json& body, const QString& error)>;
  void sendJson(rancha::metadata::Source source, const rancha::metadata::Request& request, JsonDone done);
  std::string keyFor(rancha::metadata::Source source) const;
  void later(std::function<void()> fn);

  QNetworkAccessManager network_;
  int nextTicket_ = 0;
  QStringList tempPictures_;  // downloaded pictures, deleted when the app closes
};
