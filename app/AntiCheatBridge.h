#pragma once
// Anti-cheat warning (R10). Downloads AreWeAntiCheatYet's games.json (MIT) at runtime, keeps it in
// dataPaths().antiCheatCache() and answers "does this game's anti-cheat work on Linux?" for the item editor and
// the launch path. Nothing is bundled; the request carries only the generic User-Agent "Rancha".
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>
#include <string>
#include <vector>

#include "rancha/anticheat.h"

class AntiCheatBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool loading READ loading NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(int revision READ revision NOTIFY changed)  // bumps when the list changes, so bindings re-run

 public:
  explicit AntiCheatBridge(QObject* parent = nullptr);

  bool loading() const { return loading_; }
  QString error() const { return error_; }
  int revision() const { return revision_; }

  // {} when the game isn't listed; otherwise {name, status, antiCheats (list), blocks (bool), url}.
  // Loads the cached list on first use and downloads a fresh one when it is missing or older than 7 days.
  Q_INVOKABLE QVariantMap lookup(const QString& name, const QString& steamId = {});
  Q_INVOKABLE void refresh();  // downloads the list again now

  // For C++ callers (the launch path): the same lookup without touching the network.
  std::optional<rancha::AntiCheatEntry> find(const std::string& name, const std::string& steamId = {});

 signals:
  void changed();

 private:
  void loadCache();
  bool cacheIsOld() const;

  QNetworkAccessManager network_;
  std::vector<rancha::AntiCheatEntry> list_;
  bool loaded_ = false;
  bool loading_ = false;
  bool triedRefresh_ = false;
  QString error_;
  int revision_ = 0;
};
