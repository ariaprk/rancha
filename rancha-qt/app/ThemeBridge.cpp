#include "ThemeBridge.h"

#include <QStringList>
#include <QVariantMap>

#include "SettingsAccess.h"

ThemeBridge::ThemeBridge(QObject* parent) : QObject(parent) { load(); }

// Re-reads the look from settings.json (after "Reset appearance to defaults", which resets the store directly).
void ThemeBridge::reload() {
  load();
  emit changed();
}

void ThemeBridge::load() {
  if (auto* store = sharedSettingsStoreOrNull()) {
    const auto& saved = store->get();
    settings_.mode = rancha::themeModeFromString(saved.theme);
    settings_.accent = rancha::sanitizeAccent(saved.accent);
    settings_.corners = rancha::cornerStyleFromString(saved.corners);
    settings_.glass = rancha::glassLevelFromString(saved.glass);
    settings_.motion = rancha::motionLevelFromString(saved.motion);
    settings_.ambientGlow = saved.ambientGlow;
    iconTone_ = QString::fromStdString(saved.iconTone);  // already checked by the settings store
  }
  palette_ = rancha::makePalette(settings_);
}

void ThemeBridge::save(const char* key, const std::string& value) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{key, value}});
  } catch (const std::exception& error) {
    qWarning("Could not save the settings: %s", error.what());
  }
}

void ThemeBridge::save(const char* key, bool value) {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) return;
  try {
    store->update(nlohmann::json{{key, value}});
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
  settings_.mode = rancha::themeModeFromString(v.toStdString());
  save("theme", std::string(rancha::toString(settings_.mode)));
  recompute();
}
void ThemeBridge::setAccent(const QString& v) {
  settings_.accent = rancha::sanitizeAccent(v.toStdString());
  save("accent", std::string(settings_.accent));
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
  if (iconTone_ == QLatin1String("white")) return QColor(0xff, 0xff, 0xff);
  if (iconTone_ == QLatin1String("black")) return QColor(0x2b, 0x2f, 0x3a);
  return accentFrom();
}
QColor ThemeBridge::iconTo() const {
  if (iconTone_ == QLatin1String("white")) return QColor(0xdf, 0xe4, 0xf0);
  if (iconTone_ == QLatin1String("black")) return QColor(0x0b, 0x0d, 0x12);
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
  return all;
}

void ThemeBridge::recompute() {
  palette_ = rancha::makePalette(settings_);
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
