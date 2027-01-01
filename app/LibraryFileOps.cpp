// Background file operations: DELETE (Trash), restore/empty/purge Trash, rename, physical move/copy and undo.
// Everything that touches a slow drive runs on a worker thread pool; the GUI thread only updates the database,
// manifests and models when the work is done. Mutating operations are serialized (one at a time).
#include "LibraryModel.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSaveFile>
#include <QUrl>
#include <QTimer>
#include <QUuid>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "rancha/data_paths.h"
#include "rancha/file_identity.h"
#include "rancha/folder_watch.h"
#include "rancha/item_repository.h"
#include "rancha/launch.h"
#include "rancha/library_files.h"
#include "rancha/settings.h"
#include "SongListModel.h"

namespace {

std::vector<std::string> toStd(const QStringList& list) {
  std::vector<std::string> out;
  out.reserve(static_cast<std::size_t>(list.size()));
  for (const QString& value : list) out.push_back(value.toStdString());
  return out;
}

QString formatBytes(qint64 bytes) {
  static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  int unit = 0;
  while (value >= 1024.0 && unit < 4) {
    value /= 1024.0;
    ++unit;
  }
  return unit == 0 ? QStringLiteral("%1 B").arg(bytes) : QStringLiteral("%1 %2").arg(value, 0, 'f', 1).arg(QLatin1String(units[unit]));
}

QString cleanPath(const QString& path) {
  QString out = QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
  while (out.size() > 1 && out.endsWith(QLatin1Char('/'))) out.chop(1);
  return out;
}

QString cleanFolderInput(const QString& input) {
  QString path = input.trimmed();
  if (path.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
    const QUrl url(path);
    if (url.isLocalFile()) path = url.toLocalFile();
  }
  return cleanPath(path);
}

QString pathKeyQ(const QString& path) {
  QString key = cleanPath(path);
  if (rancha::kWindowsPaths) key = key.toLower();
  return key;
}

bool samePathQ(const QString& a, const QString& b) {
  const QString ka = pathKeyQ(a);
  return !ka.isEmpty() && ka == pathKeyQ(b);
}

bool underPathQ(const QString& path, const QString& folder) {
  const QString p = pathKeyQ(path);
  const QString f = pathKeyQ(folder);
  if (p.isEmpty() || f.isEmpty()) return false;
  if (p == f) return true;
  if (f == QLatin1String("/")) return p.startsWith(QLatin1Char('/')) && p.size() > 1;
  return p.size() > f.size() && p.startsWith(f) && p.at(f.size()) == QLatin1Char('/');
}

std::string rewriteTargetPath(const std::string& target, const QString& oldPath, const QString& newPath) {
  const QString targetQ = QString::fromStdString(target);
  const QString oldKey = pathKeyQ(oldPath);
  const QString newClean = cleanPath(newPath);
  const rancha::ChapterTarget split = rancha::splitChapterTarget(target);
  const QString pathPart = QString::fromStdString(split.path);
  if (samePathQ(pathPart, oldPath)) {
    const std::string nextPath = newClean.toStdString();
    return split.chapter ? rancha::joinChapterTarget(nextPath, *split.chapter) : nextPath;
  }
  if (!underPathQ(pathPart, oldPath)) return target;
  const QString rel = cleanPath(pathPart).mid(cleanPath(oldPath).size());
  const QString next = newClean + rel;
  return split.chapter ? rancha::joinChapterTarget(next.toStdString(), *split.chapter) : next.toStdString();
}

struct FnTask : QRunnable {
  std::function<void()> fn;
  void run() override {
    try {
      fn();
    } catch (...) {
    }
  }
};

void runTask(QThreadPool& pool, std::function<void()> fn) {
  auto* task = new FnTask;
  task->fn = std::move(fn);
  pool.start(task);
}

struct DeleteDesc {
  std::string id;
  std::optional<std::string> parentId;
  std::string name;
  rancha::ItemKind kind = rancha::ItemKind::Collection;
  std::string target;
  bool hasTarget = false;
  QString snapshot;
};

struct DeleteResultData {
  bool ok = false;
  std::string error;
  std::vector<rancha::files::TrashEntry> created;
  std::string failedName;
  std::uint64_t totalBytes = 0;
};

}  // namespace

void LibraryModel::setFileBusy(bool busy, const QString& text) {
  if (fileBusy_ == busy && fileBusyText_ == text) return;
  fileBusy_ = busy;
  fileBusyText_ = text;
  emit fileBusyChanged();
}

void LibraryModel::finishFileOperation(const QString& token, const QString& operation, bool ok, const QString& error,
                                       const QVariantMap& result) {
  if (fileBusy_ && (fileBusyToken_.isEmpty() || fileBusyToken_ == token)) {
    fileBusy_ = false;
    fileBusyText_.clear();
    fileBusyToken_.clear();
    emit fileBusyChanged();
  }
  emit fileOperationFinished(token, operation, ok, error, result);
}

QString LibraryModel::diskCollectionFolder(const std::string& collectionId) const {
  if (collectionId.empty()) return {};
  // A watched folder that wraps this collection, or whose files land directly in it.
  for (const SyncSource& source : syncSources_) {
    if (source.collectionId == QString::fromStdString(collectionId) ||
        (source.parentId == QString::fromStdString(collectionId) && source.layout == QLatin1String("flat"))) {
      const QString clean = cleanPath(source.root);
      if (!clean.isEmpty()) return clean;
    }
  }
  // A directory manifest entry remembers which collection shows that folder.
  try {
    const QDir dir(QString::fromStdString(rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root))));
    if (dir.exists()) {
      const QFileInfoList files = dir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
      for (const QFileInfo& info : files) {
        const auto manifest = rancha::files::loadManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString()));
        for (const auto& entry : manifest.entries) {
          if (entry.kind == "directory" && entry.collectionId == collectionId && !entry.absolutePath.empty())
            return cleanPath(QString::fromStdString(entry.absolutePath));
        }
      }
    }
  } catch (const std::exception&) {
  }
  // Fall back to a direct child file in a watched folder: its folder is the collection's folder.
  for (const rancha::Item& item : items_) {
    if (!item.parentId || *item.parentId != collectionId || !item.target || item.target->empty()) continue;
    if (item.kind == rancha::ItemKind::Collection || item.shortcutOf) continue;
    const QString target = cleanPath(QString::fromStdString(rancha::splitChapterTarget(*item.target).path));
    for (const SyncSource& source : syncSources_) {
      if (!underPathQ(target, source.root)) continue;
      const QString rel = target.mid(cleanPath(source.root).size());
      if (rel.count(QLatin1Char('/')) <= 1) {
        const QString parent = QFileInfo(target).absolutePath();
        if (underPathQ(parent, source.root)) return cleanPath(parent);
      }
    }
  }
  return {};
}

// ------------------------------------------------------------------ DELETE preview

QString LibraryModel::previewDeleteAsync(const QStringList& ids, const QString& token) {
  const std::unordered_set<std::string> chosen = [&] {
    std::unordered_set<std::string> set;
    for (const QString& id : deletable(ids)) set.insert(id.toStdString());
    return set;
  }();
  std::unordered_set<std::string> all;
  for (const std::string& id : chosen) {
    std::vector<std::string> stack{id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!all.insert(current).second) continue;
      for (const rancha::Item& item : items_)
        if (item.parentId && *item.parentId == current) stack.push_back(item.id);
    }
  }
  int collections = 0, missingKnown = 0;
  QStringList pathsToMeasure;
  for (const std::string& id : all) {
    const rancha::Item* item = find(id);
    if (!item) continue;
    if (item->kind == rancha::ItemKind::Collection) {
      ++collections;
      continue;
    }
    if (!item->target || item->target->empty()) {
      ++missingKnown;
      continue;
    }
    pathsToMeasure << cleanPath(QString::fromStdString(rancha::splitChapterTarget(*item->target).path));
  }
  const int itemCount = static_cast<int>(all.size());
  auto result = std::make_shared<QVariantMap>();
  runTask(filePreviewPool_, [this, token, pathsToMeasure, collections, missingKnown, itemCount, result] {
    qint64 bytes = 0;
    int files = 0, missing = missingKnown;
    std::unordered_set<std::string> seen;
    for (const QString& path : pathsToMeasure) {
      const std::string key = pathKeyQ(path).toStdString();
      if (!seen.insert(key).second) continue;
      const rancha::PathInfo info = rancha::pathInfoUtf8(path.toStdString(), true);
      if (info.exists) {
        ++files;
        bytes += static_cast<qint64>(rancha::files::pathSize(rancha::pathFromUtf8(path.toStdString())));
      } else {
        ++missing;
      }
    }
    QVariantMap map;
    map[QStringLiteral("items")] = itemCount;
    map[QStringLiteral("files")] = files;
    map[QStringLiteral("collections")] = collections;
    map[QStringLiteral("missing")] = missing;
    map[QStringLiteral("bytes")] = bytes;
    map[QStringLiteral("sizeText")] = formatBytes(bytes);
    QMetaObject::invokeMethod(
        this,
        [this, token, map] {
          emit fileOperationProgress(token, formatBytes(map.value(QStringLiteral("bytes")).toLongLong()), 1.0);
          finishFileOperation(token, QStringLiteral("preview"), true, QString(), map);
        },
        Qt::QueuedConnection);
  });
  return {};
}

// ------------------------------------------------------------------ DELETE (move to Trash)

QString LibraryModel::deleteFilesAsync(const QStringList& ids, const QString& token) {
  if (!repo_) return notOpen();
  if (fileBusy_) return QStringLiteral("Another file operation is still running. Please wait for it to finish.");
  const auto allowed = toStd(ids);
  if (allowed.empty()) return QStringLiteral("The main sections cannot be deleted.");
  std::unordered_set<std::string> chosen;
  for (const std::string& id : allowed) chosen.insert(id);
  std::vector<std::string> roots;
  for (const std::string& id : allowed) {
    bool nested = false;
    std::optional<std::string> parent;
    if (const rancha::Item* item = find(id)) parent = item->parentId;
    for (int guard = 0; parent && guard < 128; ++guard) {
      if (chosen.count(*parent)) {
        nested = true;
        break;
      }
      const auto up = byId_.find(*parent);
      if (up == byId_.end()) break;
      parent = items_[up->second].parentId;
    }
    if (!nested) roots.push_back(id);
  }
  auto descs = std::make_shared<std::vector<DeleteDesc>>();
  std::unordered_set<std::string> subtreeSet;
  for (const std::string& id : roots) {
    std::vector<std::string> stack{id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!subtreeSet.insert(current).second) continue;
      const rancha::Item* item = find(current);
      if (!item) continue;
      if (rancha::isProtectedSection(item->id, item->parentId)) continue;
      DeleteDesc desc;
      desc.id = item->id;
      desc.parentId = item->parentId;
      desc.name = item->name;
      desc.kind = item->kind;
      desc.hasTarget = item->target.has_value() && !item->target->empty();
      if (desc.hasTarget)
        desc.target = cleanPath(QString::fromStdString(rancha::splitChapterTarget(*item->target).path)).toStdString();
      desc.snapshot = snapshotFor(current);
      descs->push_back(desc);
      for (const rancha::Item& child : items_)
        if (child.parentId && *child.parentId == current) stack.push_back(child.id);
    }
  }
  if (descs->empty()) return QStringLiteral("Nothing was selected.");
  QStringList syncRoots;
  for (const SyncSource& source : syncSources_) syncRoots << cleanPath(source.root);
  const QString managedRootQ = cleanPath(managedRootPath());
  const QString trashDirQ = cleanPath(trashRoot());
  const QString appDataQ = cleanPath(QString::fromStdString(rancha::utf8Of(rancha::dataPaths().root)));
  const QString homeQ = cleanPath(QDir::homePath());
  const QString rootQ = cleanPath(QDir::rootPath());
  const QString label = descs->size() == 1 ? QStringLiteral("Deleting “%1”…").arg(QString::fromStdString(descs->front().name))
                                           : QStringLiteral("Deleting %1 items…").arg(descs->size());
  fileBusyToken_ = token;
  setFileBusy(true, label);
  emit fileOperationStarted(token, QStringLiteral("delete"), label);
  syncEpoch_++;
  auto result = std::make_shared<DeleteResultData>();
  const qint64 now = static_cast<qint64>(rancha::files::nowMs());
  runTask(fileOpPool_, [this, token, descs, result, now, managedRootQ, trashDirQ, appDataQ, homeQ, rootQ, syncRoots] {
    rancha::files::TrashStore store(rancha::files::managedRoot());
    std::string loadError;
    if (!store.load(&loadError)) {
      result->error = "The Trash could not be opened: " + (loadError.empty() ? std::string("unknown error") : loadError);
      QMetaObject::invokeMethod(
          this, [this, token, result] {
            finishFileOperation(token, QStringLiteral("delete"), false, QString::fromStdString(result->error));
          }, Qt::QueuedConnection);
      return;
    }
    auto protectedTarget = [&](const QString& path) {
      const QString clean = cleanPath(path);
      if (clean.isEmpty()) return true;
      if (underPathQ(managedRootQ, clean) || underPathQ(trashDirQ, clean) || underPathQ(appDataQ, clean)) return true;
      if (underPathQ(clean, trashDirQ) || underPathQ(clean, appDataQ)) return true;
      if (samePathQ(clean, rootQ) || samePathQ(clean, homeQ)) return true;
      return false;
    };
    struct Candidate {
      const DeleteDesc* desc = nullptr;
      QString path;
    };
    std::vector<Candidate> candidates;
    for (const DeleteDesc& d : *descs) {
      if (!d.hasTarget) continue;
      const QString path = QString::fromStdString(d.target);
      if (protectedTarget(path)) continue;
      if (!rancha::pathInfoUtf8(d.target, true).exists) continue;  // already gone: only the library snapshot is kept
      candidates.push_back({&d, path});
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
      return a.path.size() < b.path.size();
    });
    std::vector<Candidate> units;
    for (const Candidate& c : candidates) {
      bool nested = false;
      for (const Candidate& u : units)
        if (samePathQ(c.path, u.path) || underPathQ(c.path, u.path)) {
          nested = true;
          break;
        }
      if (!nested) units.push_back(c);
    }
    auto rollback = [&] {
      for (auto it = result->created.rbegin(); it != result->created.rend(); ++it) {
        if (!it->storedPath.empty()) {
          std::string ignored;
          store.restore(it->id, std::nullopt, &ignored);
        } else {
          store.dropEntry(it->id);
        }
      }
      result->created.clear();
    };
    int done = 0;
    const int total = std::max(1, static_cast<int>(descs->size()));
    for (const Candidate& u : units) {
      const DeleteDesc& d = *u.desc;
      std::string moveError;
      auto entry = store.moveToTrash(rancha::pathFromUtf8(d.target), d.id, d.name, d.kind, d.snapshot.toStdString(), now, &moveError);
      if (!entry) {
        rollback();
        result->error = "Could not move “" + d.name + "” to the Trash: " + moveError;
        result->failedName = d.name;
        QMetaObject::invokeMethod(
            this, [this, token, result] {
              finishFileOperation(token, QStringLiteral("delete"), false, QString::fromStdString(result->error));
            }, Qt::QueuedConnection);
        return;
      }
      result->created.push_back(*entry);
      ++done;
      const QString text = QStringLiteral("Moving “%1” to Trash…").arg(QString::fromStdString(d.name));
      const double fraction = std::min(1.0, static_cast<double>(done) / total);
      QMetaObject::invokeMethod(
          this, [this, token, text, fraction] { emit fileOperationProgress(token, text, fraction); },
          Qt::QueuedConnection);
    }
    // Ancestors/descendants of moved entries are covered by their Trash entry; the rest (collections and
    // missing files with no file of their own) gets a snapshot-only entry.
    std::unordered_map<std::string, std::string> parentOf;
    std::unordered_map<std::string, std::vector<std::string>> childrenOf;
    for (const DeleteDesc& d : *descs) {
      if (d.parentId) parentOf[d.id] = *d.parentId;
      if (d.parentId) childrenOf[*d.parentId].push_back(d.id);
    }
    std::unordered_set<std::string> covered;
    for (const Candidate& u : units) {
      const DeleteDesc& d = *u.desc;
      std::optional<std::string> p = d.parentId;
      for (int guard = 0; p && guard < 128; ++guard) {
        covered.insert(*p);
        const auto up = parentOf.find(*p);
        if (up == parentOf.end()) break;
        p = up->second;
      }
      std::vector<std::string> stack{d.id};
      while (!stack.empty()) {
        const std::string current = stack.back();
        stack.pop_back();
        if (!covered.insert(current).second) continue;
        const auto kids = childrenOf.find(current);
        if (kids != childrenOf.end())
          for (const std::string& kid : kids->second) stack.push_back(kid);
      }
    }
    std::unordered_set<std::string> uncovered;
    for (const DeleteDesc& d : *descs)
      if (!covered.count(d.id)) uncovered.insert(d.id);
    for (const DeleteDesc& d : *descs) {
      if (!uncovered.count(d.id)) continue;
      if (d.parentId && uncovered.count(*d.parentId)) continue;
      std::string snapError;
      auto entry = store.addSnapshotOnly(d.id, d.name, d.kind, d.snapshot.toStdString(), now, &snapError);
      if (!entry) {
        rollback();
        result->error = "Could not update the Trash: " + snapError;
        QMetaObject::invokeMethod(
            this, [this, token, result] {
              finishFileOperation(token, QStringLiteral("delete"), false, QString::fromStdString(result->error));
            }, Qt::QueuedConnection);
        return;
      }
      result->created.push_back(*entry);
    }
    // Empty folders left behind by individually trashed files are removed from disk (never a watched root).
    for (const rancha::files::TrashEntry& entry : result->created) {
      if (entry.storedPath.empty()) continue;
      QString parent = QFileInfo(cleanPath(QString::fromStdString(entry.originalPath))).absolutePath();
      for (int guard = 0; guard < 64 && !parent.isEmpty(); ++guard) {
        const QString clean = cleanPath(parent);
        if (samePathQ(clean, managedRootQ) || samePathQ(clean, trashDirQ) || samePathQ(clean, appDataQ) ||
            samePathQ(clean, homeQ) || samePathQ(clean, rootQ))
          break;
        bool isRoot = false;
        for (const QString& root : syncRoots)
          if (samePathQ(clean, root)) {
            isRoot = true;
            break;
          }
        if (isRoot) break;
        std::error_code ec;
        const auto p = rancha::pathFromUtf8(clean.toStdString());
        if (!std::filesystem::is_directory(p, ec) || !std::filesystem::is_empty(p, ec) || ec) break;
        if (!std::filesystem::remove(p, ec) || ec) break;
        parent = QFileInfo(clean).absolutePath();
      }
    }
    result->ok = true;
    result->totalBytes = store.totalBytes();
    QMetaObject::invokeMethod(
        this,
        [this, token, descs, result] {
          // The database removal is quick (SQLite); if it fails, put the files back.
          std::vector<std::string> subtreeIds;
          subtreeIds.reserve(descs->size());
          for (const DeleteDesc& d : *descs) subtreeIds.push_back(d.id);
          try {
            const auto deleted = repo_->deleteMany(subtreeIds);
            if (deleted.deleted == 0) throw std::runtime_error("Nothing was deleted.");
          } catch (const std::exception& error) {
            const QString message = QStringLiteral("Could not remove the library entries: %1").arg(QString::fromUtf8(error.what()));
            if (!result->created.empty()) {
              const QString trashDirName = trashRoot();
              runTask(fileOpPool_, [this, token, result, message, trashDirName] {
                rancha::files::TrashStore store(rancha::files::managedRoot());
                store.load();
                for (auto it = result->created.rbegin(); it != result->created.rend(); ++it) {
                  if (!it->storedPath.empty()) {
                    std::string ignored;
                    store.restore(it->id, std::nullopt, &ignored);
                  } else {
                    store.dropEntry(it->id);
                  }
                }
                QMetaObject::invokeMethod(
                    this, [this, token, message] {
                      finishFileOperation(token, QStringLiteral("delete"), false, message);
                    }, Qt::QueuedConnection);
              });
              return;
            }
            finishFileOperation(token, QStringLiteral("delete"), false, message);
            return;
          }
          for (const std::string& id : subtreeIds) {
            groupTagAssignments_.remove(QString::fromStdString(id));
            markManifestItemDeleted(id);
          }
          QString tagsError;
          saveFolderTags(&tagsError);
          QJsonArray entryIds;
          QStringList names;
          for (const auto& entry : result->created) {
            entryIds.append(QString::fromStdString(entry.id));
            names << QString::fromStdString(entry.name);
          }
          QJsonObject operation;
          operation[QStringLiteral("type")] = QStringLiteral("trash");
          operation[QStringLiteral("label")] = names.size() == 1
              ? QStringLiteral("Restore “%1” from Trash").arg(names.first())
              : QStringLiteral("Restore %1 items from Trash").arg(names.size());
          operation[QStringLiteral("entryIds")] = entryIds;
          operation[QStringLiteral("at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
          pushUndo(operation);
          refreshTrashState();
          refresh();
          if (SongListModel* songs = SongListModel::instance()) songs->reload();
          const int count = static_cast<int>(result->created.size());
          setStatus(count == 1 ? QStringLiteral("Moved 1 item to Trash. It is kept for 30 days.")
                               : QStringLiteral("Moved %1 items to Trash. They are kept for 30 days.").arg(count));
          addActivity(QStringLiteral("delete"), QStringLiteral("Moved %1 to Trash (%2)")
              .arg(count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count),
                   formatBytes(static_cast<qint64>(result->totalBytes))));
          QVariantMap map;
          map[QStringLiteral("items")] = count;
          finishFileOperation(token, QStringLiteral("delete"), true, QString(), map);
        },
        Qt::QueuedConnection);
  });
  return {};
}

// ------------------------------------------------------------------ Trash restore / empty / purge

QString LibraryModel::restoreTrashAsync(const QString& entryId, const QString& token) {
  if (!repo_) return notOpen();
  if (!trash_) return QStringLiteral("The Trash is not available.");
  if (fileBusy_) return QStringLiteral("Another file operation is still running. Please wait for it to finish.");
  trash_->load();
  const std::string id = entryId.toStdString();
  rancha::files::TrashEntry entry;
  bool found = false;
  for (const auto& candidate : trash_->entries())
    if (candidate.id == id) {
      entry = candidate;
      found = true;
      break;
    }
  if (!found) return QStringLiteral("This Trash entry no longer exists.");
  const QString label = QStringLiteral("Restoring “%1”…").arg(QString::fromStdString(entry.name));
  fileBusyToken_ = token;
  setFileBusy(true, label);
  emit fileOperationStarted(token, QStringLiteral("restore"), label);
  syncEpoch_++;
  auto result = std::make_shared<std::pair<bool, std::string>>(false, std::string());
  runTask(fileOpPool_, [this, token, id, entry, result] {
    rancha::files::TrashStore store(rancha::files::managedRoot());
    std::string loadError;
    if (!store.load(&loadError)) {
      result->second = "The Trash could not be opened: " + (loadError.empty() ? std::string("unknown error") : loadError);
    } else {
      std::string moveError;
      auto restored = store.restore(id, std::nullopt, &moveError);
      if (!restored) {
        result->second = "Could not restore the file: " + moveError;
      } else {
        result->first = true;
        result->second = rancha::utf8Of(*restored);
      }
    }
    QMetaObject::invokeMethod(
        this,
        [this, token, entry, result] {
          if (!result->first) {
            finishFileOperation(token, QStringLiteral("restore"), false, QString::fromStdString(result->second));
            return;
          }
          const QString restoredPathQ = QString::fromStdString(result->second);
          QString snapshot = QString::fromStdString(entry.snapshot);
          const QString restoredPathForCheck = cleanPath(restoredPathQ);
          if (!entry.storedPath.empty() && !restoredPathForCheck.isEmpty() && !snapshot.isEmpty()) {
            const QString oldPathQ = cleanPath(QString::fromStdString(entry.originalPath));
            const std::string oldPath = oldPathQ.toStdString();
            const std::string newPath = restoredPathForCheck.toStdString();
            auto rewriteTarget = [&](QJsonObject& map) {
              const QString target = map.value(QStringLiteral("target")).toString();
              if (target.isEmpty()) return;
              const QString next = QString::fromStdString(
                  rewriteTargetPath(target.toStdString(), oldPathQ, restoredPathForCheck));
              if (next != target) map[QStringLiteral("target")] = next;
            };
            QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8());
            if (doc.isObject()) {
              QJsonObject root = doc.object();
              QJsonObject item = root.value(QStringLiteral("item")).toObject();
              rewriteTarget(item);
              root[QStringLiteral("item")] = item;
              QJsonArray descendants = root.value(QStringLiteral("descendants")).toArray();
              for (int i = 0; i < descendants.size(); ++i) {
                QJsonObject holder = descendants.at(i).toObject();
                QJsonObject child = holder.value(QStringLiteral("item")).toObject();
                rewriteTarget(child);
                holder[QStringLiteral("item")] = child;
                descendants[i] = holder;
              }
              root[QStringLiteral("descendants")] = descendants;
              snapshot = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
            }
          }
          QString error;
          const QString restoredId = snapshot.trimmed().isEmpty() ? QString() : restoreSnapshot(snapshot, &error);
          if (!error.isEmpty()) {
            if (!entry.storedPath.empty()) {
              runTask(fileOpPool_, [this, token, result, entry, error] {
                rancha::files::TrashStore store(rancha::files::managedRoot());
                store.load();
                std::string ignored;
                store.moveToTrash(rancha::pathFromUtf8(result->second), entry.itemId, entry.name, entry.kind,
                                  entry.snapshot, entry.deletedAt, &ignored);
                QMetaObject::invokeMethod(
                    this, [this, token, error] {
                      finishFileOperation(token, QStringLiteral("restore"), false,
                                          QStringLiteral("The library entry could not be restored: %1").arg(error));
                    }, Qt::QueuedConnection);
              });
              return;
            }
            finishFileOperation(token, QStringLiteral("restore"), false,
                                QStringLiteral("The library entry could not be restored: %1").arg(error));
            return;
          }
          if (!restoredId.isEmpty() && !restoredPathQ.isEmpty())
            restoreManifestItem(restoredId.toStdString(), cleanPath(restoredPathQ));
          if (!restoredId.isEmpty() && !snapshot.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8());
            if (doc.isObject()) {
              for (const QJsonValue& value : doc.object().value(QStringLiteral("descendants")).toArray()) {
                const QJsonObject child = value.toObject().value(QStringLiteral("item")).toObject();
                const QString childId = child.value(QStringLiteral("id")).toString();
                const QString childTarget = child.value(QStringLiteral("target")).toString();
                if (!childId.isEmpty() && !childTarget.isEmpty())
                  restoreManifestItem(childId.toStdString(), childTarget);
              }
            }
          }
          refreshTrashState();
          refresh();
          if (SongListModel* songs = SongListModel::instance()) songs->reload();
          setStatus(QStringLiteral("Restored “%1” from Trash.").arg(QString::fromStdString(entry.name)));
          addActivity(QStringLiteral("restore"), QStringLiteral("Restored “%1” from Trash").arg(QString::fromStdString(entry.name)));
          if (!syncPendingRoots_.isEmpty() && syncTimer_) syncTimer_->start(300);
          finishFileOperation(token, QStringLiteral("restore"), true, QString());
        },
        Qt::QueuedConnection);
  });
  return {};
}

QString LibraryModel::emptyTrashAsync(const QString& token) {
  if (!trash_) return QStringLiteral("The Trash is not available.");
  if (fileBusy_) return QStringLiteral("Another file operation is still running. Please wait for it to finish.");
  const QString label = QStringLiteral("Emptying the Trash…");
  fileBusyToken_ = token;
  setFileBusy(true, label);
  emit fileOperationStarted(token, QStringLiteral("empty-trash"), label);
  syncEpoch_++;
  auto result = std::make_shared<rancha::files::TrashPurgeResult>();
  runTask(fileOpPool_, [this, token, result] {
    rancha::files::TrashStore store(rancha::files::managedRoot());
    store.load();
    *result = store.emptyAll();
    QMetaObject::invokeMethod(
        this,
        [this, token, result] {
          for (int i = undoStack_.size() - 1; i >= 0; --i) {
            if (undoStack_.at(i).toObject().value(QStringLiteral("type")).toString() == QLatin1String("trash"))
              undoStack_.removeAt(i);
          }
          saveUndoStack();
          emit fileUndoChanged();
          refreshTrashState();
          const int count = result->entries;
          QString message;
          QString error;
          if (result->failed > 0) {
            error = QStringLiteral("%1 item(s) could not be permanently deleted%2. They were kept in the Trash; check the drive, permissions or running programs and try again.")
                        .arg(result->failed)
                        .arg(result->error.empty() ? QString() : QStringLiteral(": %1").arg(QString::fromStdString(result->error)));
            message = count > 0 ? QStringLiteral("Trash emptied partially: %1 deleted, %2 failed.").arg(count).arg(result->failed)
                                : QStringLiteral("Could not empty the Trash.");
            setStatus(message);
          } else {
            setStatus(QStringLiteral("Trash emptied: %1 permanently deleted.")
                          .arg(count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count)));
            addActivity(QStringLiteral("trash-empty"), QStringLiteral("Emptied the Trash (%1, %2 freed)")
                .arg(count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count),
                     formatBytes(static_cast<qint64>(result->bytes))));
          }
          QVariantMap map;
          map[QStringLiteral("entries")] = count;
          map[QStringLiteral("bytes")] = static_cast<qint64>(result->bytes);
          map[QStringLiteral("failed")] = result->failed;
          finishFileOperation(token, QStringLiteral("empty-trash"), error.isEmpty(), error, map);
        },
        Qt::QueuedConnection);
  });
  return {};
}

void LibraryModel::purgeTrashAsync(const QString& token) {
  if (!trash_ || fileBusy_) return;
  if (trash_->entries().empty()) {
    // Still check the index on disk: entries can be stale until loaded. A quick load on this local file is fine.
    trash_->load();
    if (trash_->entries().empty()) return;
  }
  fileBusyToken_ = token;
  setFileBusy(true, QStringLiteral("Cleaning up old Trash items…"));
  emit fileOperationStarted(token, QStringLiteral("purge"), QStringLiteral("Cleaning up old Trash items…"));
  syncEpoch_++;
  auto result = std::make_shared<rancha::files::TrashPurgeResult>();
  const auto now = static_cast<std::int64_t>(QDateTime::currentMSecsSinceEpoch());
  runTask(fileOpPool_, [this, token, result, now] {
    rancha::files::TrashStore store(rancha::files::managedRoot());
    store.load();
    *result = store.purgeExpired(now);
    QMetaObject::invokeMethod(
        this,
        [this, token, result] {
          if (result->entries > 0) {
            addActivity(QStringLiteral("trash-purge"),
                        QStringLiteral("Removed %1 older than 30 days from the Trash")
                            .arg(result->entries == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(result->entries)));
          }
          if (result->entries > 0 || result->failed > 0) refreshTrashState();
          QVariantMap map;
          map[QStringLiteral("entries")] = result->entries;
          map[QStringLiteral("failed")] = result->failed;
          const QString purgeError = result->failed > 0
              ? QStringLiteral("%1 old Trash item(s) could not be removed%2.")
                    .arg(result->failed)
                    .arg(result->error.empty() ? QString() : QStringLiteral(": %1").arg(QString::fromStdString(result->error)))
              : QString();
          finishFileOperation(token, QStringLiteral("purge"), purgeError.isEmpty(), purgeError, map);
        },
        Qt::QueuedConnection);
  });
}

// ------------------------------------------------------------------ Rename on disk

QString LibraryModel::renameFileAsync(const QString& id, const QString& newNameRaw, const QString& token) {
  if (!repo_) return notOpen();
  if (fileBusy_) return QStringLiteral("Another file operation is still running. Please wait for it to finish.");
  const rancha::Item* item = find(id.toStdString());
  if (!item) return QStringLiteral("This item is no longer in the library.");
  if (item->shortcutOf) return QStringLiteral("Shortcuts point at their original file; rename the original instead.");
  if (!item->target || item->target->empty()) return QStringLiteral("This item has no file to rename.");
  const rancha::ChapterTarget split = rancha::splitChapterTarget(*item->target);
  const QString oldRaw = cleanPath(QString::fromStdString(split.path));
  const QString trimmed = newNameRaw.trimmed();
  if (trimmed.isEmpty()) return QStringLiteral("Type a new name.");
  if (trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\')) || trimmed == QLatin1String("..") ||
      trimmed == QLatin1String("."))
    return QStringLiteral("A name cannot contain a folder separator.");
  const QFileInfo oldInfo(oldRaw);  // path-only: no disk access on the GUI thread
  const QString newPath = cleanPath(oldInfo.absolutePath() + QLatin1Char('/') + trimmed);
  if (samePathQ(newPath, oldRaw)) return QStringLiteral("The name is unchanged.");
  const bool oldIsDir = item->kind == rancha::ItemKind::Collection;
  const std::string oldStd = oldRaw.toStdString();
  const std::string newStd = newPath.toStdString();
  const QString oldScanName = QString::fromStdString(rancha::nameFromPath(oldStd, oldIsDir));
  const bool autoName = QString::fromStdString(item->name) == oldScanName;
  const QString newScanName = QString::fromStdString(rancha::nameFromPath(newStd, oldIsDir));
  std::vector<rancha::FileRecordUpdate> updates;
  QJsonArray undoEntries;
  for (const rancha::Item& candidate : items_) {
    if (candidate.shortcutOf || !candidate.target || candidate.target->empty()) continue;
    const std::string& target = *candidate.target;
    const rancha::ChapterTarget cs = rancha::splitChapterTarget(target);
    if (!underPathQ(QString::fromStdString(cs.path), oldRaw)) continue;
    const std::string nextTarget = rewriteTargetPath(target, oldRaw, newPath);
    rancha::FileRecordUpdate update;
    update.id = candidate.id;
    update.target = nextTarget;
    if (candidate.id == item->id && autoName) update.name = newScanName.toStdString();
    update.fileState = "available";
    update.missingSince = 0;
    updates.push_back(update);
    QJsonObject undo;
    undo[QStringLiteral("id")] = QString::fromStdString(candidate.id);
    undo[QStringLiteral("fromTarget")] = QString::fromStdString(target);
    undo[QStringLiteral("toTarget")] = QString::fromStdString(nextTarget);
    if (candidate.id == item->id) {
      undo[QStringLiteral("oldName")] = QString::fromStdString(candidate.name);
      undo[QStringLiteral("newName")] = autoName ? newScanName : QString::fromStdString(candidate.name);
    }
    undoEntries.append(undo);
  }
  const QString itemId = QString::fromStdString(item->id);
  const QString itemName = QString::fromStdString(item->name);
  const QString label = QStringLiteral("Renaming “%1”…").arg(oldInfo.fileName());
  fileBusyToken_ = token;
  setFileBusy(true, label);
  emit fileOperationStarted(token, QStringLiteral("rename"), label);
  syncEpoch_++;
  auto result = std::make_shared<std::pair<bool, std::string>>(false, std::string());
  runTask(fileOpPool_, [this, token, oldRaw, newPath, oldStd, newStd, newScanName, autoName, updates, undoEntries, oldInfo, trimmed, result, itemId, itemName] {
    std::string moveError;
    if (!rancha::files::movePath(rancha::pathFromUtf8(oldStd), rancha::pathFromUtf8(newStd), &moveError)) {
      result->second = moveError;
    } else {
      result->first = true;
    }
    QMetaObject::invokeMethod(
        this,
        [this, token, oldRaw, newPath, newScanName, autoName, updates, undoEntries, oldInfo, trimmed, result, itemId, itemName] {
          if (!result->first) {
            finishFileOperation(token, QStringLiteral("rename"), false,
                                QStringLiteral("Could not rename the file: %1").arg(QString::fromStdString(result->second)));
            return;
          }
          try {
            repo_->updateFileRecords(updates);
          } catch (const std::exception& error) {
            const QString message = QStringLiteral("Could not update the library: %1").arg(QString::fromUtf8(error.what()));
            runTask(fileOpPool_, [this, token, oldRaw, newPath, message] {
              std::string ignored;
              rancha::files::movePath(rancha::pathFromUtf8(newPath.toStdString()),
                                      rancha::pathFromUtf8(oldRaw.toStdString()), &ignored);
              QMetaObject::invokeMethod(
                  this, [this, token, message] {
                    finishFileOperation(token, QStringLiteral("rename"), false, message);
                  }, Qt::QueuedConnection);
            });
            return;
          }
          rewriteManifestsForPath(oldRaw, newPath, autoName ? newScanName : QString());
          QJsonObject operation;
          operation[QStringLiteral("type")] = QStringLiteral("move");
          operation[QStringLiteral("label")] = QStringLiteral("Rename “%1” to “%2”").arg(oldInfo.fileName(), trimmed);
          QJsonArray renameTops;
          QJsonObject top;
          top[QStringLiteral("from")] = oldRaw;
          top[QStringLiteral("to")] = newPath;
          top[QStringLiteral("rootId")] = itemId;
          top[QStringLiteral("oldName")] = itemName;
          renameTops.append(top);
          operation[QStringLiteral("topMoves")] = renameTops;
          operation[QStringLiteral("entries")] = undoEntries;
          operation[QStringLiteral("at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
          pushUndo(operation);
          refresh();
          if (SongListModel* songs = SongListModel::instance()) songs->reload();
          setStatus(QStringLiteral("Renamed to “%1”.").arg(trimmed));
          addActivity(QStringLiteral("rename"), QStringLiteral("Renamed “%1” to “%2”").arg(oldInfo.fileName(), trimmed));
          finishFileOperation(token, QStringLiteral("rename"), true, QString());
        },
        Qt::QueuedConnection);
  });
  return {};
}

// ------------------------------------------------------------------ Physical Move / Copy

namespace {

struct MoveRootPlan {
  std::string id;
  rancha::ItemKind kind = rancha::ItemKind::Collection;
  std::string name;
  QString oldPath;
  QString destFolder;
  QString oldScanName;
  QString newScanName;
  bool autoName = false;
  bool isDir = false;
  bool fromTarget = false;
  bool hasChapter = false;
  std::string chapter;
  std::string oldRawTarget;
  std::optional<std::string> oldParent;
  std::vector<rancha::Item> copyNodes;
  std::vector<rancha::Item> affected;
  std::vector<std::pair<std::string, QString>> collectionDirs;
  QString newPath;
};

struct MovePlan {
  std::vector<MoveRootPlan> roots;
  bool copy = false;
  int skipped = 0;
};

struct MoveWorkerData {
  bool ok = true;
  std::string error;
};

}  // namespace

QVariantList LibraryModel::moveTargets(const QStringList& ids) const {
  std::unordered_set<std::string> forbidden;
  std::optional<std::string> commonParent;
  bool first = true, same = true;
  bool allAudio = true, allVideo = true, allReadable = true, allLaunchable = true, anyFile = false;
  int count = 0;
  for (const QString& qid : ids) {
    const rancha::Item* item = find(qid.toStdString());
    if (!item || item->shortcutOf) continue;
    if (rancha::isProtectedSection(item->id, item->parentId)) continue;
    ++count;
    anyFile = true;
    if (item->kind != rancha::ItemKind::Audio) allAudio = false;
    if (item->kind != rancha::ItemKind::Video) allVideo = false;
    if (item->kind != rancha::ItemKind::Readable) allReadable = false;
    if (item->kind != rancha::ItemKind::Launchable) allLaunchable = false;
    const std::string parent = item->parentId.value_or(std::string());
    if (first) commonParent = parent;
    else if (commonParent != parent) same = false;
    first = false;
    if (item->kind != rancha::ItemKind::Collection) continue;
    std::vector<std::string> stack{item->id};
    while (!stack.empty()) {
      const std::string current = stack.back();
      stack.pop_back();
      if (!forbidden.insert(current).second) continue;
      for (const rancha::Item& child : items_)
        if (child.parentId && *child.parentId == current) stack.push_back(child.id);
    }
  }
  if (count == 0) return {};
  const std::string current = same && commonParent ? *commonParent : std::string("\x01");
  QVariantList list;
  auto addSection = [&](const char* id, const char* fallback, bool compatible) {
    if (!compatible) return;
    QString name = QString::fromLatin1(fallback);
    for (const rancha::Item& candidate : items_)
      if (candidate.id == id && candidate.kind == rancha::ItemKind::Collection) {
        name = QString::fromStdString(candidate.name);
        break;
      }
    list.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(id)},
                            {QStringLiteral("name"), name},
                            {QStringLiteral("depth"), 1},
                            {QStringLiteral("current"), current == id},
                            {QStringLiteral("section"), true}});
  };
  addSection("music", "Music", allAudio);
  addSection("video", "Video", allVideo);
  addSection("reading", "Reading", allReadable);
  addSection("games", "Games", allLaunchable);
  addSection("apps", "Applications", allLaunchable);
  const std::function<void(const std::string&, int)> walk = [&](const std::string& parent, int depth) {
    std::vector<std::size_t> childIndexes;
    for (std::size_t i = 0; i < items_.size(); ++i) {
      const rancha::Item& item = items_[i];
      if (item.kind != rancha::ItemKind::Collection || item.shortcutOf) continue;
      if (item.parentId.value_or(std::string()) != parent) continue;
      childIndexes.push_back(i);
    }
    std::sort(childIndexes.begin(), childIndexes.end(), [&](std::size_t a, std::size_t b) {
      return QString::fromStdString(items_[a].name).localeAwareCompare(QString::fromStdString(items_[b].name)) < 0;
    });
    for (std::size_t i : childIndexes) {
      const rancha::Item& folder = items_[i];
      if (rancha::isProtectedSection(folder.id, folder.parentId)) continue;
      if (!forbidden.count(folder.id)) {
        const QString disk = diskCollectionFolder(folder.id);
        if (!disk.isEmpty()) {
          list.append(QVariantMap{{QStringLiteral("id"), QString::fromStdString(folder.id)},
                                  {QStringLiteral("name"), QString::fromStdString(folder.name)},
                                  {QStringLiteral("depth"), depth},
                                  {QStringLiteral("current"), folder.id == current},
                                  {QStringLiteral("folder"), disk}});
        }
      }
      walk(folder.id, depth + 1);
    }
  };
  walk({}, 1);
  return list;
}

QString LibraryModel::moveCopyAsync(const QStringList& ids, const QString& targetCollection, const QString& folder,
                                    bool copy, const QString& token) {
  if (!repo_) return notOpen();
  if (fileBusy_) return QStringLiteral("Another file operation is still running. Please wait for it to finish.");
  const QString folderOverride = cleanFolderInput(folder);
  const std::string targetId = targetCollection.toStdString();
  const rancha::Item* targetItem = targetId.empty() ? nullptr : find(targetId);
  if (!targetId.empty()) {
    if (!targetItem || targetItem->kind != rancha::ItemKind::Collection || targetItem->shortcutOf)
      return QStringLiteral("Choose a collection to move or copy into.");
  }
  // The destination collection cannot be one of the selected collections or inside one.
  if (targetItem) {
    std::unordered_set<std::string> selectedIds;
    for (const QString& qid : ids)
      if (const rancha::Item* item = find(qid.toStdString())) selectedIds.insert(item->id);
    const rancha::Item* walkTarget = targetItem;
    for (int guard = 0; walkTarget && walkTarget->parentId && guard < 128; ++guard) {
      if (selectedIds.count(*walkTarget->parentId))
        return QStringLiteral("A collection cannot be moved or copied into itself.");
      const auto up = byId_.find(*walkTarget->parentId);
      if (up == byId_.end()) break;
      walkTarget = &items_[up->second];
    }
    if (selectedIds.count(targetItem->id) && targetItem->kind == rancha::ItemKind::Collection)
      return QStringLiteral("A collection cannot be moved or copied into itself.");
  }
  auto sectionFolderFor = [&](const rancha::Item& item, QString* error) -> QString {
    const std::string& id = targetId;
    auto required = [&](rancha::ItemKind kind, const char* label) -> bool {
      if (item.kind == kind) return true;
      if (error) *error = QStringLiteral("Only %1 items can be moved to the %1 section.").arg(QLatin1String(label));
      return false;
    };
    if (id == "music") {
      if (!required(rancha::ItemKind::Audio, "music")) return {};
      return cleanPath(QString::fromStdString(rancha::utf8Of(
          rancha::files::managedSectionFolder(item.kind, id, rancha::files::managedRoot()))));
    }
    if (id == "video") {
      if (!required(rancha::ItemKind::Video, "video")) return {};
      return cleanPath(QString::fromStdString(rancha::utf8Of(
          rancha::files::managedSectionFolder(item.kind, id, rancha::files::managedRoot()))));
    }
    if (id == "reading") {
      if (!required(rancha::ItemKind::Readable, "reading")) return {};
      return cleanPath(QString::fromStdString(rancha::utf8Of(
          rancha::files::managedSectionFolder(item.kind, id, rancha::files::managedRoot()))));
    }
    if (id == "games" || id == "apps") {
      if (!required(rancha::ItemKind::Launchable, "game")) return {};
      return cleanPath(QString::fromStdString(rancha::utf8Of(
          rancha::files::managedSectionFolder(item.kind, id, rancha::files::managedRoot()))));
    }
    const QString disk = diskCollectionFolder(id);
    if (disk.isEmpty()) {
      if (error)
        *error = QStringLiteral("The collection “%1” is not a folder on disk. Use “Add shortcut to collection…” instead.")
                     .arg(QString::fromStdString(targetItem ? targetItem->name : std::string()));
    }
    return disk;
  };
  auto resolveDest = [&](const rancha::Item& item, QString* error) -> QString {
    if (!folderOverride.isEmpty()) return folderOverride;
    if (!targetId.empty()) return sectionFolderFor(item, error);
    if (error) *error = QStringLiteral("Choose a destination folder or collection.");
    return {};
  };

  auto plan = std::make_shared<MovePlan>();
  plan->copy = copy;
  for (const QString& qid : ids) {
    const rancha::Item* item = find(qid.toStdString());
    if (!item) continue;
    if (item->shortcutOf) {
      plan->skipped++;
      continue;
    }
    if (rancha::isProtectedSection(item->id, item->parentId))
      return QStringLiteral("The main sections cannot be moved or copied.");
    QString error;
    QString oldPath;
    bool isDir = false;
    if (item->kind == rancha::ItemKind::Collection) {
      oldPath = diskCollectionFolder(item->id);
      if (oldPath.isEmpty())
        return QStringLiteral("The collection “%1” is not a folder on disk, so it cannot be %2 on disk.")
            .arg(QString::fromStdString(item->name), copy ? QStringLiteral("copied") : QStringLiteral("moved"));
      isDir = true;
    } else if (item->target && !item->target->empty()) {
      const rancha::ChapterTarget split = rancha::splitChapterTarget(*item->target);
      oldPath = cleanPath(QString::fromStdString(split.path));
      isDir = false;
    } else {
      return QStringLiteral("“%1” has no file or folder on disk to %2.")
          .arg(QString::fromStdString(item->name), copy ? QStringLiteral("copy") : QStringLiteral("move"));
    }
    const QString destFolder = resolveDest(*item, &error);
    if (!error.isEmpty()) return error;
    if (destFolder.isEmpty()) return QStringLiteral("Choose a destination folder.");
    const QString fileName = QFileInfo(oldPath).fileName();
    const QString directDest = cleanPath(destFolder + QLatin1Char('/') + fileName);
    if (!copy) {
      if (isDir && (samePathQ(destFolder, oldPath) || underPathQ(destFolder, oldPath)))
        return QStringLiteral("A folder cannot be moved into itself.");
      if (samePathQ(directDest, oldPath)) {
        plan->skipped++;
        continue;
      }
    }
    MoveRootPlan root;
    root.id = item->id;
    root.kind = item->kind;
    root.name = item->name;
    root.oldPath = oldPath;
    root.destFolder = destFolder;
    root.isDir = isDir;
    root.oldParent = item->parentId;
    root.fromTarget = item->target.has_value() && !item->target->empty();
    if (root.fromTarget) {
      const rancha::ChapterTarget split = rancha::splitChapterTarget(*item->target);
      root.oldRawTarget = *item->target;
      root.hasChapter = split.chapter.has_value();
      root.chapter = split.chapter.value_or(std::string());
    }
    root.oldScanName = QString::fromStdString(rancha::nameFromPath(oldPath.toStdString(), isDir));
    root.autoName = QString::fromStdString(item->name) == root.oldScanName;
    // All items whose paths travel with this root.
    for (const rancha::Item& candidate : items_) {
      if (candidate.shortcutOf) continue;
      if (candidate.id == item->id) {
        root.affected.push_back(candidate);
        continue;
      }
      if (!candidate.target || candidate.target->empty()) continue;
      const QString pathPart = QString::fromStdString(rancha::splitChapterTarget(*candidate.target).path);
      if (underPathQ(pathPart, oldPath)) root.affected.push_back(candidate);
    }
    // Subtree for copy (and collection directories for manifests): root first, then children.
    std::vector<std::string> stack{item->id};
    std::unordered_set<std::string> seen{item->id};
    while (!stack.empty()) {
      const std::string current = stack.front();
      stack.erase(stack.begin());
      const auto found = byId_.find(current);
      if (found == byId_.end()) continue;
      const rancha::Item& node = items_[found->second];
      if (!node.shortcutOf) root.copyNodes.push_back(node);
      if (node.kind == rancha::ItemKind::Collection && !node.shortcutOf) {
        const QString folderPath = node.id == item->id && item->kind == rancha::ItemKind::Collection
            ? oldPath : diskCollectionFolder(node.id);
        if (!folderPath.isEmpty() && (samePathQ(folderPath, oldPath) || underPathQ(folderPath, oldPath)))
          root.collectionDirs.emplace_back(node.id, folderPath);
      }
      for (const rancha::Item& child : items_) {
        if (!child.parentId || *child.parentId != current) continue;
        if (!seen.insert(child.id).second) continue;
        stack.push_back(child.id);
      }
    }
    plan->roots.push_back(std::move(root));
  }
  if (plan->roots.empty()) {
    if (plan->skipped > 0)
      return copy ? QStringLiteral("Nothing to copy.") : QStringLiteral("The items are already in that folder.");
    return QStringLiteral("Nothing was selected.");
  }
  const int rootCount = static_cast<int>(plan->roots.size());
  const QString verb = copy ? QStringLiteral("Copying") : QStringLiteral("Moving");
  const QString label = rootCount == 1
      ? QStringLiteral("%1 “%2”…").arg(verb, QString::fromStdString(plan->roots.front().name))
      : QStringLiteral("%1 %2 items…").arg(verb).arg(rootCount);
  fileBusyToken_ = token;
  setFileBusy(true, label);
  emit fileOperationStarted(token, copy ? QStringLiteral("copy") : QStringLiteral("move"), label);
  syncEpoch_++;
  auto worker = std::make_shared<MoveWorkerData>();
  runTask(fileOpPool_, [this, token, plan, worker, copy, targetId, targetCollection, folderOverride, rootCount, label] {
    int done = 0;
    const int total = std::max(1, static_cast<int>(plan->roots.size()));
    for (MoveRootPlan& root : plan->roots) {
      if (!root.destFolder.isEmpty()) {
        std::error_code folderEc;
        if (!std::filesystem::is_directory(rancha::pathFromUtf8(root.destFolder.toStdString()), folderEc)) {
          worker->ok = false;
          worker->error = "The destination folder does not exist: " + root.destFolder.toStdString();
          QMetaObject::invokeMethod(
              this, [this, token, copy, worker] {
                finishFileOperation(token, copy ? QStringLiteral("copy") : QStringLiteral("move"), false,
                                    QString::fromStdString(worker->error));
              }, Qt::QueuedConnection);
          return;
        }
      }
      const QString fileName = QFileInfo(root.oldPath).fileName();
      QString destination = cleanPath(root.destFolder + QLatin1Char('/') + fileName);
      std::error_code ec;
      if (copy) {
        destination = QString::fromStdString(rancha::utf8Of(rancha::files::uniqueDestination(
            rancha::pathFromUtf8(root.destFolder.toStdString()), fileName.toStdString(), root.isDir)));
      } else if (std::filesystem::exists(rancha::pathFromUtf8(destination.toStdString()), ec)) {
        destination = QString::fromStdString(rancha::utf8Of(rancha::files::uniqueDestination(
            rancha::pathFromUtf8(root.destFolder.toStdString()), fileName.toStdString(), root.isDir)));
      }
      if (copy ? !rancha::files::copyPath(rancha::pathFromUtf8(root.oldPath.toStdString()),
                                          rancha::pathFromUtf8(destination.toStdString()), &worker->error)
               : !rancha::files::movePath(rancha::pathFromUtf8(root.oldPath.toStdString()),
                                          rancha::pathFromUtf8(destination.toStdString()), &worker->error)) {
        worker->ok = false;
        worker->error = "“" + root.name + "”: " + worker->error;
        // Roll back the roots already changed so a failure is all-or-nothing.
        for (auto it = plan->roots.begin(); &*it != &root; ++it) {
          if (it->newPath.isEmpty()) continue;
          std::string rollbackError;
          if (copy) {
            std::error_code rec;
            std::filesystem::remove_all(rancha::pathFromUtf8(it->newPath.toStdString()), rec);
            if (rec) rollbackError = rec.message();
          } else if (!rancha::files::movePath(rancha::pathFromUtf8(it->newPath.toStdString()),
                                              rancha::pathFromUtf8(it->oldPath.toStdString()), &rollbackError)) {
            worker->error += " (Rollback problem: " + rollbackError + ")";
          }
          it->newPath.clear();
        }
        QMetaObject::invokeMethod(
            this, [this, token, copy, worker] {
              finishFileOperation(token, copy ? QStringLiteral("copy") : QStringLiteral("move"), false,
                                  QString::fromStdString(worker->error));
            }, Qt::QueuedConnection);
        return;
      }
      root.newPath = destination;
      ++done;
      const QString text = rootCount == 1
          ? label
          : (copy ? QStringLiteral("Copying “%1”…") : QStringLiteral("Moving “%1”…")).arg(QString::fromStdString(root.name));
      const double fraction = std::min(1.0, static_cast<double>(done) / total);
      QMetaObject::invokeMethod(
          this, [this, token, text, fraction] { emit fileOperationProgress(token, text, fraction); },
          Qt::QueuedConnection);
    }
    QMetaObject::invokeMethod(
        this,
        [this, token, plan, copy, targetId, targetCollection, folderOverride, rootCount] {
          const QString manifestsDir = QString::fromStdString(
              rancha::utf8Of(rancha::files::manifestsFolder(rancha::dataPaths().root)));
          struct ManifestAdd {
            std::string itemId;
            std::string collectionId;
            QString path;
            bool isDir = false;
          };
          std::vector<ManifestAdd> manifestAdds;
          QStringList removePaths;
          std::unordered_set<std::string> removeIds;
          std::unordered_set<std::string> removeCollectionIds;
          QStringList touchedSyncRoots;
          auto pathPartOfTarget = [](const std::string& target) {
            return cleanPath(QString::fromStdString(rancha::splitChapterTarget(target).path));
          };

          // Move: update database records and build undo data.
          std::vector<rancha::FileRecordUpdate> updates;
          QJsonArray records;
          QJsonArray topMoves;
          struct CopyCreated {
            std::string id;
            std::string oldId;
            QString path;
            std::string collectionId;
            bool isDir = false;
          };
          std::vector<CopyCreated> copyCreated;
          std::vector<std::string> createdIds;
          QStringList copyNewPaths;
          int operationCount = rootCount;
          try {
            for (MoveRootPlan& root : plan->roots) {
              if (!copy) {
                QJsonObject top;
                top[QStringLiteral("from")] = root.oldPath;
                top[QStringLiteral("to")] = root.newPath;
                top[QStringLiteral("rootId")] = QString::fromStdString(root.id);
                top[QStringLiteral("oldName")] = QString::fromStdString(root.name);
                const QString newScanName = QString::fromStdString(rancha::nameFromPath(root.newPath.toStdString(), root.isDir));
                top[QStringLiteral("newName")] = root.autoName ? newScanName : QString::fromStdString(root.name);
                topMoves.append(top);
                removePaths << root.oldPath;
                removeIds.insert(root.id);
                std::unordered_set<std::string> updatedIds;
                for (const rancha::Item& candidate : root.affected) {
                  if (!updatedIds.insert(candidate.id).second) continue;
                  rancha::FileRecordUpdate update;
                  update.id = candidate.id;
                  if (candidate.target && !candidate.target->empty()) {
                    const std::string nextTarget = rewriteTargetPath(*candidate.target, root.oldPath, root.newPath);
                    update.target = nextTarget;
                    if (!samePathQ(pathPartOfTarget(*candidate.target), pathPartOfTarget(nextTarget)))
                      manifestAdds.push_back({candidate.id, {}, pathPartOfTarget(nextTarget), false});
                    QJsonObject rec;
                    rec[QStringLiteral("id")] = QString::fromStdString(candidate.id);
                    rec[QStringLiteral("fromTarget")] = QString::fromStdString(*candidate.target);
                    rec[QStringLiteral("toTarget")] = QString::fromStdString(nextTarget);
                    rec[QStringLiteral("oldName")] = QString::fromStdString(candidate.name);
                    QString newName = QString::fromStdString(candidate.name);
                    if (candidate.id == root.id && root.autoName) {
                      const QString scan = QString::fromStdString(rancha::nameFromPath(
                          rancha::splitChapterTarget(nextTarget).path,
                          QFileInfo(root.newPath).isDir()));
                      if (scan != candidate.name) {
                        newName = scan;
                        update.name = scan.toStdString();
                      }
                    }
                    rec[QStringLiteral("newName")] = newName;
                    records.append(rec);
                  }
                  if (candidate.id == root.id) {
                    if (!targetId.empty()) {
                      if (candidate.parentId != std::optional<std::string>(targetId)) {
                        update.parentId = targetId;
                        QJsonObject rec;
                        rec[QStringLiteral("id")] = QString::fromStdString(candidate.id);
                        rec[QStringLiteral("oldParent")] = candidate.parentId
                            ? QJsonValue(QString::fromStdString(*candidate.parentId)) : QJsonValue(QJsonValue::Null);
                        rec[QStringLiteral("newParent")] = QString::fromStdString(targetId);
                        rec[QStringLiteral("parentOnly")] = true;
                        records.append(rec);
                      }
                    }
                    if (root.kind == rancha::ItemKind::Collection && root.autoName) {
                      const QString scan = QString::fromStdString(rancha::nameFromPath(root.newPath.toStdString(), true));
                      if (scan != candidate.name) update.name = scan.toStdString();
                    }
                  }
                  update.fileState = "available";
                  update.missingSince = 0;
                  updates.push_back(update);
                }
                // Directory manifest entries for collections inside the moved folder.
                for (const auto& dir : root.collectionDirs) {
                  const QString newDir = QString::fromStdString(rewriteTargetPath(dir.second.toStdString(), root.oldPath, root.newPath));
                  manifestAdds.push_back({{}, dir.first, cleanPath(newDir), true});
                }
                // A moved watched source root keeps watching its new place.
                for (SyncSource& source : syncSources_) {
                  const QString oldRoot = cleanPath(source.root);
                  if (!underPathQ(oldRoot, root.oldPath)) continue;
                  const QString newRoot = cleanPath(root.newPath + oldRoot.mid(cleanPath(root.oldPath).size()));
                  const QString oldManifest = manifestsDir + QLatin1Char('/') +
                      QString::fromStdString(rancha::files::manifestKey(oldRoot.toStdString(), source.content.toStdString())) +
                      QStringLiteral(".json");
                  QFile::remove(oldManifest);
                  source.root = newRoot;
                  {
                    const rancha::PathInfo info = rancha::pathInfoUtf8(newRoot.toStdString());
                    source.rootId = (!rancha::kWindowsPaths && info.exists)
                        ? QStringLiteral("%1:%2").arg(static_cast<qulonglong>(info.device)).arg(static_cast<qulonglong>(info.inode))
                        : QString();
                  }
                  source.volumeId = QString::fromStdString(rancha::volumeIdentityUtf8(newRoot.toStdString()));
                  touchedSyncRoots << newRoot;
                }
                removeCollectionIds.insert(root.id);
              } else {
                // Copy: create the library items for the copied files/folder subtree.
                std::unordered_map<std::string, std::string> idMap;
                auto duplicatePicture = [&](const std::optional<std::string>& name) -> std::optional<std::string> {
                  if (!name || !covers_) return std::nullopt;
                  try {
                    const auto path = covers_->pathOf(*name);
                    if (!path) return std::nullopt;
                    QFile file(QString::fromStdString(rancha::utf8Of(*path)));
                    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
                    const QByteArray bytes = file.readAll();
                    file.close();
                    if (bytes.isEmpty()) return std::nullopt;
                    const std::string added = covers_->add(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
                    return added.empty() ? std::nullopt : std::optional<std::string>(added);
                  } catch (...) {
                    return std::nullopt;
                  }
                };
                for (const rancha::Item& node : root.copyNodes) {
                  rancha::NewItem input;
                  if (node.id == root.id) {
                    if (!targetId.empty()) input.parentId = targetId;
                    else input.parentId = node.parentId;
                  } else if (node.parentId) {
                    const auto parentFound = idMap.find(*node.parentId);
                    if (parentFound != idMap.end()) input.parentId = parentFound->second;
                    else continue;  // its parent was skipped
                  }
                  input.kind = node.kind;
                  input.name = node.name;
                  if (!node.description.empty()) input.description = node.description;
                  if (node.target && !node.target->empty()) {
                    const std::string nextTarget = rewriteTargetPath(*node.target, root.oldPath, root.newPath);
                    input.target = nextTarget;
                  }
                  input.tags = node.tags;
                  input.hue = node.hue;
                  if (const auto cover = duplicatePicture(node.coverFile)) input.coverFile = *cover;
                  if (const auto wallpaper = duplicatePicture(node.wallpaperFile)) input.wallpaperFile = *wallpaper;
                  if (node.emulator) input.emulator = node.emulator;
                  if (node.core) input.core = node.core;
                  input.isFavorite = node.isFavorite;
                  input.isDone = node.isDone;
                  input.fileState = "available";
                  const rancha::Item created = repo_->createItem(input);
                  idMap[node.id] = created.id;
                  createdIds.push_back(created.id);
                  if (repo_) {
                    try {
                      if (const auto reading = repo_->getReadingState(node.id)) repo_->saveReadingState(created.id, *reading);
                    } catch (const std::exception&) {
                    }
                  }
                  if (input.target) {
                    const QString newFile = pathPartOfTarget(*input.target);
                    copyNewPaths << newFile;
                    manifestAdds.push_back({created.id, {}, newFile, false});
                // A copied file still inside the same folder keeps the tree collection mapping; nothing extra needed.
                  }
                }
                // Collection directories: root + nested collections (mapped to the new collection ids).
                for (const auto& dir : root.collectionDirs) {
                  const auto mapped = idMap.find(dir.first);
                  if (mapped == idMap.end()) continue;
                  const QString newDir = QString::fromStdString(rewriteTargetPath(dir.second.toStdString(), root.oldPath, root.newPath));
                  manifestAdds.push_back({{}, mapped->second, cleanPath(newDir), true});
                  touchedSyncRoots << cleanPath(newDir);
                }
                if (root.isDir) copyNewPaths << root.newPath;
              }
            }
            if (!copy && !updates.empty()) repo_->updateFileRecords(updates);
          } catch (const std::exception& error) {
            const QString message = copy
                ? QStringLiteral("The files were copied, but the library could not be updated: %1").arg(QString::fromUtf8(error.what()))
                : QStringLiteral("The files were moved, but the library could not be updated: %1").arg(QString::fromUtf8(error.what()));
            if (!copy) {
              runTask(fileOpPool_, [this, token, plan, message] {
                for (auto it = plan->roots.rbegin(); it != plan->roots.rend(); ++it) {
                  if (it->newPath.isEmpty()) continue;
                  std::string ignored;
                  rancha::files::movePath(rancha::pathFromUtf8(it->newPath.toStdString()),
                                          rancha::pathFromUtf8(it->oldPath.toStdString()), &ignored);
                }
                QMetaObject::invokeMethod(
                    this, [this, token, message] {
                      finishFileOperation(token, QStringLiteral("move"), false, message);
                    }, Qt::QueuedConnection);
              });
            } else {
              if (!createdIds.empty()) {
                try { repo_->deleteMany(createdIds); } catch (const std::exception&) {}
              }
              runTask(fileOpPool_, [this, token, copyNewPaths, message] {
                for (const QString& path : copyNewPaths) {
                  std::error_code ec;
                  const auto p = rancha::pathFromUtf8(path.toStdString());
                  if (!std::filesystem::is_directory(p, ec)) continue;
                  std::filesystem::remove_all(p, ec);
                }
                QMetaObject::invokeMethod(
                    this, [this, token, message] {
                      finishFileOperation(token, QStringLiteral("copy"), false, message);
                    }, Qt::QueuedConnection);
              });
            }
            return;
          }

          // ---- manifests: remove old entries, add new entries in watched roots (keeps sync from undoing it)
          try {
            const QDir manifestDir(manifestsDir);
            QMap<QString, rancha::files::SourceManifest> manifests;
            if (manifestDir.exists()) {
              const QFileInfoList files = manifestDir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files);
              for (const QFileInfo& info : files)
                manifests.insert(info.absoluteFilePath(),
                                 rancha::files::loadManifest(rancha::pathFromUtf8(info.absoluteFilePath().toStdString())));
            }
            if (!copy) {
              for (auto it = manifests.begin(); it != manifests.end(); ++it) {
                auto& entries = it.value().entries;
                entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const rancha::files::ManifestEntry& e) {
                  if (!e.itemId.empty() && removeIds.count(e.itemId)) return true;
                  if (!e.collectionId.empty() && removeCollectionIds.count(e.collectionId)) return true;
                  const QString abs = cleanPath(QString::fromStdString(e.absolutePath));
                  for (const QString& oldPath : removePaths)
                    if (underPathQ(abs, oldPath)) return true;
                  return false;
                }), entries.end());
                it.value().updatedAt = rancha::files::nowMs();
              }
            }
            for (const ManifestAdd& add : manifestAdds) {
              const SyncSource* source = nullptr;
              for (const SyncSource& candidate : syncSources_) {
                if (!underPathQ(add.path, candidate.root)) continue;
                if (!source || cleanPath(candidate.root).size() > cleanPath(source->root).size()) source = &candidate;
              }
              if (!source) continue;
              const QString filePath = manifestsDir + QLatin1Char('/') +
                  QString::fromStdString(rancha::files::manifestKey(cleanPath(source->root).toStdString(),
                                                                    source->content.toStdString())) +
                  QStringLiteral(".json");
              if (!manifests.contains(filePath)) {
                rancha::files::SourceManifest fresh;
                fresh.root = cleanPath(source->root).toStdString();
                fresh.content = source->content.toStdString();
                manifests.insert(filePath, fresh);
              }
              rancha::files::SourceManifest& manifest = manifests[filePath];
              manifest.root = cleanPath(QString::fromStdString(manifest.root)).toStdString();
              manifest.content = source->content.toStdString();
              const std::string key = pathKeyQ(add.path).toStdString();
              rancha::files::ManifestEntry* found = nullptr;
              for (auto& entry : manifest.entries) {
                if (pathKeyQ(QString::fromStdString(entry.absolutePath)).toStdString() == key) {
                  found = &entry;
                  break;
                }
              }
              if (!found) {
                manifest.entries.push_back({});
                found = &manifest.entries.back();
              }
              found->itemId = add.isDir ? std::string() : add.itemId;
              found->collectionId = add.isDir ? add.collectionId : std::string();
              found->absolutePath = add.path.toStdString();
              found->relativePath = rancha::relativeToUtf8(add.path.toStdString(), manifest.root);
              found->kind = add.isDir ? "directory" : "file";
              found->scanName = rancha::nameFromPath(add.path.toStdString(), add.isDir);
              found->info = rancha::pathInfoUtf8(add.path.toStdString(), true);
              if (add.isDir) {
                found->info.exists = true;
                found->info.isDirectory = true;
              } else {
                found->info.isDirectory = false;
              }
              found->state = "available";
              found->missingSince = 0;
              found->autoName = true;
              manifest.updatedAt = rancha::files::nowMs();
              touchedSyncRoots << cleanPath(source->root);
            }
            for (auto it = manifests.begin(); it != manifests.end(); ++it) {
              std::string saveError;
              rancha::files::saveManifest(rancha::pathFromUtf8(it.key().toStdString()), it.value(), &saveError);
            }
          } catch (const std::exception& error) {
            qWarning("Could not update the watched folder manifests: %s", error.what());
          }
          if (!touchedSyncRoots.isEmpty()) {
            if (!saveSyncSources()) {}
            refreshFolderWatch();
          }
          // A managed section folder that was just filled must be watched too (like "Add files" does).
          if (!targetId.empty() && folderOverride.isEmpty()) {
            for (const MoveRootPlan& root : plan->roots) {
              const QString clean = cleanPath(root.destFolder);
              if (underPathQ(clean, managedRootPath())) {
                ensureManagedSource(clean, targetCollection);
                break;
              }
            }
          }

          if (copy) {
            QJsonArray paths;
            for (const QString& path : copyNewPaths) paths.append(path);
            QJsonArray idsArray;
            for (const std::string& id : createdIds) idsArray.append(QString::fromStdString(id));
            QJsonObject operation;
            operation[QStringLiteral("type")] = QStringLiteral("copy");
            operation[QStringLiteral("label")] = QStringLiteral("Undo copy of %1")
                .arg(rootCount == 1 ? QStringLiteral("“%1”").arg(QString::fromStdString(plan->roots.front().name))
                                    : QStringLiteral("%1 items").arg(rootCount));
            operation[QStringLiteral("createdIds")] = idsArray;
            operation[QStringLiteral("newPaths")] = paths;
            operation[QStringLiteral("at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
            pushUndo(operation);
          } else {
            QJsonObject operation;
            operation[QStringLiteral("type")] = QStringLiteral("move");
            operation[QStringLiteral("label")] = rootCount == 1
                ? QStringLiteral("Move “%1”").arg(QString::fromStdString(plan->roots.front().name))
                : QStringLiteral("Move %1 items").arg(rootCount);
            operation[QStringLiteral("entries")] = records;
            operation[QStringLiteral("topMoves")] = topMoves;
            operation[QStringLiteral("at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
            pushUndo(operation);
          }
          const QString targetName = !targetId.empty() ? nameOrHome(targetId)
                                                       : QFileInfo(cleanPath(plan->roots.front().destFolder)).fileName();
          if (syncTimer_ && !touchedSyncRoots.isEmpty()) {
            for (const QString& root : touchedSyncRoots) syncPendingRoots_.insert(cleanPath(root));
            syncTimer_->start(300);
          }
          refresh();
          if (SongListModel* songs = SongListModel::instance()) songs->reload();
          setStatus(copy ? (rootCount == 1 ? QStringLiteral("Copied “%1” to %2.").arg(QString::fromStdString(plan->roots.front().name), targetName)
                                           : QStringLiteral("Copied %1 items to %2.").arg(rootCount).arg(targetName))
                         : (rootCount == 1 ? QStringLiteral("Moved “%1” to %2.").arg(QString::fromStdString(plan->roots.front().name), targetName)
                                           : QStringLiteral("Moved %1 items to %2.").arg(rootCount).arg(targetName)));
          addActivity(copy ? QStringLiteral("copy") : QStringLiteral("move"),
                      copy ? QStringLiteral("Copied %1 to %2").arg(rootCount == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(rootCount), targetName)
                           : QStringLiteral("Moved %1 to %2").arg(rootCount == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(rootCount), targetName));
          QVariantMap map;
          map[QStringLiteral("count")] = rootCount;
          map[QStringLiteral("skipped")] = plan->skipped;
          map[QStringLiteral("target")] = targetName;
          finishFileOperation(token, copy ? QStringLiteral("copy") : QStringLiteral("move"), true, QString(), map);
        },
        Qt::QueuedConnection);
  });
  return {};
}

QString LibraryModel::moveItems(const QStringList& ids, const QString& parentId) {
  return moveCopyAsync(ids, parentId, QString(), false,
                       QStringLiteral("move-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
}

QString LibraryModel::copyItems(const QStringList& ids, const QString& parentId) {
  return moveCopyAsync(ids, parentId, QString(), true,
                       QStringLiteral("copy-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
}

// ------------------------------------------------------------------ Undo (async)

QString LibraryModel::undoFileOperationAsync(const QString& token) {
  if (!repo_) return notOpen();
  if (fileBusy_) return QStringLiteral("Another file operation is still running. Please wait for it to finish.");
  if (undoStack_.isEmpty()) return QStringLiteral("Nothing to undo.");
  const QJsonObject operation = undoStack_.last().toObject();
  const QString type = operation.value(QStringLiteral("type")).toString();
  const QString opLabel = operation.value(QStringLiteral("label")).toString();
  const QString label = opLabel.isEmpty() ? QStringLiteral("Undoing…") : QStringLiteral("Undo: %1").arg(opLabel);

  if (type == QLatin1String("move")) {
    struct TopUndo {
      QString from;
      QString to;
      QString rootId;
      QString oldName;
    };
    struct RecordUndo {
      std::string id;
      QString fromTarget;
      QString toTarget;
      QString oldName;
      QString newName;
      bool hasTarget = false;
      bool hasNames = false;
      bool parentChanged = false;
      std::optional<std::string> oldParent;
    };
    std::vector<TopUndo> tops;
    std::vector<RecordUndo> records;
    if (operation.contains(QStringLiteral("topMoves"))) {
      for (const QJsonValue& value : operation.value(QStringLiteral("topMoves")).toArray()) {
        const QJsonObject map = value.toObject();
        TopUndo top;
        top.from = map.value(QStringLiteral("from")).toString();
        top.to = map.value(QStringLiteral("to")).toString();
        top.rootId = map.value(QStringLiteral("rootId")).toString();
        top.oldName = map.value(QStringLiteral("oldName")).toString();
        tops.push_back(top);
      }
      for (const QJsonValue& value : operation.value(QStringLiteral("entries")).toArray()) {
        const QJsonObject map = value.toObject();
        RecordUndo rec;
        rec.id = map.value(QStringLiteral("id")).toString().toStdString();
        const bool parentOnly = map.contains(QStringLiteral("parentOnly"));
        if (map.contains(QStringLiteral("newParent"))) {
          rec.parentChanged = true;
          const QJsonValue oldParent = map.value(QStringLiteral("oldParent"));
          if (oldParent.isString()) rec.oldParent = oldParent.toString().toStdString();
        }
        if (!parentOnly) {
          rec.fromTarget = map.value(QStringLiteral("fromTarget")).toString();
          rec.toTarget = map.value(QStringLiteral("toTarget")).toString();
          rec.hasTarget = !rec.toTarget.isEmpty();
          if (map.contains(QStringLiteral("oldName"))) {
            rec.hasNames = true;
            rec.oldName = map.value(QStringLiteral("oldName")).toString();
            rec.newName = map.value(QStringLiteral("newName")).toString();
          }
        }
        bool merged = false;
        if (rec.parentChanged) {
          for (RecordUndo& existing : records) {
            if (existing.id == rec.id) {
              existing.parentChanged = true;
              existing.oldParent = rec.oldParent;
              merged = true;
              break;
            }
          }
        }
        if (!merged) records.push_back(rec);
      }
    } else {
      // Older undo entries stored the affected paths in entries[].from / to.
      for (const QJsonValue& value : operation.value(QStringLiteral("entries")).toArray()) {
        const QJsonObject map = value.toObject();
        RecordUndo rec;
        rec.id = map.value(QStringLiteral("id")).toString().toStdString();
        rec.fromTarget = map.value(QStringLiteral("from")).toString();
        rec.toTarget = map.value(QStringLiteral("to")).toString();
        rec.hasTarget = !rec.toTarget.isEmpty();
        if (map.contains(QStringLiteral("oldName"))) {
          rec.hasNames = true;
          rec.oldName = map.value(QStringLiteral("oldName")).toString();
          rec.newName = map.value(QStringLiteral("newName")).toString();
        }
        records.push_back(rec);
      }
      std::vector<bool> nested(records.size(), false);
      for (std::size_t i = 0; i < records.size(); ++i) {
        for (std::size_t j = 0; j < records.size(); ++j) {
          if (i == j) continue;
          const QString ti = records[i].toTarget;
          const QString tj = records[j].toTarget;
          if (samePathQ(ti, tj)) {
            if (j < i) nested[i] = true;
          } else if (underPathQ(ti, tj)) {
            nested[i] = true;
          }
          if (nested[i]) break;
        }
      }
      for (std::size_t i = 0; i < records.size(); ++i) {
        if (nested[i]) continue;
        TopUndo top;
        top.from = records[i].fromTarget;
        top.to = records[i].toTarget;
        top.rootId = QString::fromStdString(records[i].id);
        top.oldName = records[i].oldName;
        tops.push_back(top);
      }
      if (tops.empty() && !records.empty()) {
        for (const RecordUndo& rec : records) {
          TopUndo top;
          top.from = rec.fromTarget;
          top.to = rec.toTarget;
          top.rootId = QString::fromStdString(rec.id);
          top.oldName = rec.oldName;
          tops.push_back(top);
        }
      }
    }
    fileBusyToken_ = token;
    setFileBusy(true, label);
    emit fileOperationStarted(token, QStringLiteral("undo"), label);
    syncEpoch_++;
    auto doneFlags = std::make_shared<std::vector<bool>>(tops.size(), false);
    runTask(fileOpPool_, [this, token, tops, records, doneFlags, operation, opLabel, label] {
      int failed = 0;
      for (std::size_t i = 0; i < tops.size(); ++i) {
        const TopUndo& top = tops[i];
        if (!rancha::pathInfoUtf8(top.to.toStdString(), true).exists ||
            rancha::pathInfoUtf8(top.from.toStdString(), true).exists) {
          ++failed;
          continue;
        }
        std::string moveError;
        if (!rancha::files::movePath(rancha::pathFromUtf8(top.to.toStdString()),
                                     rancha::pathFromUtf8(top.from.toStdString()), &moveError)) {
          ++failed;
          continue;
        }
        (*doneFlags)[i] = true;
        const QString text = QStringLiteral("Restoring “%1”…").arg(top.from);
        const double fraction = static_cast<double>(i + 1) / std::max<std::size_t>(1, tops.size());
        QMetaObject::invokeMethod(
            this, [this, token, text, fraction] { emit fileOperationProgress(token, text, fraction); },
            Qt::QueuedConnection);
      }
      QMetaObject::invokeMethod(
          this,
          [this, token, tops, records, doneFlags, failed, operation, opLabel, label] {
            std::vector<rancha::FileRecordUpdate> updates;
            for (std::size_t i = 0; i < tops.size(); ++i) {
              if (!(*doneFlags)[i]) continue;
              const TopUndo& top = tops[i];
              for (const RecordUndo& rec : records) {
                bool matches = false;
                if (!rec.toTarget.isEmpty()) {
                  const QString toPath = cleanPath(QString::fromStdString(rancha::splitChapterTarget(rec.toTarget.toStdString()).path));
                  const QString oldPath = cleanPath(QString::fromStdString(rancha::splitChapterTarget(rec.fromTarget.toStdString()).path));
                  matches = samePathQ(toPath, top.to) || underPathQ(toPath, top.to);
                  // For a chapter target stored with a path prefix, only the path changes.
                  (void)oldPath;
                } else if (!top.rootId.isEmpty() && rec.id == top.rootId.toStdString()) {
                  matches = true;
                }
                if (!matches) continue;
                rancha::FileRecordUpdate update;
                update.id = rec.id;
                if (rec.hasTarget) update.target = rec.fromTarget.toStdString();
                if (rec.hasNames && !rec.oldName.isEmpty()) update.name = rec.oldName.toStdString();
                if (rec.parentChanged) update.parentId = rec.oldParent;
                update.fileState = "available";
                update.missingSince = 0;
                updates.push_back(update);
              }
            }
            try {
              if (!updates.empty()) repo_->updateFileRecords(updates);
            } catch (const std::exception& error) {
              // Put the moved-back files where they were so the library stays consistent.
              runTask(fileOpPool_, [this, token, tops, doneFlags, error, opLabel] {
                for (std::size_t i = 0; i < tops.size(); ++i) {
                  if (!(*doneFlags)[i]) continue;
                  std::string ignored;
                  rancha::files::movePath(rancha::pathFromUtf8(tops[i].from.toStdString()),
                                          rancha::pathFromUtf8(tops[i].to.toStdString()), &ignored);
                }
                QMetaObject::invokeMethod(
                    this, [this, token, error] {
                      finishFileOperation(token, QStringLiteral("undo"), false, QString::fromUtf8(error.what()));
                    }, Qt::QueuedConnection);
              });
              return;
            }
            for (std::size_t i = 0; i < tops.size(); ++i) {
              if (!(*doneFlags)[i]) continue;
              rewriteManifestsForPath(cleanPath(tops[i].to), cleanPath(tops[i].from), tops[i].oldName);
            }
            undoStack_.removeLast();
            saveUndoStack();
            emit fileUndoChanged();
            refresh();
            if (SongListModel* songs = SongListModel::instance()) songs->reload();
            setStatus(failed == 0 ? QStringLiteral("Undid the last file operation.")
                                  : QStringLiteral("Undid what was possible (%1 could not be moved back).").arg(failed));
            addActivity(QStringLiteral("undo"), QStringLiteral("Undid “%1”").arg(opLabel));
            QVariantMap map;
            map[QStringLiteral("failed")] = failed;
            finishFileOperation(token, QStringLiteral("undo"), failed == 0,
                                failed == 0 ? QString() : QStringLiteral("%1 file(s) could not be moved back.").arg(failed), map);
          },
          Qt::QueuedConnection);
    });
    return {};
  }

  if (type == QLatin1String("copy")) {
    const QJsonArray idsArray = operation.value(QStringLiteral("createdIds")).toArray();
    const QJsonArray pathsArray = operation.value(QStringLiteral("newPaths")).toArray();
    std::vector<std::string> createdIds;
    QStringList paths;
    for (const QJsonValue& value : idsArray) createdIds.push_back(value.toString().toStdString());
    for (const QJsonValue& value : pathsArray) paths << value.toString();
    fileBusyToken_ = token;
    setFileBusy(true, label);
    emit fileOperationStarted(token, QStringLiteral("undo"), label);
    syncEpoch_++;
    auto failedPaths = std::make_shared<int>(0);
    runTask(fileOpPool_, [this, token, paths, failedPaths, createdIds, opLabel, label] {
      int failed = 0;
      for (int i = 0; i < paths.size(); ++i) {
        const QString& path = paths[i];
        std::error_code ec;
        std::filesystem::remove_all(rancha::pathFromUtf8(path.toStdString()), ec);
        if (ec) ++failed;
        const double fraction = static_cast<double>(i + 1) / std::max(1, static_cast<int>(paths.size()));
        QMetaObject::invokeMethod(
            this, [this, token, path, fraction] {
              emit fileOperationProgress(token, QStringLiteral("Removing copied “%1”…").arg(QFileInfo(path).fileName()), fraction);
            }, Qt::QueuedConnection);
      }
      QMetaObject::invokeMethod(
          this,
          [this, token, failed, createdIds, opLabel, label] {
            if (!createdIds.empty()) {
              try {
                const auto deleted = repo_->deleteMany(createdIds);
                if (covers_)
                  for (const auto& file : deleted.covers) covers_->remove(file);
              } catch (const std::exception&) {
              }
            }
            for (const std::string& id : createdIds) markManifestItemDeleted(id);
            undoStack_.removeLast();
            saveUndoStack();
            emit fileUndoChanged();
            refresh();
            if (SongListModel* songs = SongListModel::instance()) songs->reload();
            setStatus(failed == 0 ? QStringLiteral("Undid the copy.")
                                  : QStringLiteral("Undid the copy (%1 file(s) could not be removed).").arg(failed));
            addActivity(QStringLiteral("undo"), QStringLiteral("Undid “%1”").arg(opLabel));
            QVariantMap map;
            map[QStringLiteral("failed")] = failed;
            finishFileOperation(token, QStringLiteral("undo"), failed == 0,
                                failed == 0 ? QString() : QStringLiteral("%1 copied file(s) could not be removed.").arg(failed), map);
          },
          Qt::QueuedConnection);
    });
    return {};
  }

  if (type == QLatin1String("trash")) {
    const QJsonArray idArray = operation.value(QStringLiteral("entryIds")).toArray();
    std::vector<std::string> entryIds;
    for (const QJsonValue& value : idArray) entryIds.push_back(value.toString().toStdString());
    if (entryIds.empty()) {
      undoStack_.removeLast();
      saveUndoStack();
      emit fileUndoChanged();
      return QStringLiteral("Nothing to restore.");
    }
    trash_->load();
    std::vector<rancha::files::TrashEntry> entries;
    for (const std::string& id : entryIds) {
      bool found = false;
      for (const auto& candidate : trash_->entries())
        if (candidate.id == id) {
          entries.push_back(candidate);
          found = true;
          break;
        }
      if (!found) {
        rancha::files::TrashEntry placeholder;
        placeholder.id = id;
        entries.push_back(placeholder);
      }
    }
    fileBusyToken_ = token;
    setFileBusy(true, label);
    emit fileOperationStarted(token, QStringLiteral("undo"), label);
    syncEpoch_++;
    auto restored = std::make_shared<std::vector<std::pair<bool, std::string>>>(entryIds.size(), std::make_pair(false, std::string()));
    runTask(fileOpPool_, [this, token, entryIds, restored, entries, operation, opLabel] {
      rancha::files::TrashStore store(rancha::files::managedRoot());
      store.load();
      for (std::size_t i = 0; i < entryIds.size(); ++i) {
        std::string moveError;
        auto path = store.restore(entryIds[i], std::nullopt, &moveError);
        if (path) {
          (*restored)[i] = {true, rancha::utf8Of(*path)};
        } else {
          (*restored)[i] = {false, moveError};
        }
        const double fraction = static_cast<double>(i + 1) / std::max<std::size_t>(1, entryIds.size());
        QMetaObject::invokeMethod(
            this, [this, token, fraction] {
              emit fileOperationProgress(token, QStringLiteral("Restoring items from Trash…"), fraction);
            }, Qt::QueuedConnection);
      }
      QMetaObject::invokeMethod(
          this,
          [this, token, entries, restored, operation, opLabel] {
            QStringList problems;
            for (std::size_t i = 0; i < entries.size(); ++i) {
              const rancha::files::TrashEntry& entry = entries[i];
              if (entry.id.empty()) continue;
              if (!(*restored)[i].first) {
                if (!(*restored)[i].second.empty())
                  problems << QStringLiteral("Could not restore the file: %1").arg(QString::fromStdString((*restored)[i].second));
                continue;
              }
              const QString restoredPathQ = cleanPath(QString::fromStdString((*restored)[i].second));
              QString snapshot = QString::fromStdString(entry.snapshot);
              if (!entry.storedPath.empty() && !restoredPathQ.isEmpty() && !snapshot.isEmpty()) {
                const QString oldPathQ = cleanPath(QString::fromStdString(entry.originalPath));
                auto rewriteTarget = [&](QJsonObject& map) {
                  const QString target = map.value(QStringLiteral("target")).toString();
                  if (target.isEmpty()) return;
                  const QString next = QString::fromStdString(
                      rewriteTargetPath(target.toStdString(), oldPathQ, restoredPathQ));
                  if (next != target) map[QStringLiteral("target")] = next;
                };
                QJsonDocument doc = QJsonDocument::fromJson(snapshot.toUtf8());
                if (doc.isObject()) {
                  QJsonObject root = doc.object();
                  QJsonObject item = root.value(QStringLiteral("item")).toObject();
                  rewriteTarget(item);
                  root[QStringLiteral("item")] = item;
                  QJsonArray descendants = root.value(QStringLiteral("descendants")).toArray();
                  for (int j = 0; j < descendants.size(); ++j) {
                    QJsonObject holder = descendants.at(j).toObject();
                    QJsonObject child = holder.value(QStringLiteral("item")).toObject();
                    rewriteTarget(child);
                    holder[QStringLiteral("item")] = child;
                    descendants[j] = holder;
                  }
                  root[QStringLiteral("descendants")] = descendants;
                  snapshot = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
                }
              }
              QString error;
              const QString restoredId = snapshot.trimmed().isEmpty() ? QString() : restoreSnapshot(snapshot, &error);
              if (!restoredId.isEmpty() && !restoredPathQ.isEmpty())
                restoreManifestItem(restoredId.toStdString(), restoredPathQ);
              if (!error.isEmpty()) problems << error;
            }
            undoStack_.removeLast();
            saveUndoStack();
            emit fileUndoChanged();
            refreshTrashState();
            refresh();
            if (SongListModel* songs = SongListModel::instance()) songs->reload();
            const bool ok = problems.isEmpty();
            setStatus(ok ? QStringLiteral("Undid “%1”.").arg(opLabel)
                         : QStringLiteral("Undid “%1” with some problems.").arg(opLabel));
            addActivity(QStringLiteral("undo"), QStringLiteral("Undid “%1”").arg(opLabel));
            finishFileOperation(token, QStringLiteral("undo"), ok, problems.join(QLatin1Char(' ')));
          },
          Qt::QueuedConnection);
    });
    return {};
  }

  undoStack_.removeLast();
  saveUndoStack();
  emit fileUndoChanged();
  return QStringLiteral("Unknown operation.");
}
