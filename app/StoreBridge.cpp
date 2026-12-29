#include "StoreBridge.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <memory>
#include <string>

#include "SoundBridge.h"
#include "ThemeBridge.h"
#include "rancha/app_update.h"
#include "rancha/sound_packs.h"
#include "rancha/theme_packs.h"
#include "rancha/version.h"

namespace {

constexpr const char* kStoreBaseUrl = "https://raw.githubusercontent.com/MrJavadGG/rancha-store/main";
constexpr qint64 kCatalogLimit = 512 * 1024;

QString encodePath(const QString& path) {
  QStringList parts = path.split(QLatin1Char('/'));
  for (QString& part : parts) part = QString::fromLatin1(QUrl::toPercentEncoding(part));
  return parts.join(QLatin1Char('/'));
}

bool validStorePath(const QString& path) {
  if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.endsWith(QLatin1Char('/'))) return false;
  const QStringList parts = path.split(QLatin1Char('/'));
  for (const QString& part : parts) {
    if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..")) return false;
    for (const QChar c : part) {
      if (c == QLatin1Char('\\') || c == QLatin1Char(':') || c.unicode() < 0x20) return false;
    }
  }
  return true;
}

QString clipped(const QString& text, int max) {
  const QString trimmed = text.trimmed();
  return trimmed.size() > max ? trimmed.left(max) : trimmed;
}

}  // namespace

StoreBridge::StoreBridge(QObject* parent) : QObject(parent), network_(new QNetworkAccessManager(this)) {
  loadFallback();
}

QString StoreBridge::themesFolder() const {
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/rancha/themes");
}

QString StoreBridge::soundsFolder() const {
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/rancha/sounds");
}

QString StoreBridge::localStoreDir() const {
  return qEnvironmentVariable("RANCHA_STORE_DIR").trimmed();
}

QString StoreBridge::storeBaseUrl() const {
  QString url = qEnvironmentVariable("RANCHA_STORE_URL").trimmed();
  if (url.isEmpty()) url = QString::fromLatin1(kStoreBaseUrl);
  while (url.endsWith(QLatin1Char('/'))) url.chop(1);
  return url;
}

QString StoreBridge::resolveSource(const QString& relative) const {
  if (relative.isEmpty() || !validStorePath(relative)) return {};
  const QString local = localStoreDir();
  if (!local.isEmpty()) return QUrl::fromLocalFile(QDir(local).filePath(relative)).toString();
  return storeBaseUrl() + QLatin1Char('/') + encodePath(relative);
}

bool StoreBridge::isThemeInstalled(const ThemeItem& item) const {
  if (item.builtIn) return true;
  return !item.id.isEmpty() && QFileInfo(themesFolder() + QLatin1Char('/') + item.id + QStringLiteral("/pack.json")).isFile();
}

bool StoreBridge::isThemeCompatible(const ThemeItem& item) const {
  if (item.builtIn || item.minRancha.isEmpty()) return true;
  return rancha::compareVersions(item.minRancha.toStdString(), rancha::kVersion) <= 0;
}

bool StoreBridge::isSoundInstalled(const SoundItem& item) const {
  if (item.builtIn) return true;
  return !item.id.isEmpty() && QFileInfo(soundsFolder() + QLatin1Char('/') + item.id + QStringLiteral("/pack.json")).isFile();
}

QString StoreBridge::themePreviewSource(const ThemeItem& item, const QString& image) const {
  if (image.isEmpty()) return {};
  if (item.builtIn) return QStringLiteral("qrc:/themes/") + item.id + QLatin1Char('/') + image;
  if (isThemeInstalled(item)) {
    const QString path = themesFolder() + QLatin1Char('/') + item.id + QLatin1Char('/') + image;
    return QFileInfo::exists(path) ? QUrl::fromLocalFile(path).toString() : QString();
  }
  return resolveSource(item.path + QLatin1Char('/') + image);
}

bool StoreBridge::soundPreviewAvailable(const SoundItem& item) const {
  if (item.preview.isEmpty() || !rancha::validSoundFileName(item.preview.toStdString())) return false;
  if (item.builtIn) return true;
  if (isSoundInstalled(item)) return QFileInfo(soundsFolder() + QLatin1Char('/') + item.id + QLatin1Char('/') + item.preview).isFile();
  return !item.path.isEmpty();
}

StoreBridge::ThemeItem* StoreBridge::findTheme(const QString& id) {
  for (ThemeItem& item : themeItems_)
    if (item.id == id) return &item;
  return nullptr;
}

StoreBridge::SoundItem* StoreBridge::findSound(const QString& id) {
  for (SoundItem& item : soundItems_)
    if (item.id == id) return &item;
  return nullptr;
}

const StoreBridge::ThemeItem* StoreBridge::findTheme(const QString& id) const {
  for (const ThemeItem& item : themeItems_)
    if (item.id == id) return &item;
  return nullptr;
}

const StoreBridge::SoundItem* StoreBridge::findSound(const QString& id) const {
  for (const SoundItem& item : soundItems_)
    if (item.id == id) return &item;
  return nullptr;
}

QVariantList StoreBridge::themes() const {
  QVariantList list;
  for (const ThemeItem& item : themeItems_) {
    QVariantList variants;
    for (const PreviewItem& p : item.previews) {
      variants.append(QVariantMap{{"id", p.variant},
                                  {"name", p.label},
                                  {"preview", themePreviewSource(item, p.image)}});
    }
    list.append(QVariantMap{{"id", item.id},          {"name", item.name},
                            {"author", item.author},  {"description", item.description},
                            {"builtIn", item.builtIn},{"installed", isThemeInstalled(item)},
                            {"minRancha", item.minRancha}, {"compatible", isThemeCompatible(item)},
                            {"error", item.error},    {"variants", variants}});
  }
  return list;
}

QVariantList StoreBridge::sounds() const {
  QVariantList list;
  for (const SoundItem& item : soundItems_) {
    list.append(QVariantMap{{"id", item.id},          {"name", item.name},
                            {"author", item.author},  {"description", item.description},
                            {"builtIn", item.builtIn},{"installed", isSoundInstalled(item)},
                            {"error", item.error},    {"count", item.count},
                            {"previewAvailable", soundPreviewAvailable(item)}});
  }
  return list;
}

void StoreBridge::loadFallback() {
  themeItems_.clear();
  soundItems_.clear();

  ThemeItem rancha;
  rancha.id = QStringLiteral("rancha");
  rancha.name = QStringLiteral("Rancha");
  rancha.author = QStringLiteral("Rancha");
  rancha.description = QStringLiteral("Airy Light and Deep Dark: the frosted-glass look Rancha ships with.");
  rancha.builtIn = true;
  rancha.previews = {{QStringLiteral("dark"), QStringLiteral("Dark"), QStringLiteral("preview-dark.png")},
                     {QStringLiteral("light"), QStringLiteral("Light"), QStringLiteral("preview-light.png")}};
  themeItems_.append(rancha);

  const QDir themesDir(themesFolder());
  for (const QFileInfo& folder : themesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    const QString id = folder.fileName();
    if (id == QLatin1String("rancha") || !rancha::validThemePackId(id.toStdString())) continue;
    QFile json(folder.absoluteFilePath() + QStringLiteral("/pack.json"));
    if (!json.exists() || json.size() > qint64(rancha::kThemePackJsonLimit) || !json.open(QIODevice::ReadOnly)) continue;
    std::string why;
    const auto pack = rancha::parseThemePack(id.toStdString(), json.readAll().toStdString(), &why);
    if (!pack) continue;
    ThemeItem item;
    item.id = id;
    item.name = QString::fromStdString(pack->name);
    item.author = QString::fromStdString(pack->author);
    item.description = QString::fromStdString(pack->description);
    item.minRancha = QString::fromStdString(pack->minRancha);
    item.path = QStringLiteral("themes/") + id;
    for (const auto& v : pack->variants)
      item.previews.append({QString::fromStdString(v.id), QString::fromStdString(v.name), QString::fromStdString(v.preview)});
    themeItems_.append(item);
  }

  SoundItem marimba;
  marimba.id = QStringLiteral("marimba");
  marimba.name = QStringLiteral("Soft Marimba");
  marimba.author = QStringLiteral("Rancha");
  marimba.description = QStringLiteral("Soft wooden notes on one scale: short, quiet, and never out of tune with each other.");
  marimba.preview = QStringLiteral("preview.wav");
  marimba.builtIn = true;
  marimba.count = int(rancha::soundIds().size());
  soundItems_.append(marimba);

  const QDir soundsDir(soundsFolder());
  for (const QFileInfo& folder : soundsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    const QString id = folder.fileName();
    if (id == QLatin1String("marimba") || !rancha::validSoundPackId(id.toStdString())) continue;
    QFile json(folder.absoluteFilePath() + QStringLiteral("/pack.json"));
    if (!json.exists() || json.size() > 64 * 1024 || !json.open(QIODevice::ReadOnly)) continue;
    std::string why;
    const auto pack = rancha::parseSoundPack(id.toStdString(), json.readAll().toStdString(), &why);
    if (!pack) continue;
    SoundItem item;
    item.id = id;
    item.name = QString::fromStdString(pack->name);
    item.author = QString::fromStdString(pack->author);
    item.description = QString::fromStdString(pack->description);
    item.path = QStringLiteral("sounds/") + id;
    item.preview = QString::fromStdString(pack->preview);
    if (item.preview.isEmpty() && QFileInfo(folder.absoluteFilePath() + QStringLiteral("/preview.wav")).isFile())
      item.preview = QStringLiteral("preview.wav");
    item.count = int(pack->files.size());
    soundItems_.append(item);
  }
}

bool StoreBridge::parseCatalog(const QByteArray& data, QVector<ThemeItem>& themes, QVector<SoundItem>& sounds,
                               QString* error) const {
  QJsonParseError parseError;
  const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
  if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
    if (error) *error = tr("The store catalog is not valid JSON.");
    return false;
  }
  const QJsonObject root = doc.object();
  const QJsonValue format = root.value(QStringLiteral("format"));
  if (!format.isUndefined() && (!format.isDouble() || format.toInt() != 1)) {
    if (error) *error = tr("The store catalog is for a newer Rancha.");
    return false;
  }
  const QJsonValue themeValue = root.value(QStringLiteral("themes"));
  const QJsonValue soundValue = root.value(QStringLiteral("sounds"));
  if (!themeValue.isArray() && !soundValue.isArray()) {
    if (error) *error = tr("The store catalog has no pack lists.");
    return false;
  }

  for (const QJsonValue& value : themeValue.toArray()) {
    if (!value.isObject()) continue;
    const QJsonObject o = value.toObject();
    const QString id = o.value(QStringLiteral("id")).toString();
    const QString name = clipped(o.value(QStringLiteral("name")).toString(), 100);
    const QString path = o.value(QStringLiteral("path")).toString();
    if (!rancha::validThemePackId(id.toStdString()) || name.isEmpty() || !validStorePath(path)) continue;
    ThemeItem item;
    item.id = id;
    item.name = name;
    item.author = clipped(o.value(QStringLiteral("author")).toString(), 100);
    item.description = clipped(o.value(QStringLiteral("description")).toString(), 400);
    item.path = path;
    item.builtIn = id == QLatin1String("rancha");
    if (!item.builtIn) {
      const QString minRancha = o.value(QStringLiteral("minRancha")).toString().trimmed();
      if (!minRancha.isEmpty()) {
        if (!rancha::isValidVersion(minRancha.toStdString())) continue;
        item.minRancha = QString::fromStdString(rancha::normalizedVersion(minRancha.toStdString()));
      }
    }
    for (const QJsonValue& pv : o.value(QStringLiteral("previews")).toArray()) {
      if (!pv.isObject()) continue;
      const QJsonObject po = pv.toObject();
      const QString variant = po.value(QStringLiteral("variant")).toString();
      if (!rancha::validThemeVariantId(variant.toStdString())) continue;
      bool duplicate = false;
      for (const PreviewItem& existing : item.previews)
        if (existing.variant == variant) duplicate = true;
      if (duplicate) continue;
      const QString image = po.value(QStringLiteral("image")).toString();
      if (!image.isEmpty() && !rancha::validThemePreviewFileName(image.toStdString())) continue;
      QString label = clipped(po.value(QStringLiteral("label")).toString(), 60);
      if (label.isEmpty()) label = variant;
      item.previews.append(PreviewItem{variant, label, image});
    }
    if (item.previews.isEmpty()) continue;
    themes.append(item);
  }

  for (const QJsonValue& value : soundValue.toArray()) {
    if (!value.isObject()) continue;
    const QJsonObject o = value.toObject();
    const QString id = o.value(QStringLiteral("id")).toString();
    const QString name = clipped(o.value(QStringLiteral("name")).toString(), 100);
    const QString path = o.value(QStringLiteral("path")).toString();
    if (!rancha::validSoundPackId(id.toStdString()) || name.isEmpty() || !validStorePath(path)) continue;
    SoundItem item;
    item.id = id;
    item.name = name;
    item.author = clipped(o.value(QStringLiteral("author")).toString(), 100);
    item.description = clipped(o.value(QStringLiteral("description")).toString(), 400);
    item.path = path;
    item.builtIn = id == QLatin1String("marimba");
    const QString preview = o.value(QStringLiteral("preview")).toString();
    if (!preview.isEmpty() && rancha::validSoundFileName(preview.toStdString())) item.preview = preview;
    item.count = qMax(0, o.value(QStringLiteral("count")).toInt(0));
    sounds.append(item);
  }
  if (error) error->clear();
  return true;
}

void StoreBridge::fetchBytes(const QString& relative, qint64 maxBytes, FetchCallback callback) {
  if (!validStorePath(relative)) {
    callback(false, QByteArray(), tr("The store path is not valid."));
    return;
  }
  const QString local = localStoreDir();
  if (!local.isEmpty()) {
    const QString path = QDir(local).filePath(relative);
    QTimer::singleShot(0, this, [path, maxBytes, callback] {
      QFile file(path);
      if (!file.exists()) {
        callback(false, QByteArray(), tr("That file was not found in the local store folder."));
        return;
      }
      if (file.size() > maxBytes) {
        callback(false, QByteArray(), tr("That file is larger than Rancha allows."));
        return;
      }
      if (!file.open(QIODevice::ReadOnly)) {
        callback(false, QByteArray(), tr("That file could not be read."));
        return;
      }
      callback(true, file.readAll(), QString());
    });
    return;
  }

  QNetworkRequest request{QUrl(storeBaseUrl() + QLatin1Char('/') + encodePath(relative))};
  request.setRawHeader("User-Agent", QByteArray("Rancha/") + rancha::kVersion);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  request.setTransferTimeout(20000);
  QNetworkReply* reply = network_->get(request);
  auto tooBig = std::make_shared<bool>(false);
  connect(reply, &QNetworkReply::downloadProgress, this, [reply, maxBytes, tooBig](qint64 received, qint64 total) {
    if (received > maxBytes || total > maxBytes) {
      *tooBig = true;
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, maxBytes, tooBig, callback] {
    reply->deleteLater();
    if (*tooBig) {
      callback(false, QByteArray(), tr("That file is larger than Rancha allows."));
      return;
    }
    if (reply->error() != QNetworkReply::NoError) {
      callback(false, QByteArray(), reply->errorString());
      return;
    }
    const QByteArray data = reply->read(maxBytes + 1);
    if (data.size() > maxBytes) {
      callback(false, QByteArray(), tr("That file is larger than Rancha allows."));
      return;
    }
    callback(true, data, QString());
  });
}

void StoreBridge::refresh() {
  if (status_ == QLatin1String("loading") || !busyId_.isEmpty()) return;
  status_ = QStringLiteral("loading");
  message_.clear();
  emit changed();
  fetchBytes(QStringLiteral("catalog.json"), kCatalogLimit, [this](bool ok, const QByteArray& data, const QString& why) {
    if (!ok) {
      if (themeItems_.isEmpty() && soundItems_.isEmpty()) loadFallback();
      status_ = QStringLiteral("offline");
      message_ = tr("Could not reach the Rancha Store. Showing the packs already on this PC. (%1)").arg(why);
      emit changed();
      return;
    }
    QVector<ThemeItem> themes;
    QVector<SoundItem> sounds;
    QString error;
    if (!parseCatalog(data, themes, sounds, &error)) {
      if (themeItems_.isEmpty() && soundItems_.isEmpty()) loadFallback();
      status_ = QStringLiteral("offline");
      message_ = tr("The store catalog could not be read: %1").arg(error);
      emit changed();
      return;
    }
    // The built-in packs can always be shown, even if a catalog forgot to list them.
    if (std::none_of(themes.begin(), themes.end(), [](const ThemeItem& t) { return t.id == QLatin1String("rancha"); })) {
      ThemeItem rancha;
      rancha.id = QStringLiteral("rancha");
      rancha.name = QStringLiteral("Rancha");
      rancha.author = QStringLiteral("Rancha");
      rancha.description = QStringLiteral("Airy Light and Deep Dark: the frosted-glass look Rancha ships with.");
      rancha.builtIn = true;
      rancha.previews = {{QStringLiteral("dark"), QStringLiteral("Dark"), QStringLiteral("preview-dark.png")},
                         {QStringLiteral("light"), QStringLiteral("Light"), QStringLiteral("preview-light.png")}};
      themes.prepend(rancha);
    }
    if (std::none_of(sounds.begin(), sounds.end(), [](const SoundItem& s) { return s.id == QLatin1String("marimba"); })) {
      SoundItem marimba;
      marimba.id = QStringLiteral("marimba");
      marimba.name = QStringLiteral("Soft Marimba");
      marimba.author = QStringLiteral("Rancha");
      marimba.description = QStringLiteral("Soft wooden notes on one scale: short, quiet, and never out of tune with each other.");
      marimba.preview = QStringLiteral("preview.wav");
      marimba.builtIn = true;
      marimba.count = int(rancha::soundIds().size());
      sounds.prepend(marimba);
    }
    themeItems_ = themes;
    soundItems_ = sounds;
    status_ = QStringLiteral("ready");
    message_.clear();
    emit changed();
  });
}

void StoreBridge::installTheme(const QString& id) {
  ThemeItem* item = findTheme(id);
  if (!item || item->builtIn || isThemeInstalled(*item) || !busyId_.isEmpty()) return;
  if (!isThemeCompatible(*item)) {
    item->error = tr("This theme needs Rancha %1 or newer. Update Rancha to the latest version to use it.")
                      .arg(item->minRancha);
    emit changed();
    return;
  }
  if (item->path.isEmpty()) return;
  const QString path = item->path;
  item->error.clear();
  busyKind_ = QStringLiteral("theme");
  busyId_ = id;
  emit changed();
  fetchBytes(path + QStringLiteral("/pack.json"), qint64(rancha::kThemePackJsonLimit),
             [this, id, path](bool ok, const QByteArray& data, const QString& why) {
    if (busyKind_ != QLatin1String("theme") || busyId_ != id) return;
    if (!ok) {
      failInstall(tr("Could not download the theme pack: %1").arg(why));
      return;
    }
    std::string error;
    const auto pack = rancha::parseThemePack(id.toStdString(), std::string(data.constData(), data.size()), &error);
    if (!pack) {
      failInstall(tr("The theme pack file is not valid: %1").arg(QString::fromStdString(error)));
      return;
    }
    if (!rancha::themePackCompatible(*pack, rancha::kVersion)) {
      failInstall(tr("This theme needs Rancha %1 or newer. Update Rancha to the latest version to use it.")
                      .arg(QString::fromStdString(pack->minRancha)));
      return;
    }
    QString stagingError;
    if (!beginStaging(id, data, &stagingError)) {
      failInstall(stagingError);
      return;
    }
    installFiles_.clear();
    installAssets_.clear();
    for (const auto& variant : pack->variants) {
      if (!variant.preview.empty()) {
        const QString file = QString::fromStdString(variant.preview);
        if (!installFiles_.contains(file)) installFiles_.append(file);
      }
    }
    for (const auto& asset : pack->assets) {
      InstallAsset item;
      item.path = QString::fromStdString(asset.path);
      item.size = qint64(asset.size);
      item.sha256 = QString::fromStdString(asset.sha256);
      installAssets_.append(item);
    }
    installIndex_ = 0;
    const ThemeItem* current = findTheme(id);
    installPath_ = current ? current->path : path;
    downloadNext();
  });
}

void StoreBridge::installSound(const QString& id) {
  SoundItem* item = findSound(id);
  if (!item || item->builtIn || isSoundInstalled(*item) || !busyId_.isEmpty()) return;
  if (item->path.isEmpty()) return;
  const QString path = item->path;
  item->error.clear();
  busyKind_ = QStringLiteral("sound");
  busyId_ = id;
  emit changed();
  fetchBytes(path + QStringLiteral("/pack.json"), 64 * 1024, [this, id, path](bool ok, const QByteArray& data, const QString& why) {
    if (busyKind_ != QLatin1String("sound") || busyId_ != id) return;
    if (!ok) {
      failInstall(tr("Could not download the sound pack: %1").arg(why));
      return;
    }
    std::string error;
    const auto pack = rancha::parseSoundPack(id.toStdString(), std::string(data.constData(), data.size()), &error);
    if (!pack) {
      failInstall(tr("The sound pack file is not valid: %1").arg(QString::fromStdString(error)));
      return;
    }
    QString stagingError;
    if (!beginStaging(id, data, &stagingError)) {
      failInstall(stagingError);
      return;
    }
    installFiles_.clear();
    installAssets_.clear();
    for (const auto& entry : pack->files) {
      QString file;
      for (char c : entry.second) file.append(QChar(static_cast<unsigned char>(c)));
      if (!installFiles_.contains(file)) installFiles_.append(file);
    }
    if (!pack->preview.empty()) {
      const QString preview = QString::fromStdString(pack->preview);
      if (!installFiles_.contains(preview)) installFiles_.append(preview);
    }
    installIndex_ = 0;
    const SoundItem* current = findSound(id);
    installPath_ = current ? current->path : path;
    downloadNext();
  });
}

bool StoreBridge::beginStaging(const QString& id, const QByteArray& manifest, QString* error) {
  const QString parent = busyKind_ == QLatin1String("theme") ? themesFolder() : soundsFolder();
  if (!QDir().mkpath(parent)) {
    if (error) *error = tr("Could not create the folder for packs.");
    return false;
  }
  installStaging_ = parent + QLatin1Char('/') + QLatin1Char('.') + id + QStringLiteral(".download");
  QDir(installStaging_).removeRecursively();
  if (!QDir().mkpath(installStaging_)) {
    if (error) *error = tr("Could not create the download folder for this pack.");
    return false;
  }
  QSaveFile file(installStaging_ + QStringLiteral("/pack.json"));
  if (!file.open(QIODevice::WriteOnly) || file.write(manifest) != manifest.size() || !file.commit()) {
    if (error) *error = tr("Could not save the pack description.");
    return false;
  }
  return true;
}

void StoreBridge::downloadNext() {
  if (busyKind_.isEmpty()) return;
  if (installIndex_ >= installFiles_.size() + installAssets_.size()) {
    finishInstall();
    return;
  }
  if (installIndex_ >= installFiles_.size()) {
    downloadAsset(installIndex_ - int(installFiles_.size()));
    return;
  }
  const QString file = installFiles_.at(installIndex_);
  const QString packPath = installPath_;
  const QString id = busyId_;
  const QString kind = busyKind_;
  const QString relative = packPath + QLatin1Char('/') + file;
  const qint64 limit = kind == QLatin1String("theme") ? qint64(rancha::kThemePreviewLimit) : qint64(rancha::kSoundFileLimit);
  fetchBytes(relative, limit, [this, id, kind, file](bool ok, const QByteArray& data, const QString& why) {
    if (busyKind_ != kind || busyId_ != id) return;
    if (!ok) {
      failInstall(kind == QLatin1String("theme") ? tr("Could not download the theme preview: %1").arg(why)
                                                  : tr("Could not download a sound file: %1").arg(why));
      return;
    }
    const QString target = installStaging_ + QLatin1Char('/') + file;
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
      failInstall(tr("Could not save the downloaded file."));
      return;
    }
    ++installIndex_;
    downloadNext();
  });
}

void StoreBridge::downloadAsset(int assetIndex) {
  if (assetIndex < 0 || assetIndex >= installAssets_.size()) {
    failInstall(tr("A file of the theme is not valid."));
    return;
  }
  const InstallAsset asset = installAssets_.at(assetIndex);
  // The parser already rejects ".." and absolute paths; this is a second check before anything is written.
  if (asset.path.contains(QStringLiteral("..")) || asset.path.startsWith(QLatin1Char('/'))) {
    failInstall(tr("A file of the theme has a path that is not allowed."));
    return;
  }
  const QString id = busyId_;
  const QString kind = busyKind_;
  const QString relative = installPath_ + QLatin1Char('/') + asset.path;
  fetchBytes(relative, asset.size, [this, id, kind, asset](bool ok, const QByteArray& data, const QString& why) {
    if (busyKind_ != kind || busyId_ != id) return;
    if (!ok) {
      failInstall(tr("Could not download a file of the theme: %1").arg(why));
      return;
    }
    if (qint64(data.size()) != asset.size) {
      failInstall(tr("A file of the theme does not have the size listed in its pack."));
      return;
    }
    const QByteArray digest = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
    if (QString::fromLatin1(digest) != asset.sha256) {
      failInstall(tr("A file of the theme failed its checksum, so it was not installed."));
      return;
    }
    const QString target = installStaging_ + QLatin1Char('/') + asset.path;
    if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
      failInstall(tr("Could not save the downloaded file."));
      return;
    }
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
      failInstall(tr("Could not save the downloaded file."));
      return;
    }
    ++installIndex_;
    downloadNext();
  });
}

void StoreBridge::finishInstall() {
  const QString id = busyId_;
  const QString kind = busyKind_;
  const QString parent = kind == QLatin1String("theme") ? themesFolder() : soundsFolder();
  const QString target = parent + QLatin1Char('/') + id;
  const QString backup = parent + QLatin1Char('/') + QLatin1Char('.') + id + QStringLiteral(".old");

  QDir(backup).removeRecursively();
  if (QFileInfo::exists(target)) {
    if (!QDir().rename(target, backup)) {
      failInstall(tr("Could not replace the existing pack folder."));
      return;
    }
  }
  if (!QDir().rename(installStaging_, target)) {
    if (QFileInfo::exists(backup)) QDir().rename(backup, target);
    failInstall(tr("Could not move the pack into place."));
    return;
  }
  QDir(backup).removeRecursively();
  installStaging_.clear();
  installFiles_.clear();
  installAssets_.clear();
  installPath_.clear();
  installIndex_ = 0;
  busyKind_.clear();
  busyId_.clear();
  if (kind == QLatin1String("theme")) {
    if (ThemeBridge* bridge = ThemeBridge::instance()) bridge->rescanPacks();
  } else {
    if (SoundBridge* bridge = SoundBridge::instance()) bridge->rescan();
  }
  emit installed(kind, id);
  emit changed();
}

void StoreBridge::failInstall(const QString& message) {
  const QString id = busyId_;
  const QString kind = busyKind_;
  if (ThemeItem* item = findTheme(id); item && kind == QLatin1String("theme")) item->error = message;
  if (SoundItem* item = findSound(id); item && kind == QLatin1String("sound")) item->error = message;
  if (!installStaging_.isEmpty()) QDir(installStaging_).removeRecursively();
  installStaging_.clear();
  installFiles_.clear();
  installAssets_.clear();
  installPath_.clear();
  installIndex_ = 0;
  busyKind_.clear();
  busyId_.clear();
  emit changed();
}

void StoreBridge::previewSound(const QString& id) {
  const SoundItem* item = findSound(id);
  if (!item || item->preview.isEmpty() || !soundPreviewAvailable(*item)) return;
  if (item->builtIn) {
    emit previewReady(QStringLiteral(":/sounds/") + item->id + QLatin1Char('/') + item->preview);
    return;
  }
  if (isSoundInstalled(*item)) {
    const QString path = soundsFolder() + QLatin1Char('/') + item->id + QLatin1Char('/') + item->preview;
    if (QFileInfo::exists(path)) {
      emit previewReady(path);
      return;
    }
  }
  if (item->path.isEmpty() || !previewing_.isEmpty()) return;
  const QString packPath = item->path;
  const QString preview = item->preview;
  const QString rel = packPath + QLatin1Char('/') + preview;
  previewing_ = id;
  emit changed();
  fetchBytes(rel, qint64(rancha::kSoundFileLimit), [this, id, preview](bool ok, const QByteArray& data, const QString& why) {
    if (previewing_ != id) return;
    previewing_.clear();
    if (!ok) {
      message_ = tr("Could not load the preview sample: %1").arg(why);
      emit changed();
      return;
    }
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                           QStringLiteral("/rancha/store-cache/previews");
    if (!QDir().mkpath(folder)) {
      emit changed();
      return;
    }
    const QString path = folder + QLatin1Char('/') + id + QLatin1Char('-') + preview;
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
      message_ = tr("Could not save the preview sample.");
      emit changed();
      return;
    }
    emit changed();
    emit previewReady(path);
  });
}
