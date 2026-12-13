#include "SteamImport.h"

#include <QDir>
#include <QMetaObject>
#include <QSettings>
#include <QUrl>
#include <QtGlobal>

#include <algorithm>
#include <exception>
#include <memory>
#include <utility>

#include "rancha/item_repository.h"
#include "rancha/wine.h"

namespace steam = rancha::steam;

namespace {

/// Where Steam may be on this PC, best first.
std::vector<std::string> steamCandidates() {
#ifdef _WIN32
  std::vector<std::string> registry;
  const auto read = [&registry](const QString& key, const QString& name) {
    const QSettings settings(key, QSettings::NativeFormat);
    const QString value = settings.value(name).toString().trimmed();
    if (!value.isEmpty()) registry.push_back(value.toStdString());
  };
  read(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QStringLiteral("SteamPath"));
  read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QStringLiteral("InstallPath"));
  read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam"), QStringLiteral("InstallPath"));
  return steam::windowsSteamCandidates(registry, qEnvironmentVariable("ProgramFiles(x86)").toStdString(),
                                       qEnvironmentVariable("ProgramFiles").toStdString());
#else
  return rancha::linuxSteamDirs(QDir::homePath().toStdString());
#endif
}

QString sizeText(std::uint64_t bytes) {
  if (bytes == 0) return {};
  const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
  if (gb >= 1.0) return QStringLiteral("%1 GB").arg(gb, 0, 'f', 1);
  return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 0);
}

}  // namespace

SteamImport::SteamImport(Hooks hooks, QObject* parent) : QAbstractListModel(parent), hooks_(std::move(hooks)) {
  pool_.setMaxThreadCount(1);
}

SteamImport::~SteamImport() {
  ++generation_;
  pool_.waitForDone();
}

int SteamImport::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant SteamImport::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(rows_.size())) return {};
  const Game& g = games_[static_cast<std::size_t>(rows_[static_cast<std::size_t>(index.row())])];
  switch (role) {
    case NameRole:
      return QString::fromStdString(g.game.name);
    case DetailRole:
      return g.duplicate ? tr("Already in the library") : sizeText(g.game.sizeOnDisk);
    case CheckedRole:
      return checked_.count(g.game.appId) > 0;
    case DuplicateRole:
      return g.duplicate;
    case CoverRole:
      return g.cover ? QUrl::fromLocalFile(QString::fromStdString(*g.cover)).toString() : QString();
    case AppIdRole:
      return QString::fromStdString(g.game.appId);
    case TipRole:
      return QString::fromStdString(g.game.installPath);
    default:
      return {};
  }
}

QHash<int, QByteArray> SteamImport::roleNames() const {
  return {{NameRole, "name"},          {DetailRole, "detail"}, {CheckedRole, "checked"}, {DuplicateRole, "duplicate"},
          {CoverRole, "cover"},        {AppIdRole, "appId"},   {TipRole, "tip"}};
}

int SteamImport::newCount() const {
  return static_cast<int>(std::count_if(games_.begin(), games_.end(), [](const Game& g) { return !g.duplicate; }));
}

void SteamImport::setSearch(const QString& value) {
  if (value == search_) return;
  search_ = value;
  rebuildRows();
  emit changed();
}

QString SteamImport::emptyText() const {
  if (scanning_) return tr("Looking for Steam games…");
  if (installs_ == 0) return tr("Steam was not found on this computer. Install Steam, sign in and open it once, then try again.");
  if (games_.empty()) return tr("Steam has no games installed yet. Install a game in Steam, then try again.");
  if (rows_.empty()) return tr("No game matches the search.");
  return {};
}

bool SteamImport::canAdd() const {
  return active_ && !scanning_ && !busy_ && !checked_.empty() && static_cast<bool>(hooks_.addGames);
}

QString SteamImport::addLabel() const {
  const int n = selectedCount();
  if (n == 0) return tr("Add");
  return n == 1 ? tr("Add 1 game") : tr("Add %1 games").arg(n);
}

void SteamImport::start() {
  if (busy_) return;
  active_ = true;
  search_.clear();
  rescan();
}

void SteamImport::rescan() {
  if (!active_ || busy_) return;
  const int generation = ++generation_;
  scanning_ = true;
  error_.clear();
  beginResetModel();
  games_.clear();
  rows_.clear();
  checked_.clear();
  endResetModel();
  emit changed();

  auto existing = std::make_shared<const std::unordered_set<std::string>>(
      hooks_.existingKeys ? hooks_.existingKeys() : std::unordered_set<std::string>());
  const std::vector<std::string> candidates = steamCandidates();  // the registry is read here, not in the thread
  pool_.start([this, generation, existing, candidates] {
    Scan scan;
    QString problem;
    try {
      const steam::SteamFs fs = steam::realSteamFs();
      const auto installs = steam::steamInstalls(candidates, fs);
      scan.installs = static_cast<int>(installs.size());
      for (steam::SteamGame& game : steam::installedGames(steam::steamLibraries(installs, fs), fs)) {
        Game g;
        g.cover = steam::cachedCover(installs, game.appId, fs);
        g.duplicate = existing->count(rancha::pathKey(steam::gameLink(game.appId))) > 0;
        g.game = std::move(game);
        scan.games.push_back(std::move(g));
      }
    } catch (const std::exception& e) {
      problem = QString::fromUtf8(e.what());
    }
    QMetaObject::invokeMethod(
        this, [this, generation, scan, problem] { finishScan(generation, scan, problem); }, Qt::QueuedConnection);
  });
}

void SteamImport::finishScan(int generation, const Scan& scan, const QString& problem) {
  if (generation != generation_) return;
  scanning_ = false;
  error_ = problem.isEmpty() ? QString() : tr("Could not read the Steam library: %1").arg(problem);
  installs_ = scan.installs;
  games_ = scan.games;
  checked_.clear();
  for (const Game& g : games_) {
    if (!g.duplicate) checked_.insert(g.game.appId);
  }
  rebuildRows();
  emit changed();
}

void SteamImport::rebuildRows() {
  const QStringList words = search_.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
  beginResetModel();
  rows_.clear();
  for (std::size_t i = 0; i < games_.size(); ++i) {
    const QString name = QString::fromStdString(games_[i].game.name).toLower();
    const bool match = std::all_of(words.begin(), words.end(), [&name](const QString& w) { return name.contains(w); });
    if (match) rows_.push_back(static_cast<int>(i));
  }
  endResetModel();
}

void SteamImport::toggleRow(int row) {
  if (row < 0 || row >= static_cast<int>(rows_.size()) || busy_) return;
  const Game& g = games_[static_cast<std::size_t>(rows_[static_cast<std::size_t>(row)])];
  if (g.duplicate) return;
  if (!checked_.erase(g.game.appId)) checked_.insert(g.game.appId);
  emit dataChanged(index(row), index(row), {CheckedRole});
  emit changed();
}

void SteamImport::selectShown(bool on) {
  if (busy_) return;
  for (const int i : rows_) {
    const Game& g = games_[static_cast<std::size_t>(i)];
    if (g.duplicate) continue;
    if (on) {
      checked_.insert(g.game.appId);
    } else {
      checked_.erase(g.game.appId);
    }
  }
  if (!rows_.empty()) emit dataChanged(index(0), index(static_cast<int>(rows_.size()) - 1), {CheckedRole});
  emit changed();
}

void SteamImport::add() {
  if (!canAdd()) return;
  std::vector<Pick> picks;
  for (const Game& g : games_) {  // games_ is sorted by name, so they are added in that order
    if (checked_.count(g.game.appId)) picks.push_back({g.game.name, steam::gameLink(g.game.appId), g.cover});
  }
  busy_ = true;
  emit changed();
  try {
    const int added = hooks_.addGames(picks);
    busy_ = false;
    close();
    emit imported(added == 1 ? tr("Added 1 Steam game.") : tr("Added %1 Steam games.").arg(added));
  } catch (const std::exception& e) {
    busy_ = false;
    error_ = QString::fromUtf8(e.what());
    emit changed();
  }
}

void SteamImport::cancel() {
  if (!busy_) close();
}

void SteamImport::close() {
  ++generation_;
  active_ = false;
  scanning_ = false;
  error_.clear();
  search_.clear();
  beginResetModel();
  games_.clear();
  rows_.clear();
  checked_.clear();
  endResetModel();
  emit changed();
}
