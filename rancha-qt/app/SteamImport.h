#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QThreadPool>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "rancha/steam_library.h"

// "Add Steam games" (R10c): finds the games the Steam client installed on this PC (Linux and Windows) in the
// background, lists them with tick boxes and adds only what is ticked. An added game points at
// steam://rungameid/<id>, so Steam itself starts it (with Proton on Linux when Steam is set up that way).
// The scan itself is in the core (rancha/steam_library.h). Games already in the library are shown but not ticked.
class SteamImport : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("Use LibraryModel.steamImport")
  Q_PROPERTY(bool active READ active NOTIFY changed)
  Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
  Q_PROPERTY(bool busy READ busy NOTIFY changed)  // adding
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(bool steamFound READ steamFound NOTIFY changed)
  Q_PROPERTY(int total READ total NOTIFY changed)
  Q_PROPERTY(int newCount READ newCount NOTIFY changed)  // not in the library yet
  Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
  Q_PROPERTY(int shownCount READ shownCount NOTIFY changed)
  Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
  Q_PROPERTY(QString emptyText READ emptyText NOTIFY changed)
  Q_PROPERTY(bool canAdd READ canAdd NOTIFY changed)
  Q_PROPERTY(QString addLabel READ addLabel NOTIFY changed)

 public:
  enum Roles {
    NameRole = Qt::UserRole + 1,
    DetailRole,     // "12.4 GB" or "Already in the library"
    CheckedRole,
    DuplicateRole,
    CoverRole,      // file URL of the cover Steam keeps, or ""
    AppIdRole,
    TipRole         // the install folder
  };

  /// One ticked game, as it is added.
  struct Pick {
    std::string name;
    std::string link;                      // steam://rungameid/<id>
    std::optional<std::string> coverPath;  // the picture Steam keeps, copied into the library's covers
  };
  // What the dialog needs from the library.
  struct Hooks {
    std::function<std::unordered_set<std::string>()> existingKeys;  // pathKey of every location in the library
    std::function<int(const std::vector<Pick>&)> addGames;          // adds at the top level, returns how many
  };

  explicit SteamImport(Hooks hooks, QObject* parent = nullptr);
  ~SteamImport() override;

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  bool active() const { return active_; }
  bool scanning() const { return scanning_; }
  bool busy() const { return busy_; }
  QString error() const { return error_; }
  bool steamFound() const { return installs_ > 0; }
  int total() const { return static_cast<int>(games_.size()); }
  int newCount() const;
  int selectedCount() const { return static_cast<int>(checked_.size()); }
  int shownCount() const { return static_cast<int>(rows_.size()); }
  QString search() const { return search_; }
  void setSearch(const QString& value);
  QString emptyText() const;
  bool canAdd() const;
  QString addLabel() const;

  Q_INVOKABLE void start();  // opens the dialog and scans
  Q_INVOKABLE void rescan();
  Q_INVOKABLE void toggleRow(int row);
  Q_INVOKABLE void selectShown(bool on);  // every new game, or while searching only those shown
  Q_INVOKABLE void add();
  Q_INVOKABLE void cancel();

 signals:
  void changed();
  void imported(const QString& message);  // "Added 3 Steam games."

 private:
  struct Game {
    rancha::steam::SteamGame game;
    std::optional<std::string> cover;
    bool duplicate = false;
  };
  struct Scan {
    std::vector<Game> games;
    int installs = 0;
  };
  void finishScan(int generation, const Scan& scan, const QString& problem);
  void rebuildRows();
  void close();

  Hooks hooks_;
  QThreadPool pool_;
  int generation_ = 0;  // a scan that finishes after the dialog closed (or a newer scan started) is thrown away

  bool active_ = false;
  bool scanning_ = false;
  bool busy_ = false;
  QString error_;
  QString search_;
  int installs_ = 0;
  std::vector<Game> games_;
  std::vector<int> rows_;  // indexes into games_ that match the search
  std::unordered_set<std::string> checked_;  // app ids
};
