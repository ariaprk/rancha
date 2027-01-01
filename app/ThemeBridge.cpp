#include "ThemeBridge.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QPalette>
#include <QStandardPaths>
#include <QStringList>
#include <QStyleHints>
#include <QUrl>

#include <algorithm>

#include "SettingsAccess.h"
#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/skin.h"
#include "rancha/version.h"

namespace {

constexpr qint64 kPackJsonLimit = 64 * 1024;

QString sourceFor(const QString& folder, bool builtIn, const QString& id, const QString& preview) {
  if (preview.isEmpty()) return {};
  const QString path = folder + QLatin1Char('/') + preview;
  if (!QFileInfo::exists(path)) return {};
  if (builtIn) return QStringLiteral("qrc:/themes/") + id + QLatin1Char('/') + preview;
  return QUrl::fromLocalFile(path).toString();
}

}  // namespace

ThemeBridge::ThemeBridge(QObject* parent) : QObject(parent) {
  s_instance = this;
  scanPacks();
  load();
  startupPack_ = activePack_;
  restartPending_ = false;
  // System default mode: follow the desktop's light/dark setting while the app is open.
  if (auto* hints = QGuiApplication::styleHints()) {
    connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
      if (followSystem_) {
        const QString beforeVariant = activeVariant_;
        const bool beforeDark = palette_.isDark;
        applyActive();
        if (activeVariant_ != beforeVariant || palette_.isDark != beforeDark) {
          nlohmann::json patch{{"theme", std::string(rancha::toString(settings_.mode))}};
          if (!activeVariant_.isEmpty()) patch["themeVariant"] = activeVariant_.toStdString();
          savePatch(patch);
        }
      }
      emit changed();
    });
  }
}

bool ThemeBridge::systemDark() const {
  if (auto* hints = QGuiApplication::styleHints()) {
    const Qt::ColorScheme scheme = hints->colorScheme();
    if (scheme == Qt::ColorScheme::Dark) return true;
    if (scheme == Qt::ColorScheme::Light) return false;
  }
  if (QGuiApplication::instance()) {
    const QColor window = QGuiApplication::palette().color(QPalette::Window);
    if (window.isValid()) return window.lightness() < 128;
  }
  return settings_.mode == rancha::ThemeMode::Dark;
}

QString ThemeBridge::themesFolder() const {
  return QString::fromStdString(rancha::utf8Of(rancha::dataPaths().themes()));
}

// Re-reads the look from settings.json (after "Reset appearance to defaults", which resets the store directly).
void ThemeBridge::reload() {
  scanPacks();
  load();
  emit packsChanged();
  emit changed();
}

void ThemeBridge::rescanPacks() {
  scanPacks();
  load();
  emit packsChanged();
  emit changed();
}

void ThemeBridge::scanPacks() {
  for (const int fontId : packFontIds_) QFontDatabase::removeApplicationFont(fontId);
  packFontIds_.clear();
  loaded_.clear();
  packs_.clear();
  addPack(QStringLiteral(":/themes/rancha"), QStringLiteral("rancha"), true);
#ifdef RANCHA_DEV_THEMES_ENABLED
  // Dev builds only (CMake RANCHA_DEV_THEME_LOADING=ON): RANCHA_DEV_THEMES=<folder> loads the packs in that folder,
  // for example rancha-store/themes from a working tree, before the installed ones. Their minRancha is not checked,
  // so a theme can be tested before its release is published. Packs from there are marked "(dev)".
  const QString devFolder = QString::fromLocal8Bit(qgetenv("RANCHA_DEV_THEMES"));
  if (!devFolder.isEmpty()) scanFolder(devFolder, true);
#endif
  scanFolder(themesFolder(), false);
  // Rancha's pack first, then by name; the broken ones last.
  if (packs_.size() > 1) {
    std::stable_sort(packs_.begin() + 1, packs_.end(), [](const QVariant& a, const QVariant& b) {
      const QVariantMap x = a.toMap(), y = b.toMap();
      const bool xBad = !x["error"].toString().isEmpty(), yBad = !y["error"].toString().isEmpty();
      if (xBad != yBad) return yBad;
      return x["name"].toString().compare(y["name"].toString(), Qt::CaseInsensitive) < 0;
    });
  }
}

void ThemeBridge::scanFolder(const QString& root, bool dev) {
  const QDir dir(root);
  for (const QFileInfo& folder : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
    const QString id = folder.fileName();
    // Dev folder: skip templates ("_template") and Rancha's own pack, which is always the built-in one.
    if (dev && (id.startsWith(QLatin1Char('_')) || id == QLatin1String("rancha"))) continue;
    if (id == QLatin1String("rancha")) {
      packs_.append(QVariantMap{{"id", id}, {"name", id}, {"author", QString()}, {"description", QString()},
                                {"builtIn", false}, {"error", tr("Rancha's own theme pack has this name; rename the folder.")},
                                {"variants", QVariantList{}}});
      continue;
    }
    // A dev pack with this id is loaded first, so the installed pack with the same id is skipped.
    const bool taken = std::any_of(packs_.begin(), packs_.end(), [&id](const QVariant& v) {
      return v.toMap().value(QStringLiteral("id")).toString() == id;
    });
    if (!taken) addPack(folder.absoluteFilePath(), id, false, dev);
  }
}

void ThemeBridge::addPack(const QString& folder, const QString& id, bool builtIn, bool dev) {
  QVariantMap entry{{"id", id}, {"name", id}, {"author", QString()}, {"description", QString()},
                    {"builtIn", builtIn}, {"error", QString()}, {"variants", QVariantList{}}};
  QString error;
  rancha::ThemePack parsed;
  bool ok = false;
  QFile json(folder + QStringLiteral("/pack.json"));
  if (!rancha::validThemePackId(id.toStdString())) {
    error = tr("The folder name can only have a-z, 0-9, - and _.");
  } else if (!json.exists()) {
    error = tr("There is no pack.json in the folder.");
  } else if (json.size() > kPackJsonLimit || !json.open(QIODevice::ReadOnly)) {
    error = tr("pack.json cannot be read.");
  } else {
    std::string why;
    const auto result = rancha::parseThemePack(id.toStdString(), json.readAll().toStdString(), &why);
    if (!result) {
      error = QString::fromStdString(why);
    } else {
      parsed = *result;
      ok = true;
    }
  }
  if (ok) {
    entry["name"] = QString::fromStdString(parsed.name) + (dev ? QStringLiteral(" (dev)") : QString());
    entry["author"] = QString::fromStdString(parsed.author);
    entry["description"] = QString::fromStdString(parsed.description);
    if (!dev && !rancha::themePackCompatible(parsed, rancha::kVersion)) {
      error = tr("This theme pack needs Rancha %1 or newer. Update Rancha to use it.")
                  .arg(QString::fromStdString(parsed.minRancha));
      ok = false;
    }
  }
  if (ok) {
    QVariantList variants;
    for (const auto& v : parsed.variants) {
      const QString preview = QString::fromStdString(v.preview);
      variants.append(QVariantMap{{"id", QString::fromStdString(v.id)},
                                  {"name", QString::fromStdString(v.name)},
                                  {"dark", v.isDark},
                                  {"preview", sourceFor(folder, builtIn, id, preview)}});
    }
    entry["variants"] = variants;
    if (!builtIn) {
      // Format 3: the fonts a pack ships with are registered here, so its family name resolves. Each file is checked
      // against its listed size and sha256 first; a file that fails is skipped and the bundled font stays in use.
      for (const auto& asset : parsed.assets) {
        const QString assetPath = QString::fromStdString(asset.path);
        const QString ext = assetPath.section(QLatin1Char('.'), -1).toLower();
        if (ext != QLatin1String("ttf") && ext != QLatin1String("otf")) continue;
        QFile file(folder + QLatin1Char('/') + assetPath);
        if (!file.open(QIODevice::ReadOnly) || qint64(file.size()) != qint64(asset.size)) continue;
        const QByteArray data = file.readAll();
        const QString digest = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
        if (digest != QString::fromStdString(asset.sha256)) continue;
        const int fontId = QFontDatabase::addApplicationFontFromData(data);
        if (fontId < 0) {
          qWarning("Theme pack \"%s\": font %s could not be registered", qPrintable(id), qPrintable(assetPath));
          continue;
        }
        packFontIds_.push_back(fontId);
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        qInfo("Theme pack \"%s\": font %s registered as \"%s\"", qPrintable(id), qPrintable(assetPath),
              qPrintable(families.isEmpty() ? QStringLiteral("?") : families.first()));
      }
    }
    loaded_.push_back(LoadedPack{std::move(parsed), builtIn, folder});
  }
  entry["error"] = error;
  packs_.append(entry);
}

const ThemeBridge::LoadedPack* ThemeBridge::findUsable(const QString& id) const {
  for (const LoadedPack& p : loaded_)
    if (QString::fromStdString(p.pack.id) == id) return &p;
  return nullptr;
}

const rancha::ThemeVariant* ThemeBridge::findVariant(const LoadedPack& pack, const QString& id) {
  for (const auto& v : pack.pack.variants)
    if (QString::fromStdString(v.id) == id) return &v;
  return nullptr;
}

QVariantList ThemeBridge::variants() const {
  for (const QVariant& value : packs_) {
    const QVariantMap map = value.toMap();
    if (map.value(QStringLiteral("id")).toString() == activePack_)
      return map.value(QStringLiteral("variants")).toList();
  }
  return {};
}

QString ThemeBridge::activePackName() const {
  for (const QVariant& value : packs_) {
    const QVariantMap map = value.toMap();
    if (map.value(QStringLiteral("id")).toString() == activePack_ && map.value(QStringLiteral("error")).toString().isEmpty())
      return map.value(QStringLiteral("name")).toString();
  }
  return {};
}

QString ThemeBridge::activePackAuthor() const {
  for (const QVariant& value : packs_) {
    const QVariantMap map = value.toMap();
    if (map.value(QStringLiteral("id")).toString() == activePack_ && map.value(QStringLiteral("error")).toString().isEmpty())
      return map.value(QStringLiteral("author")).toString();
  }
  return {};
}

void ThemeBridge::load() {
  if (auto* store = sharedSettingsStoreOrNull()) {
    const auto& saved = store->get();
    settings_.mode = rancha::themeModeFromString(saved.theme);
    settings_.accent = rancha::sanitizeAccent(saved.accent);
    settings_.colorStyle = rancha::colorStyleFromString(saved.colorStyle);
    customAccents_.clear();
    for (const auto& hex : saved.customAccents) customAccents_.append(QString::fromStdString(hex));  // already checked by the settings store
    settings_.corners = rancha::cornerStyleFromString(saved.corners);
    settings_.glass = rancha::glassLevelFromString(saved.glass);
    settings_.motion = rancha::motionLevelFromString(saved.motion);
    settings_.ambientGlow = saved.ambientGlow;
    pack_ = QString::fromStdString(saved.themePack);
    if (pack_.isEmpty()) pack_ = QString::fromLatin1(rancha::kDefaultThemePack);
    variant_ = QString::fromStdString(saved.themeVariant);
    followSystem_ = saved.themeFollowSystem;
    iconTone_ = QString::fromStdString(saved.iconTone);  // already checked by the settings store
  }
  if (pack_.isEmpty()) pack_ = QString::fromLatin1(rancha::kDefaultThemePack);
  if (variant_.isEmpty()) variant_ = QString::fromLatin1(rancha::toString(settings_.mode));
  applyActive();
}

// Only the Rancha pack takes the personalization (accent, corners, glass, motion, glow, color style, icon color).
// Any other pack uses its own look, with the defaults where the pack sets nothing, so the saved choices stay out.
bool ThemeBridge::personalized() const {
  return activePack_.isEmpty() || activePack_ == QString::fromLatin1(rancha::kDefaultThemePack);
}

rancha::ThemeSettings ThemeBridge::paletteSettings() const {
  if (personalized()) return settings_;
  rancha::ThemeSettings defaults;  // Soft corners, normal glass, full motion, glow on, gradient, the default accent
  defaults.mode = settings_.mode;
  return defaults;
}

QVariantMap ThemeBridge::rendererStyle(const QString& renderer, const QString& look) const {
  std::string name = look.toStdString();
  if (look.isEmpty()) {
    name = "flat";
    if (renderer == QLatin1String("button")) name = palette_.buttonLook;
    else if (renderer == QLatin1String("card")) name = palette_.cardLook;
    else if (renderer == QLatin1String("surface")) name = palette_.surfaceLook;
  }
  const rancha::LookStyle style = rancha::rendererLook(renderer.toStdString(), name);
  return QVariantMap{{"look", QString::fromStdString(style.look)},
                     {"sheen", style.sheen},
                     {"edge", style.edge},
                     {"edgeAlpha", style.edgeAlpha}};
}

QString ThemeBridge::packAssetUrl(const QString& relativePath) const {
  const LoadedPack* pack = findUsable(activePack_);
  if (!pack || pack->builtIn || relativePath.isEmpty()) return {};
  const std::string rel = relativePath.toStdString();
  const rancha::ThemeAsset* asset = nullptr;
  for (const auto& a : pack->pack.assets)
    if (a.path == rel) { asset = &a; break; }
  if (!asset) return {};
  const QString full = pack->folder + QLatin1Char('/') + relativePath;
  QFile file(full);
  if (!file.open(QIODevice::ReadOnly) || qint64(file.size()) != qint64(asset->size)) return {};
  const QByteArray data = file.readAll();
  const QString digest = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
  if (digest != QString::fromStdString(asset->sha256)) return {};
  return QUrl::fromLocalFile(full).toString();
}

QString ThemeBridge::iconToneInUse() const {
  return personalized() ? iconTone_ : QStringLiteral("accent");
}

void ThemeBridge::applyActivePalette() {
  const LoadedPack* chosen = findUsable(pack_);
  if (!chosen) {
    pack_ = QString::fromLatin1(rancha::kDefaultThemePack);
    chosen = findUsable(pack_);
  }
  if (!chosen) {
    activePack_.clear();
    activeVariant_.clear();
    restartPending_ = !startupPack_.isEmpty() && activePack_ != startupPack_;
    palette_ = rancha::makePalette(settings_);
    return;
  }
  QString wanted = variant_;
  const rancha::ThemeVariant* v = nullptr;
  if (followSystem_) {
    // System default: the first variant whose dark flag matches the system's dark/light mode.
    const bool wantDark = systemDark();
    for (const auto& item : chosen->pack.variants) {
      if (item.isDark == wantDark) {
        v = &item;
        break;
      }
    }
    if (v) wanted = QString::fromStdString(v->id);
  }
  if (!v) v = findVariant(*chosen, wanted);
  if (!v) {
    if (chosen->pack.id == rancha::kDefaultThemePack) {
      wanted = QString::fromLatin1(rancha::toString(settings_.mode));
      v = findVariant(*chosen, wanted);
    }
    if (!v && !chosen->pack.variants.empty()) {
      wanted = QString::fromStdString(chosen->pack.variants.front().id);
      v = &chosen->pack.variants.front();
    }
  }
  activePack_ = QString::fromStdString(chosen->pack.id);
  restartPending_ = !startupPack_.isEmpty() && activePack_ != startupPack_;
  if (v) {
    variant_ = wanted;
    activeVariant_ = wanted;
    settings_.mode = v->isDark ? rancha::ThemeMode::Dark : rancha::ThemeMode::Light;
    palette_ = rancha::makePalette(paletteSettings(), v->design);
  } else {
    variant_.clear();
    activeVariant_.clear();
    palette_ = rancha::makePalette(paletteSettings());
  }
}

void ThemeBridge::applyActive() {
  applyActivePalette();
  applyFont();
}

// The app font: the bundled family (main.cpp), or the family the active pack names. Only the family changes, so the
// size and weight that main.cpp set stay the same.
void ThemeBridge::applyFont() {
  QFont font = QGuiApplication::font();
  const QString family = palette_.fontFamily.empty() ? s_fontMedium : QString::fromStdString(palette_.fontFamily);
  if (font.family() != family) {
    font.setFamily(family);
    QGuiApplication::setFont(font);
  }
}

QString ThemeBridge::packFont(const QString& bundled) const {
  return palette_.fontFamily.empty() ? bundled : QString::fromStdString(palette_.fontFamily);
}

bool ThemeBridge::usePack(const QString& id, const QString& variant) {
  const LoadedPack* chosen = findUsable(id);
  if (!chosen) return false;
  QString wanted = variant;
  const rancha::ThemeVariant* v = findVariant(*chosen, wanted);
  if (!v && chosen->pack.id == rancha::kDefaultThemePack) {
    wanted = wanted.isEmpty() ? QString::fromLatin1(rancha::toString(settings_.mode)) : wanted;
    v = findVariant(*chosen, wanted);
  }
  if (!v && !chosen->pack.variants.empty()) {
    wanted = QString::fromStdString(chosen->pack.variants.front().id);
    v = &chosen->pack.variants.front();
  }
  if (!v) return false;
  pack_ = id;
  variant_ = wanted;
  followSystem_ = false;  // a specific look was picked by hand
  nlohmann::json patch{{"themePack", pack_.toStdString()}, {"themeVariant", variant_.toStdString()},
                       {"theme", std::string(rancha::toString(v->isDark ? rancha::ThemeMode::Dark : rancha::ThemeMode::Light))},
                       {"themeFollowSystem", false}};
  savePatch(patch);
  applyActive();
  emit changed();
  return true;
}

void ThemeBridge::save(const char* key, const std::string& value) {
  savePatch(nlohmann::json{{key, value}});
}

void ThemeBridge::save(const char* key, bool value) {
  savePatch(nlohmann::json{{key, value}});
}

void ThemeBridge::savePatch(const nlohmann::json& patch) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(patch);
  } catch (const std::exception& error) {
    qWarning("Could not save the settings: %s", error.what());
  }
}

QString ThemeBridge::mode() const { return QString::fromLatin1(rancha::toString(settings_.mode)); }
QString ThemeBridge::accent() const { return QString::fromStdString(settings_.accent); }
QString ThemeBridge::corners() const { return QString::fromLatin1(rancha::toString(settings_.corners)); }
QString ThemeBridge::glass() const { return QString::fromLatin1(rancha::toString(settings_.glass)); }
QString ThemeBridge::motion() const { return QString::fromLatin1(rancha::toString(settings_.motion)); }

void ThemeBridge::setMode(const QString& v) {
  usePack(QString::fromLatin1(rancha::kDefaultThemePack),
          v == QLatin1String("light") || v == QLatin1String("airy") ? QStringLiteral("light") : QStringLiteral("dark"));
}
void ThemeBridge::setPack(const QString& v) {
  const LoadedPack* chosen = findUsable(v);
  if (!chosen) return;
  if (followSystem_) {
    pack_ = v;
    applyActive();
    nlohmann::json patch{{"themePack", pack_.toStdString()}};
    if (!activeVariant_.isEmpty()) {
      patch["themeVariant"] = activeVariant_.toStdString();
      patch["theme"] = std::string(rancha::toString(settings_.mode));
    }
    savePatch(patch);
    emit changed();
    return;
  }
  QString wanted = variant_;
  const rancha::ThemeVariant* found = findVariant(*chosen, wanted);
  if (!found && chosen->pack.id == rancha::kDefaultThemePack) {
    wanted = QString::fromLatin1(rancha::toString(settings_.mode));
    found = findVariant(*chosen, wanted);
  }
  if (!found && !chosen->pack.variants.empty())
    wanted = QString::fromStdString(chosen->pack.variants.front().id);
  usePack(v, wanted);
}
void ThemeBridge::setVariant(const QString& v) {
  usePack(activePack_.isEmpty() ? pack_ : activePack_, v);
}
void ThemeBridge::setFollowSystem(bool value) {
  if (followSystem_ == value) return;
  followSystem_ = value;
  applyActive();
  nlohmann::json patch{{"themeFollowSystem", followSystem_}};
  if (!activeVariant_.isEmpty()) {
    patch["themeVariant"] = activeVariant_.toStdString();
    patch["theme"] = std::string(rancha::toString(settings_.mode));
  }
  savePatch(patch);
  emit changed();
}
QString ThemeBridge::colorStyle() const { return QString::fromLatin1(rancha::toString(settings_.colorStyle)); }
void ThemeBridge::setAccent(const QString& v) {
  settings_.accent = rancha::sanitizeAccent(v.toStdString());
  save("accent", std::string(settings_.accent));
  // Picking a color means the accent is the icon color again (White/Black/Colorful would otherwise hide it).
  if (iconTone_ != QLatin1String("accent")) {
    iconTone_ = QStringLiteral("accent");
    save("iconTone", "accent");
  }
  recompute();
}
void ThemeBridge::setColorStyle(const QString& v) {
  settings_.colorStyle = rancha::colorStyleFromString(v.toStdString());
  save("colorStyle", std::string(rancha::toString(settings_.colorStyle)));
  recompute();
}
void ThemeBridge::setCorners(const QString& v) {
  settings_.corners = rancha::cornerStyleFromString(v.toStdString());
  save("corners", std::string(rancha::toString(settings_.corners)));
  recompute();
}
void ThemeBridge::setGlass(const QString& v) {
  settings_.glass = rancha::glassLevelFromString(v.toStdString());
  save("glass", std::string(rancha::toString(settings_.glass)));
  recompute();
}
void ThemeBridge::setMotion(const QString& v) {
  settings_.motion = rancha::motionLevelFromString(v.toStdString());
  save("motion", std::string(rancha::toString(settings_.motion)));
  recompute();
}
void ThemeBridge::setAmbientGlow(bool v) {
  settings_.ambientGlow = v;
  save("ambientGlow", settings_.ambientGlow);
  recompute();
}

void ThemeBridge::setIconTone(const QString& v) {
  static const QStringList allowed{QStringLiteral("accent"), QStringLiteral("white"), QStringLiteral("black"),
                                   QStringLiteral("colorful")};
  const QString tone = allowed.contains(v) ? v : QStringLiteral("accent");
  if (tone == iconTone_) return;
  iconTone_ = tone;
  save("iconTone", tone.toStdString());
  emit changed();
}

// As the Electron styles.css: white #fff -> #dfe4f0, black #2b2f3a -> #0b0d12, otherwise the accent gradient
// (also for "colorful": icons that belong to no section, such as Big Picture's, keep the accent).
QColor ThemeBridge::iconFrom() const {
  if (iconToneInUse() == QLatin1String("white")) return QColor(0xff, 0xff, 0xff);
  if (iconToneInUse() == QLatin1String("black")) return QColor(0x2b, 0x2f, 0x3a);
  return accentFrom();
}
QColor ThemeBridge::iconTo() const {
  if (paletteSettings().colorStyle == rancha::ColorStyle::Flat) return iconFrom();  // one flat color, not a gradient
  if (iconToneInUse() == QLatin1String("white")) return QColor(0xdf, 0xe4, 0xf0);
  if (iconToneInUse() == QLatin1String("black")) return QColor(0x0b, 0x0d, 0x12);
  return accentTo();
}

// The Electron SECTION_TONES: games and music Purple, reading Blue, video Rose, apps Green.
QVariantMap ThemeBridge::sectionTones() const {
  auto tone = [](const char* from, const char* to) {
    QVariantMap m;
    m[QStringLiteral("from")] = QString::fromLatin1(from);
    m[QStringLiteral("to")] = QString::fromLatin1(to);
    return m;
  };
  QVariantMap all;
  all[QStringLiteral("games")] = tone("#d946ef", "#6d7ff0");
  all[QStringLiteral("reading")] = tone("#8fb0ff", "#5a63ff");
  all[QStringLiteral("video")] = tone("#fb9a85", "#ef3f6f");
  all[QStringLiteral("apps")] = tone("#7be8a8", "#13a86b");
  all[QStringLiteral("music")] = tone("#d946ef", "#6d7ff0");
  // Sidebar entries and Big Picture categories that are not sections: each gets its own color in "colorful" too,
  // so no icon falls back to the accent color (gold star, teal clock, blue list, violet film, pink gamepad, ...).
  all[QStringLiteral("home")] = tone("#5ca6e0", "#2f7bc4");
  all[QStringLiteral("all")] = tone("#7cc4ff", "#2b7fd4");
  all[QStringLiteral("favorites")] = tone("#ffd166", "#d99a1a");
  all[QStringLiteral("recent")] = tone("#5fe0d0", "#17a3a3");
  all[QStringLiteral("videoPlayer")] = tone("#b59cff", "#5a4bd0");
  all[QStringLiteral("bigPicture")] = tone("#ff9aa8", "#c92f4e");
  all[QStringLiteral("settings")] = tone("#c4d0dd", "#56718f");
  all[QStringLiteral("sidebarToggle")] = tone("#7cc8ff", "#2b6fd6");
  if (paletteSettings().colorStyle == rancha::ColorStyle::Flat) {
    for (auto it = all.begin(); it != all.end(); ++it) {
      QVariantMap pair = it.value().toMap();
      pair[QStringLiteral("to")] = pair[QStringLiteral("from")];
      it.value() = pair;
    }
  }
  return all;
}

// The color everything outside the Appearance tab's own accent/icon pickers should highlight, select or glow
// with. "white"/"black" override the accent everywhere; "accent" and "colorful" (when no particular section's
// own tone applies, e.g. a generic button) keep the accent, same as the Electron icons without a section.
QColor ThemeBridge::tint() const {
  if (iconToneInUse() == QLatin1String("white") || iconToneInUse() == QLatin1String("black")) return iconFrom();
  return accentColor();
}
QColor ThemeBridge::tintFrom() const {
  if (iconToneInUse() == QLatin1String("white") || iconToneInUse() == QLatin1String("black")) return iconFrom();
  return accentFrom();
}
QColor ThemeBridge::tintTo() const {
  if (iconToneInUse() == QLatin1String("white") || iconToneInUse() == QLatin1String("black")) return iconTo();
  return accentTo();
}
QColor ThemeBridge::tintInk() const {
  const QColor c = tint();
  const qreal luma = 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF();
  return luma > 0.6 ? QColor(0x0b, 0x0d, 0x12) : QColor(Qt::white);
}

void ThemeBridge::recompute() {
  applyActive();
  emit changed();
}

QVariantList ThemeBridge::accentPresets() const {
  QVariantList list;
  for (const auto& p : rancha::accentPresets()) {
    QVariantMap m;
    m[QStringLiteral("name")] = QString::fromStdString(p.name);
    m[QStringLiteral("main")] = QString::fromStdString(p.main);
    m[QStringLiteral("from")] = QString::fromStdString(p.from);
    m[QStringLiteral("to")] = QString::fromStdString(p.to);
    list.append(m);
  }
  return list;
}

void ThemeBridge::addCustomAccent(const QString& hex) {
  const QString color = QString::fromStdString(rancha::sanitizeAccent(hex.toStdString()));
  if (color.compare(hex.trimmed(), Qt::CaseInsensitive) != 0) return;  // not a valid "#rrggbb": sanitizeAccent fell back to blue
  customAccents_.removeAll(color);
  customAccents_.prepend(color);
  while (customAccents_.size() > static_cast<int>(rancha::kMaxCustomAccents)) customAccents_.removeLast();
  std::vector<std::string> saved;
  for (const QString& c : customAccents_) saved.push_back(c.toStdString());
  nlohmann::json list = nlohmann::json::array();
  for (const auto& c : saved) list.push_back(c);
  savePatch(nlohmann::json{{"customAccents", list}});
  setAccent(color);
}

void ThemeBridge::removeCustomAccent(const QString& hex) {
  if (!customAccents_.removeOne(hex)) return;
  nlohmann::json list = nlohmann::json::array();
  for (const QString& c : customAccents_) list.push_back(c.toStdString());
  savePatch(nlohmann::json{{"customAccents", list}});
  emit changed();
}
