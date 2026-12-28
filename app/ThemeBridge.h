#pragma once
#include <QColor>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <vector>

#include "rancha/settings.h"
#include "rancha/theme.h"
#include "rancha/theme_packs.h"

// Shows the core's theme (colors, radii, animation times) to QML. The look comes from a theme pack: Rancha's own
// pack ("rancha", in the app's resources) or one installed from the Store in <data>/rancha/themes/<id>/ (see
// rancha/theme_packs.h). A pack has one or more variants (Rancha: Dark and Light). The user's accent, corners, glass
// strength, motion and background-glow switch still shape the finished palette.
// Q3: the look is read from settings.json (shared with the Electron app) and every change is saved there.
// Q7: settings.json is shared with SettingsBridge/BackupBridge through sharedSettingsStoreOrNull(),
// so a change made by one bridge is never overwritten by another's stale in-memory copy.
class ThemeBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  // settings (writable)
  Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)        // "dark" | "light" (Rancha pack, compatibility)
  Q_PROPERTY(QString pack READ pack WRITE setPack NOTIFY changed)        // chosen theme pack id
  Q_PROPERTY(QString variant READ variant WRITE setVariant NOTIFY changed)  // chosen variant id in that pack
  Q_PROPERTY(bool followSystem READ followSystem WRITE setFollowSystem NOTIFY changed)  // System default mode
  Q_PROPERTY(bool systemDark READ systemDark NOTIFY changed)             // true when the system asks for dark
  Q_PROPERTY(QString accent READ accent WRITE setAccent NOTIFY changed)  // "#rrggbb"
  Q_PROPERTY(QString colorStyle READ colorStyle WRITE setColorStyle NOTIFY changed)  // "gradient" | "flat"
  Q_PROPERTY(QStringList customAccents READ customAccents NOTIFY changed)  // colors added with the custom color picker
  Q_PROPERTY(QString corners READ corners WRITE setCorners NOTIFY changed)
  Q_PROPERTY(QString glass READ glass WRITE setGlass NOTIFY changed)
  Q_PROPERTY(QString motion READ motion WRITE setMotion NOTIFY changed)
  Q_PROPERTY(bool ambientGlow READ ambientGlow WRITE setAmbientGlow NOTIFY changed)
  // the color of the sidebar and Big Picture icons (Electron iconTone): "accent" | "white" | "black" | "colorful"
  Q_PROPERTY(QString iconTone READ iconTone WRITE setIconTone NOTIFY changed)
  Q_PROPERTY(QColor iconFrom READ iconFrom NOTIFY changed)  // --icon-1 / --icon-2: the icons' gradient
  Q_PROPERTY(QColor iconTo READ iconTo NOTIFY changed)
  // "colorful": each section's own gradient, { sectionId: { from, to } } (Electron SECTION_TONES); follows colorStyle too
  Q_PROPERTY(QVariantMap sectionTones READ sectionTones NOTIFY changed)
  // The emphasis color every other screen should use instead of the accent once iconTone says so: the accent
  // itself for "accent"/"colorful" (colorful only overrides a specific section's own icons/covers, computed where
  // that context is known), or plain white/black for "white"/"black". Everything that highlights, selects or
  // glows outside the Appearance tab's own accent/icon pickers should read this instead of accentColor.
  Q_PROPERTY(QColor tint READ tint NOTIFY changed)
  Q_PROPERTY(QColor tintFrom READ tintFrom NOTIFY changed)
  Q_PROPERTY(QColor tintTo READ tintTo NOTIFY changed)
  // A text/icon color that stays readable on top of tint(): white on dark accents, near-black on light ones
  // (so white/black icon tones and pale custom colors never put white text on a white button).
  Q_PROPERTY(QColor tintInk READ tintInk NOTIFY changed)

  // theme packs (read only): every pack found, the broken ones too (with `error` saying why)
  // [{ id, name, author, description, builtIn, error, variants: [{ id, name, dark, preview }] }]
  Q_PROPERTY(QVariantList packs READ packs NOTIFY packsChanged)
  Q_PROPERTY(QString activePack READ activePack NOTIFY changed)
  Q_PROPERTY(QString activeVariant READ activeVariant NOTIFY changed)
  Q_PROPERTY(QString activePackName READ activePackName NOTIFY changed)
  Q_PROPERTY(QString activePackAuthor READ activePackAuthor NOTIFY changed)
  Q_PROPERTY(QVariantList variants READ variants NOTIFY changed)  // variants of the active pack
  Q_PROPERTY(QString themesFolder READ themesFolder CONSTANT)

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
  Q_PROPERTY(qreal borderWidth READ borderWidth NOTIFY changed)
  Q_PROPERTY(QVariantMap spacing READ spacing NOTIFY changed)
  Q_PROPERTY(QVariantMap typeScale READ typeScale NOTIFY changed)
  Q_PROPERTY(QVariantMap controlSizes READ controlSizes NOTIFY changed)
  Q_PROPERTY(QString buttonLook READ buttonLook NOTIFY changed)  // "flat" | "aero": the look RButton uses by default
  Q_PROPERTY(QString cardLook READ cardLook NOTIFY changed)  // "flat" | "aero": the look SettingsCard and CoverCard use
  Q_PROPERTY(QString surfaceLook READ surfaceLook NOTIFY changed)  // "flat" | "aero": the look of dialogs, menus and panels
  Q_PROPERTY(QString fontBold READ fontBold CONSTANT)  // family for bold text (the normal family is the app font)
  Q_PROPERTY(QString fontMedium READ fontMedium CONSTANT)  // Inter 500, for text that is a little stronger than the normal (Regular) text

 public:
  explicit ThemeBridge(QObject* parent = nullptr);
  static ThemeBridge* instance() { return s_instance; }

  QString mode() const;
  QString pack() const { return pack_; }
  QString variant() const { return variant_; }
  QString accent() const;
  QString colorStyle() const;
  QStringList customAccents() const { return customAccents_; }
  QString corners() const;
  QString glass() const;
  QString motion() const;
  bool ambientGlow() const { return settings_.ambientGlow; }
  bool followSystem() const { return followSystem_; }
  bool systemDark() const;
  void setMode(const QString& value);
  void setPack(const QString& value);
  void setVariant(const QString& value);
  void setFollowSystem(bool value);
  void setAccent(const QString& value);
  void setColorStyle(const QString& value);
  void setCorners(const QString& value);
  void setGlass(const QString& value);
  void setMotion(const QString& value);
  void setAmbientGlow(bool value);
  QString iconTone() const { return iconTone_; }
  void setIconTone(const QString& value);
  QColor iconFrom() const;
  QColor iconTo() const;
  QVariantMap sectionTones() const;

  QVariantList packs() const { return packs_; }
  QString activePack() const { return activePack_; }
  QString activeVariant() const { return activeVariant_; }
  QString activePackName() const;
  QString activePackAuthor() const;
  QVariantList variants() const;
  QString themesFolder() const;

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
  QColor tint() const;
  QColor tintFrom() const;
  QColor tintTo() const;
  QColor tintInk() const;
  QColor lightCenter() const { return toQt(palette_.lightCenter); }
  QColor shadeBottom() const { return toQt(palette_.shadeBottom); }
  qreal ambientStrength() const { return palette_.ambientStrength; }
  qreal radius() const { return palette_.radius; }
  qreal radiusSmall() const { return palette_.radiusSmall; }
  int fastMs() const { return palette_.fastMs; }
  int medMs() const { return palette_.medMs; }
  qreal hoverScale() const { return palette_.hoverScale; }
  qreal borderWidth() const { return palette_.borderWidth; }
  QVariantMap spacing() const {
    return QVariantMap{{QStringLiteral("xs"), palette_.spacing.xs}, {QStringLiteral("sm"), palette_.spacing.sm},
                       {QStringLiteral("md"), palette_.spacing.md}, {QStringLiteral("lg"), palette_.spacing.lg},
                       {QStringLiteral("xl"), palette_.spacing.xl}};
  }
  QVariantMap typeScale() const {
    return QVariantMap{{QStringLiteral("small"), palette_.type.small}, {QStringLiteral("body"), palette_.type.body}};
  }
  QString buttonLook() const { return QString::fromStdString(palette_.buttonLook); }
  QString cardLook() const { return QString::fromStdString(palette_.cardLook); }
  QString surfaceLook() const { return QString::fromStdString(palette_.surfaceLook); }
  QVariantMap controlSizes() const {
    return QVariantMap{{QStringLiteral("buttonSmall"), palette_.controls.buttonSmall},
                       {QStringLiteral("button"), palette_.controls.button}};
  }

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
  // Adds a custom color ("#rrggbb"; invalid text is ignored) to the front of customAccents and makes it the
  // accent. Already-present colors move to the front instead of duplicating; the list is capped (oldest dropped).
  Q_INVOKABLE void addCustomAccent(const QString& hex);
  Q_INVOKABLE void removeCustomAccent(const QString& hex);
  Q_INVOKABLE void reload();  // re-read settings.json (after the settings were reset elsewhere)
  Q_INVOKABLE void rescanPacks();  // look at the themes folder again (after the Store installed a pack)
  Q_INVOKABLE bool usePack(const QString& id, const QString& variant);

  static QColor toQt(const rancha::Rgba& c) { return QColor::fromRgbF(c.r / 255.0, c.g / 255.0, c.b / 255.0, c.a); }

 signals:
  void changed();
  void packsChanged();

 private:
  struct LoadedPack {
    rancha::ThemePack pack;
    bool builtIn = false;
    QString folder;
  };
  void scanPacks();
  void addPack(const QString& folder, const QString& id, bool builtIn);
  void load();
  void applyActive();
  void recompute();
  const LoadedPack* findUsable(const QString& id) const;
  static const rancha::ThemeVariant* findVariant(const LoadedPack& pack, const QString& id);
  void save(const char* key, const std::string& value);
  void save(const char* key, bool value);
  void savePatch(const nlohmann::json& patch);
  rancha::ThemeSettings settings_;
  rancha::Palette palette_;
  QString iconTone_ = QStringLiteral("accent");
  QStringList customAccents_;
  std::vector<LoadedPack> loaded_;
  QVariantList packs_;
  QString pack_ = QString::fromLatin1(rancha::kDefaultThemePack);
  QString variant_ = QString::fromLatin1(rancha::kDefaultThemeVariant);
  bool followSystem_ = false;
  QString activePack_;
  QString activeVariant_;
  static inline ThemeBridge* s_instance = nullptr;
};
