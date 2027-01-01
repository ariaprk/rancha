#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <vector>

#include "rancha/settings.h"

// Everything in Settings that is not ThemeBridge's job (look/theme): size, motion, sounds,
// the comic reader, music playback, and the online-art API keys. One property per field,
// each saved to settings.json the moment it changes (Q7, port of SettingsPage.tsx outside
// the "Appearance" tab, which ThemeBridge already covers).
// Shares one SettingsStore with ThemeBridge/BackupBridge (see SettingsAccess.h) so none of
// the three bridges can overwrite another's change with a stale in-memory copy.
class SettingsBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(int uiScale READ uiScale WRITE setUiScale NOTIFY changed)
  Q_PROPERTY(int cardSize READ cardSize WRITE setCardSize NOTIFY changed)
  // Qt app only: layout and cover size saved separately for each sidebar tab. The two fields above are
  // the defaults for tabs that have no entry yet.
  Q_PROPERTY(QString viewMode READ viewMode NOTIFY changed)
  Q_PROPERTY(QVariantMap sectionViewModes READ sectionViewModes NOTIFY changed)
  Q_PROPERTY(QVariantMap sectionCardSizes READ sectionCardSizes NOTIFY changed)
  Q_PROPERTY(bool sounds READ sounds WRITE setSounds NOTIFY changed)
  Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY changed)
  // Built-in sidebar sections hidden from the sidebar ("games", "reading", "video", "apps", "music").
  Q_PROPERTY(QStringList sidebarHiddenSections READ sidebarHiddenSections NOTIFY changed)
  Q_PROPERTY(QString soundPack READ soundPack WRITE setSoundPack NOTIFY changed)  // a SoundBridge pack id
  Q_PROPERTY(bool autoBackup READ autoBackup WRITE setAutoBackup NOTIFY changed)
  Q_PROPERTY(bool cleanOldDownloads READ cleanOldDownloads WRITE setCleanOldDownloads NOTIFY changed)
  Q_PROPERTY(bool updateAutoCheck READ updateAutoCheck WRITE setUpdateAutoCheck NOTIFY changed)

  Q_PROPERTY(QString readerLayout READ readerLayout WRITE setReaderLayout NOTIFY changed)      // single | double | scroll
  Q_PROPERTY(QString readerFit READ readerFit WRITE setReaderFit NOTIFY changed)                // page | width
  Q_PROPERTY(QString readerDirection READ readerDirection WRITE setReaderDirection NOTIFY changed)  // ltr | rtl
  Q_PROPERTY(QString readerPageTurn READ readerPageTurn WRITE setReaderPageTurn NOTIFY changed)        // full | subtle | off
  Q_PROPERTY(QString readerPageTurnSpeed READ readerPageTurnSpeed WRITE setReaderPageTurnSpeed NOTIFY changed)  // slow | normal | fast
  Q_PROPERTY(bool readerPageTurnEffects READ readerPageTurnEffects WRITE setReaderPageTurnEffects NOTIFY changed)
  Q_PROPERTY(bool readerCoverAlone READ readerCoverAlone WRITE setReaderCoverAlone NOTIFY changed)
  Q_PROPERTY(bool readerHideBars READ readerHideBars WRITE setReaderHideBars NOTIFY changed)

  Q_PROPERTY(QString musicOverlay READ musicOverlay WRITE setMusicOverlay NOTIFY changed)      // hidden | compact | expanded
  Q_PROPERTY(QString musicCorner READ musicCorner WRITE setMusicCorner NOTIFY changed)          // top-left...
  Q_PROPERTY(bool musicAutoplayNext READ musicAutoplayNext WRITE setMusicAutoplayNext NOTIFY changed)
  // R11 (Qt app only): playback, lyrics, folders and the look of the Music page.
  Q_PROPERTY(QString musicReplayGain READ musicReplayGain WRITE setMusicReplayGain NOTIFY changed)  // off | track | album
  Q_PROPERTY(QString musicLyricSize READ musicLyricSize WRITE setMusicLyricSize NOTIFY changed)  // small | medium | large
  Q_PROPERTY(bool musicGapless READ musicGapless WRITE setMusicGapless NOTIFY changed)
  Q_PROPERTY(bool musicShowQueue READ musicShowQueue WRITE setMusicShowQueue NOTIFY changed)
  Q_PROPERTY(bool musicShowLyrics READ musicShowLyrics WRITE setMusicShowLyrics NOTIFY changed)
  Q_PROPERTY(bool bigPictureShowLyrics READ bigPictureShowLyrics WRITE setBigPictureShowLyrics NOTIFY changed)
  Q_PROPERTY(bool miniPlayerOn READ miniPlayerOn WRITE setMiniPlayerOn NOTIFY changed)
  Q_PROPERTY(bool musicPlayerHidden READ musicPlayerHidden WRITE setMusicPlayerHidden NOTIFY changed)
  Q_PROPERTY(bool musicUseQueue READ musicUseQueue WRITE setMusicUseQueue NOTIFY changed)
  Q_PROPERTY(int musicQueueWidth READ musicQueueWidth WRITE setMusicQueueWidth NOTIFY changed)
  Q_PROPERTY(int musicNowWidth READ musicNowWidth WRITE setMusicNowWidth NOTIFY changed)
  Q_PROPERTY(int musicCrossfade READ musicCrossfade WRITE setMusicCrossfade NOTIFY changed)  // seconds 0..12, 0 = off
  // Output device, exclusive audio and equalizer (mpv), and the controller (Settings > Controller).
  Q_PROPERTY(QString musicAudioDevice READ musicAudioDevice WRITE setMusicAudioDevice NOTIFY changed)  // "" = automatic
  Q_PROPERTY(bool musicAudioExclusive READ musicAudioExclusive WRITE setMusicAudioExclusive NOTIFY changed)
  Q_PROPERTY(QString musicEqualizer READ musicEqualizer WRITE setMusicEqualizer NOTIFY changed)
  Q_PROPERTY(bool gamepadNavigation READ gamepadNavigation WRITE setGamepadNavigation NOTIFY changed)
  Q_PROPERTY(bool gamepadOpenBigPicture READ gamepadOpenBigPicture WRITE setGamepadOpenBigPicture NOTIFY changed)
  Q_PROPERTY(QString gamepadGlyphs READ gamepadGlyphs WRITE setGamepadGlyphs NOTIFY changed)
  Q_PROPERTY(QString gamepadConfirm READ gamepadConfirm WRITE setGamepadConfirm NOTIFY changed)
  Q_PROPERTY(QString gamepadPreset READ gamepadPreset WRITE setGamepadPreset NOTIFY changed)
  Q_PROPERTY(QString gamepadMapping READ gamepadMapping WRITE setGamepadMapping NOTIFY changed)
  Q_PROPERTY(bool gamepadVibration READ gamepadVibration WRITE setGamepadVibration NOTIFY changed)
  Q_PROPERTY(int gamepadVibrationStrength READ gamepadVibrationStrength WRITE setGamepadVibrationStrength NOTIFY changed)
  Q_PROPERTY(int gamepadDeadzone READ gamepadDeadzone WRITE setGamepadDeadzone NOTIFY changed)  // percent 20..90
  // Lyric sources switched on, in priority order (ids from lyricSourceChoices).
  Q_PROPERTY(QStringList musicLyricSources READ musicLyricSources WRITE setMusicLyricSources NOTIFY changed)
  Q_PROPERTY(bool musicLyricsAutoFetch READ musicLyricsAutoFetch WRITE setMusicLyricsAutoFetch NOTIFY changed)
  Q_PROPERTY(bool musicWatchFolders READ musicWatchFolders WRITE setMusicWatchFolders NOTIFY changed)
  Q_PROPERTY(bool musicTrackNotifications READ musicTrackNotifications WRITE setMusicTrackNotifications NOTIFY changed)
  Q_PROPERTY(int musicRowHeight READ musicRowHeight WRITE setMusicRowHeight NOTIFY changed)
  Q_PROPERTY(bool musicRowStripes READ musicRowStripes WRITE setMusicRowStripes NOTIFY changed)
  // Every lyric source the app knows: [{id, name}], in the default order.
  Q_PROPERTY(QVariantList lyricSourceChoices READ lyricSourceChoices CONSTANT)

  // Tray and startup (R10, Qt app only).
  Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY changed)
  Q_PROPERTY(bool minimizeToTray READ minimizeToTray WRITE setMinimizeToTray NOTIFY changed)
  Q_PROPERTY(bool startInTray READ startInTray WRITE setStartInTray NOTIFY changed)
  Q_PROPERTY(bool startMinimized READ startMinimized WRITE setStartMinimized NOTIFY changed)
  Q_PROPERTY(bool startWithSystem READ startWithSystem WRITE setStartWithSystem NOTIFY changed)
  Q_PROPERTY(bool showTrayIcon READ showTrayIcon WRITE setShowTrayIcon NOTIFY changed)
  Q_PROPERTY(bool gameEndNotifications READ gameEndNotifications WRITE setGameEndNotifications NOTIFY changed)

  Q_PROPERTY(QString steamGridDbKey READ steamGridDbKey WRITE setSteamGridDbKey NOTIFY changed)
  Q_PROPERTY(QString tmdbKey READ tmdbKey WRITE setTmdbKey NOTIFY changed)
  // Video player launch choice and SubDL API key (Settings > Video player).
  Q_PROPERTY(QString videoPlayerChoice READ videoPlayerChoice WRITE setVideoPlayerChoice NOTIFY changed)  // ask | builtin | external
  Q_PROPERTY(QString videoExternalPlayer READ videoExternalPlayer WRITE setVideoExternalPlayer NOTIFY changed)
  Q_PROPERTY(QString videoExternalArgs READ videoExternalArgs WRITE setVideoExternalArgs NOTIFY changed)
  Q_PROPERTY(QString subdlApiKey READ subdlApiKey WRITE setSubdlApiKey NOTIFY changed)

  // Settings > Emulators (EmulatorsPanel.tsx): the profiles [{id, name, preset, exe, args, retroarch, entry}],
  // the presets to add from [{id, name, systems}] and how many profiles there may be.
  Q_PROPERTY(QVariantList emulators READ emulators NOTIFY changed)
  Q_PROPERTY(QVariantList emulatorPresets READ emulatorPresets CONSTANT)
  Q_PROPERTY(int maxEmulators READ maxEmulators CONSTANT)

  // ranges for the two sliders (interface size, card size), fixed limits from the core
  Q_PROPERTY(int uiScaleMin READ uiScaleMin CONSTANT)
  Q_PROPERTY(int uiScaleMax READ uiScaleMax CONSTANT)
  Q_PROPERTY(int uiScaleAtStart READ uiScaleAtStart CONSTANT)  // -1: QT_SCALE_FACTOR was set by the user
  Q_PROPERTY(int cardSizeMin READ cardSizeMin CONSTANT)
  Q_PROPERTY(int cardSizeMax READ cardSizeMax CONSTANT)

 public:
  explicit SettingsBridge(QObject* parent = nullptr);

  int uiScale() const { return settings_.uiScale; }
  int cardSize() const { return settings_.cardSize; }
  QString viewMode() const { return QString::fromStdString(settings_.viewMode); }
  QVariantMap sectionViewModes() const;
  QVariantMap sectionCardSizes() const;
  bool sounds() const { return settings_.sounds; }
  bool sidebarCollapsed() const { return settings_.sidebarCollapsed; }
  QStringList sidebarHiddenSections() const;
  QString soundPack() const { return QString::fromStdString(settings_.soundPack); }
  bool autoBackup() const { return settings_.autoBackup; }
  bool cleanOldDownloads() const { return settings_.cleanOldDownloads; }
  bool updateAutoCheck() const { return settings_.updateAutoCheck; }
  QString readerLayout() const { return QString::fromStdString(settings_.readerLayout); }
  QString readerFit() const { return QString::fromStdString(settings_.readerFit); }
  QString readerDirection() const { return QString::fromStdString(settings_.readerDirection); }
  QString readerPageTurn() const { return QString::fromStdString(settings_.readerPageTurn); }
  QString readerPageTurnSpeed() const { return QString::fromStdString(settings_.readerPageTurnSpeed); }
  bool readerPageTurnEffects() const { return settings_.readerPageTurnEffects; }
  bool readerCoverAlone() const { return settings_.readerCoverAlone; }
  bool readerHideBars() const { return settings_.readerHideBars; }
  QString musicOverlay() const { return QString::fromStdString(settings_.musicOverlay); }
  QString musicCorner() const { return QString::fromStdString(settings_.musicCorner); }
  bool musicAutoplayNext() const { return settings_.musicAutoplayNext; }
  QString musicReplayGain() const { return QString::fromStdString(settings_.musicReplayGain); }
  QString musicLyricSize() const { return QString::fromStdString(settings_.musicLyricSize); }
  void setMusicLyricSize(const QString& value);
  bool musicGapless() const { return settings_.musicGapless; }
  bool musicShowQueue() const { return settings_.musicShowQueue; }
  bool musicShowLyrics() const { return settings_.musicShowLyrics; }
  void setMusicShowLyrics(bool value);
  bool bigPictureShowLyrics() const { return settings_.bigPictureShowLyrics; }
  void setBigPictureShowLyrics(bool value);
  bool miniPlayerOn() const { return settings_.miniPlayerOn; }
  void setMiniPlayerOn(bool value);
  bool musicPlayerHidden() const { return settings_.musicPlayerHidden; }
  void setMusicPlayerHidden(bool value);
  bool musicUseQueue() const { return settings_.musicUseQueue; }
  void setMusicUseQueue(bool value);
  int musicQueueWidth() const { return settings_.musicQueueWidth; }
  void setMusicQueueWidth(int value);
  int musicNowWidth() const { return settings_.musicNowWidth; }
  void setMusicNowWidth(int value);
  void setMusicShowQueue(bool value);
  int musicCrossfade() const { return settings_.musicCrossfade; }
  QString musicAudioDevice() const { return QString::fromStdString(settings_.musicAudioDevice); }
  bool musicAudioExclusive() const { return settings_.musicAudioExclusive; }
  QString musicEqualizer() const { return QString::fromStdString(settings_.musicEqualizer); }
  bool gamepadNavigation() const { return settings_.gamepadNavigation; }
  bool gamepadOpenBigPicture() const { return settings_.gamepadOpenBigPicture; }
  QString gamepadGlyphs() const { return QString::fromStdString(settings_.gamepadGlyphs); }
  QString gamepadConfirm() const { return QString::fromStdString(settings_.gamepadConfirm); }
  QString gamepadPreset() const { return QString::fromStdString(settings_.gamepadPreset); }
  QString gamepadMapping() const { return QString::fromStdString(settings_.gamepadMapping); }
  bool gamepadVibration() const { return settings_.gamepadVibration; }
  int gamepadVibrationStrength() const { return settings_.gamepadVibrationStrength; }
  int gamepadDeadzone() const { return settings_.gamepadDeadzone; }
  QStringList musicLyricSources() const;
  bool musicLyricsAutoFetch() const { return settings_.musicLyricsAutoFetch; }
  bool musicWatchFolders() const { return settings_.musicWatchFolders; }
  bool musicTrackNotifications() const { return settings_.musicTrackNotifications; }
  int musicRowHeight() const { return settings_.musicRowHeight; }
  bool musicRowStripes() const { return settings_.musicRowStripes; }
  QVariantList lyricSourceChoices() const;
  bool closeToTray() const { return settings_.closeToTray; }
  bool minimizeToTray() const { return settings_.minimizeToTray; }
  bool startInTray() const { return settings_.startInTray; }
  bool startMinimized() const { return settings_.startMinimized; }
  bool startWithSystem() const { return settings_.startWithSystem; }
  bool showTrayIcon() const { return settings_.showTrayIcon; }
  bool gameEndNotifications() const { return settings_.gameEndNotifications; }
  QString steamGridDbKey() const { return QString::fromStdString(settings_.steamGridDbKey); }
  QString tmdbKey() const { return QString::fromStdString(settings_.tmdbKey); }
  QString videoPlayerChoice() const { return QString::fromStdString(settings_.videoPlayerChoice); }
  QString videoExternalPlayer() const { return QString::fromStdString(settings_.videoExternalPlayer); }
  QString videoExternalArgs() const { return QString::fromStdString(settings_.videoExternalArgs); }
  QString subdlApiKey() const { return QString::fromStdString(settings_.subdlApiKey); }

  void setUiScale(int value);
  void setCardSize(int value);
  // Saves the layout / card size for one tab key (e.g. "section:games", "all", "favorites", "recent").
  Q_INVOKABLE void setSectionViewMode(const QString& key, const QString& mode);
  Q_INVOKABLE void setSectionCardSize(const QString& key, int value);
  void setSounds(bool value);
  void setSidebarCollapsed(bool value);
  // Hides or shows one of the five built-in sidebar sections. Other ids and fixed entries are ignored.
  Q_INVOKABLE void setSectionHidden(const QString& id, bool hidden);
  void setSoundPack(const QString& value);
  void setAutoBackup(bool value);
  void setCleanOldDownloads(bool value);
  void setUpdateAutoCheck(bool value);
  void setReaderLayout(const QString& value);
  void setReaderFit(const QString& value);
  void setReaderDirection(const QString& value);
  void setReaderPageTurn(const QString& value);
  void setReaderPageTurnSpeed(const QString& value);
  void setReaderPageTurnEffects(bool value);
  void setReaderCoverAlone(bool value);
  void setReaderHideBars(bool value);
  void setMusicOverlay(const QString& value);
  void setMusicCorner(const QString& value);
  void setMusicAutoplayNext(bool value);
  void setMusicReplayGain(const QString& value);
  void setMusicGapless(bool value);
  void setMusicCrossfade(int value);
  void setMusicAudioDevice(const QString& value);
  void setMusicAudioExclusive(bool value);
  void setMusicEqualizer(const QString& value);
  void setGamepadNavigation(bool value);
  void setGamepadOpenBigPicture(bool value);
  void setGamepadGlyphs(const QString& value);
  void setGamepadConfirm(const QString& value);
  void setGamepadPreset(const QString& value);
  void setGamepadMapping(const QString& value);
  void setGamepadVibration(bool value);
  void setGamepadVibrationStrength(int value);
  void setGamepadDeadzone(int value);
  void setMusicLyricSources(const QStringList& value);
  void setMusicLyricsAutoFetch(bool value);
  void setMusicWatchFolders(bool value);
  void setMusicTrackNotifications(bool value);
  void setMusicRowHeight(int value);
  void setMusicRowStripes(bool value);
  void setCloseToTray(bool value);
  void setMinimizeToTray(bool value);
  void setStartInTray(bool value);
  void setStartMinimized(bool value);
  void setStartWithSystem(bool value);
  void setShowTrayIcon(bool value);
  void setGameEndNotifications(bool value);
  void setSteamGridDbKey(const QString& value);
  void setTmdbKey(const QString& value);
  void setVideoPlayerChoice(const QString& value);
  void setVideoExternalPlayer(const QString& value);
  void setVideoExternalArgs(const QString& value);
  void setSubdlApiKey(const QString& value);

  int uiScaleMin() const { return rancha::kUiScaleRange.min; }
  int uiScaleMax() const { return rancha::kUiScaleRange.max; }
  int uiScaleAtStart() const;
  int cardSizeMin() const { return rancha::kCardSizeRange.min; }
  int cardSizeMax() const { return rancha::kCardSizeRange.max; }

  QVariantList emulators() const;
  QVariantList emulatorPresets() const;
  int maxEmulators() const { return static_cast<int>(rancha::kMaxEmulators); }
  // Each returns "" or the problem to show; a refused change leaves the profile as it was.
  Q_INVOKABLE void restartApp();  // starts a new copy of Rancha, then quits this one (Interface size)
  Q_INVOKABLE QString addEmulator(const QString& presetId, const QString& exe);  // exe "" = choose it later
  Q_INVOKABLE QString changeEmulator(const QString& id, const QString& field, const QString& value);  // name|exe|args|entry
  Q_INVOKABLE void removeEmulator(const QString& id);
  // Emulators found on this PC by their usual program names on PATH and in the common bin folders:
  // [{preset, name, path, added}]. Rancha never guesses a program that is not there.
  Q_INVOKABLE QVariantList detectEmulators() const;
  // Adds every detected emulator that is not in the list yet (an emulator of the same kind without a program gets
  // it). Returns "" or the first problem.
  Q_INVOKABLE QString addDetectedEmulators();

  Q_INVOKABLE void resetAppearance();  // SettingsStore::reset(); also used by LookPanel's "Reset" button

 signals:
  void changed();

 private:
  void save(const char* key, const nlohmann::json& value);
  void reload();  // re-reads from the shared store (after a save by this or another bridge)
  QString saveEmulators(const std::vector<rancha::EmulatorProfile>& profiles);
  // Merges custom emulators that point at the same program (kept from older versions), moves the games of the
  // dropped profile to the kept one and saves the list.
  void migrateEmulators();
  rancha::Settings settings_;
};
