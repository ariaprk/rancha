#pragma once
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include "rancha/online_art.h"

class QNetworkReply;

// Online artwork for the item editor (R8, port of onlineArt.ts / steamGridDb.ts and the online IPC handlers).
// The core (rancha/online_art.h) builds every request, reads every answer and decides which picture hosts may be
// used; this bridge only moves bytes with QNetworkAccessManager. The API keys are read from the shared settings
// store at the moment of the request, so a key typed in Settings works without reopening anything.
//
// Every call returns a ticket at once and answers later with a signal carrying the same ticket, so the dialog can
// ignore answers that no longer matter (the same "ticket" idea as OnlineArtDialog.tsx).
class OnlineArtBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

 public:
  explicit OnlineArtBridge(QObject* parent = nullptr);
  ~OnlineArtBridge() override;

  /// The databases, best first for this kind of item:
  /// [{id, name, about, needsKey, hasKey, signup: [steps]}]. hasKey is read from Settings now.
  Q_INVOKABLE QVariantList providers(const QString& itemKind) const;

  /// Searches a title. Answers with searchDone(ticket, [{id, name, year, note}], error).
  Q_INVOKABLE int search(const QString& provider, const QString& term);
  /// Lists the pictures of one title. Answers with imagesDone(ticket, [{id, thumb, url, width, height, style}], error).
  Q_INVOKABLE int listImages(const QString& provider, const QString& id, const QString& kind);
  /// Downloads one picture to a temporary file. Answers with downloadDone(ticket, url, error); `url` is a file URL
  /// for LibraryModel.openPicture, "" on failure. If `url` fails, `fallbackUrl` (the smaller preview picture of the
  /// same item, when it differs) is tried before giving up. The temporary files are deleted when the app closes.
  Q_INVOKABLE int download(const QString& provider, const QString& url, const QString& fallbackUrl = QString());

 signals:
  void searchDone(int ticket, const QVariantList& games, const QString& error);
  void imagesDone(int ticket, const QVariantList& images, const QString& error);
  void downloadDone(int ticket, const QString& url, const QString& error);

 private:
  using JsonDone = std::function<void(const nlohmann::json& body, const QString& error)>;
  /// Sends a request built by the core and hands the JSON answer (or a readable error) to `done`.
  void sendJson(rancha::online::Provider provider, const rancha::online::Request& request, JsonDone done);
  std::string keyFor(rancha::online::Provider provider) const;
  /// Calls `fn` on the next turn of the event loop, so an answer never arrives before the ticket is returned.
  void later(std::function<void()> fn);

  QNetworkAccessManager network_;
  int nextTicket_ = 0;
  QStringList tempPictures_;  // downloaded pictures, deleted when the app closes
};
