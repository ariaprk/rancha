#pragma once
#include <QColor>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "rancha/settings.h"
#include "rancha/theme.h"

// Shows the core's theme (colors, radii, animation times) to QML. All numbers come from rancha::makePalette;
// this class only converts them to Qt types and tells QML when they change.
// Q3: the look is read from settings.json (shared with the Electron app) and every change is saved there.
// Q7: settings.json is now shared with SettingsBridge/BackupBridge through sharedSettingsStoreOrNull(),
// so a change made by one bridge is never overwritten by another's stale in-memory copy.
class ThemeBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  // settings (writable)
  Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)        // "dark" | "light"
  Q_PROPERTY(QString accent READ accent WRITE setAccent NOTIFY changed)  // "#rrggbb"
  Q_PROPERTY(QString corners READ corners WRITE setCorners NOTIFY changed)
  Q_PROPERTY(QString glass READ glass WRITE setGlass NOTIFY changed)
  Q_PROPERTY(QString motion READ motion WRITE setMotion NOTIFY changed)
  Q_PROPERTY(bool ambientGlow READ ambientGlow WRITE setAmbientGlow NOTIFY changed)
  // the color of the sidebar and Big Picture icons (Electron iconTone): "accent" | "white" | "black" | "colorful"
  Q_PROPERTY(QString iconTone READ iconTone WRITE setIconTone NOTIFY changed)
  Q_PROPERTY(QColor iconFrom READ iconFrom NOTIFY changed)  // --icon-1 / --icon-2: the icons' gradient
  Q_PROPERTY(QColor iconTo READ iconTo NOTIFY changed)
  // "colorful": each section's own gradient, { sectionId: { from, to } } (Electron SECTION_TONES)
  Q_PROPERTY(QVariantMap sectionTones READ sectionTones CONSTANT)

  // computed values (read only)
  Q_PROPERTY(bool isDark READ isDark NOTIFY changed)
  Q_PROPERTY(QColor bg READ bg NOTIFY changed)
  Q_PROPERTY(QColor surface READ surface NOTIFY changed)
  Q_PROPERTY(QColor surface2 READ surface2 NOTIFY changed)
  Q_PROPERTY(QColor text READ text NOTIFY changed)
  Q_PROPERTY(QColor textDim READ textDim NOTIFY changed)
  Q_PROPERTY(QColor border READ border NOTIFY changed)
  Q_PROPERTY(QColor glassColor READ glassColor NOTIFY changed)
  Q_PROPERTY(QColor glassBorder READ glassBorder NOTIFY changed)
  Q_PROPERTY(QColor sidebarColor READ sidebarColor NOTIFY changed)
  Q_PROPERTY(QColor topBarColor READ topBarColor NOTIFY changed)
  Q_PROPERTY(QColor cardColor READ cardColor NOTIFY changed)
  Q_PROPERTY(QColor pillColor READ pillColor NOTIFY changed)
  Q_PROPERTY(QColor accentColor READ accentColor NOTIFY changed)
  Q_PROPERTY(QColor accentFrom READ accentFrom NOTIFY changed)
  Q_PROPERTY(QColor accentTo READ accentTo NOTIFY changed)
  Q_PROPERTY(QColor lightCenter READ lightCenter NOTIFY changed)
  Q_PROPERTY(QColor shadeBottom READ shadeBottom NOTIFY changed)
  Q_PROPERTY(qreal ambientStrength READ ambientStrength NOTIFY changed)
  Q_PROPERTY(qreal radius READ radius NOTIFY changed)
  Q_PROPERTY(qreal radiusSmall READ radiusSmall NOTIFY changed)
  Q_PROPERTY(int fastMs READ fastMs NOTIFY changed)
  Q_PROPERTY(int medMs READ medMs NOTIFY changed)
  Q_PROPERTY(qreal hoverScale READ hoverScale NOTIFY changed)
  Q_PROPERTY(QString fontBold READ fontBold CONSTANT)  // family for bold text (the normal family is the app font)
  Q_PROPERTY(QString fontMedium READ fontMedium CONSTANT)  // Inter 500, for text that is a little stronger than the normal (Regular) text

 public:
  explicit ThemeBridge(QObject* parent = nullptr);

  QString mode() const;
  QString accent() const;
  QString corners() const;
  QString glass() const;
  QString motion() const;
  bool ambientGlow() const { return settings_.ambientGlow; }
  void setMode(const QString& value);
  void setAccent(const QString& value);
  void setCorners(const QString& value);
  void setGlass(const QString& value);
  void setMotion(const QString& value);
  void setAmbientGlow(bool value);
  QString iconTone() const { return iconTone_; }
  void setIconTone(const QString& value);
  QColor iconFrom() const;
  QColor iconTo() const;
  QVariantMap sectionTones() const;

  bool isDark() const { return palette_.isDark; }
  QColor bg() const { return toQt(palette_.bg); }
  QColor surface() const { return toQt(palette_.surface); }
  QColor surface2() const { return toQt(palette_.surface2); }
  QColor text() const { return toQt(palette_.text); }
  QColor textDim() const { return toQt(palette_.textDim); }
  QColor border() const { return toQt(palette_.border); }
  QColor glassColor() const { return toQt(palette_.glass); }
  QColor glassBorder() const { return toQt(palette_.glassBorder); }
  QColor sidebarColor() const { return toQt(palette_.sidebar); }
  QColor topBarColor() const { return toQt(palette_.topBar); }
  QColor cardColor() const { return toQt(palette_.card); }
  QColor pillColor() const { return toQt(palette_.pill); }
  QColor accentColor() const { return toQt(palette_.accent); }
  QColor accentFrom() const { return toQt(palette_.accentFrom); }
  QColor accentTo() const { return toQt(palette_.accentTo); }
  QColor lightCenter() const { return toQt(palette_.lightCenter); }
  QColor shadeBottom() const { return toQt(palette_.shadeBottom); }
  qreal ambientStrength() const { return palette_.ambientStrength; }
  qreal radius() const { return palette_.radius; }
  qreal radiusSmall() const { return palette_.radiusSmall; }
  int fastMs() const { return palette_.fastMs; }
  int medMs() const { return palette_.medMs; }
  qreal hoverScale() const { return palette_.hoverScale; }

  // The accent presets as a list of { name, main, from, to } for the color buttons.
  QString fontBold() const { return s_fontBold; }
  QString fontMedium() const { return s_fontMedium; }
  // main.cpp: the family names the bundled Inter files really registered as (before QML is loaded)
  static void setFonts(const QString& bold, const QString& medium) {
    if (!bold.isEmpty()) s_fontBold = bold;
    if (!medium.isEmpty()) s_fontMedium = medium;
  }
  static inline QString s_fontBold = QStringLiteral("Inter");
  static inline QString s_fontMedium = QStringLiteral("Inter");

  Q_INVOKABLE QVariantList accentPresets() const;
  Q_INVOKABLE void reload();  // re-read settings.json (after the settings were reset elsewhere)

  static QColor toQt(const rancha::Rgba& c) { return QColor::fromRgbF(c.r / 255.0, c.g / 255.0, c.b / 255.0, c.a); }

 signals:
  void changed();

 private:
  void recompute();
  void load();
  void save(const char* key, const std::string& value);
  void save(const char* key, bool value);
  rancha::ThemeSettings settings_;
  rancha::Palette palette_;
  QString iconTone_ = QStringLiteral("accent");
};
