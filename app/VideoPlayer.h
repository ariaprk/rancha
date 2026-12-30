#pragma once
// VIDEO PLAYER: the built-in film / anime player, built on libmpv with the render API.
//
// libmpv decodes and renders (FFmpeg + libplacebo), so every codec and container mpv knows plays:
// H.264, HEVC, AV1, VP9, MPEG-2/4, WMV/VC-1, ProRes, 10-bit/HDR, FLAC/DTS/TrueHD/Opus and more, plus
// embedded and external subtitles (SRT, ASS/SSA, PGS, VobSub, ...), with hardware decoding when available.
// The picture is drawn by VideoSurface (QQuickFramebufferObject) inside the QML screen VideoPlayerScreen.qml.
// This class holds the mpv handle, playlist, tracks, subtitle style, video adjustments and resume points.
//
// libmpv is LGPL when mpv is built without its GPL-only parts; we link it dynamically and copy no mpv code.
// Without libmpv (RANCHA_HAVE_MPV unset) the class still builds and reports `available: false`; video files
// then fall back to the system player as before.
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "rancha/video_progress.h"
#include "rancha/video_settings.h"

struct mpv_handle;
class VideoPreview;

class VideoPlayer : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)  // false when libmpv could not start
  Q_PROPERTY(bool active READ active NOTIFY activeChanged)  // the full-window player screen is shown
  Q_PROPERTY(bool loaded READ loaded NOTIFY stateChanged)   // a file is loaded (playing, paused or ended)
  Q_PROPERTY(bool loading READ loading NOTIFY stateChanged) // a file is being opened
  Q_PROPERTY(bool playing READ playing NOTIFY stateChanged) // loaded and not paused/ended
  Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
  Q_PROPERTY(bool ended READ ended NOTIFY stateChanged)     // end of file reached and nothing followed
  Q_PROPERTY(bool buffering READ buffering NOTIFY stateChanged)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)
  Q_PROPERTY(double position READ position NOTIFY positionChanged)  // seconds
  Q_PROPERTY(double duration READ duration NOTIFY positionChanged)  // seconds, 0 = unknown

  // Saved preferences ("video-settings.json").
  Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)  // 0..100
  Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
  Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)  // 0.25..4.0
  Q_PROPERTY(QString repeat READ repeat WRITE setRepeat NOTIFY modeChanged)  // off | all | one
  Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY modeChanged)
  Q_PROPERTY(bool autoPlayNext READ autoPlayNext WRITE setAutoPlayNext NOTIFY modeChanged)
  Q_PROPERTY(QString hwdec READ hwdec WRITE setHwdec NOTIFY settingsChanged)  // no | auto-safe | auto | vaapi | nvdec | ...
  Q_PROPERTY(bool hwdecFallback READ hwdecFallback WRITE setHwdecFallback NOTIFY settingsChanged)
  Q_PROPERTY(QVariantMap hwdecReport READ hwdecReport NOTIFY hwdecReportChanged)  // what this PC offers, last test result
  Q_PROPERTY(bool hwdecTestRunning READ hwdecTestRunning NOTIFY hwdecReportChanged)
  Q_PROPERTY(bool autoLoadSubs READ autoLoadSubs WRITE setAutoLoadSubs NOTIFY settingsChanged)
  Q_PROPERTY(bool resumePlayback READ resumePlayback WRITE setResumePlayback NOTIFY settingsChanged)
  Q_PROPERTY(QString toneMapping READ toneMapping WRITE setToneMapping NOTIFY settingsChanged)
  Q_PROPERTY(int targetPeak READ targetPeak WRITE setTargetPeak NOTIFY settingsChanged)  // nits, 0 = auto
  Q_PROPERTY(bool hdrComputePeak READ hdrComputePeak WRITE setHdrComputePeak NOTIFY settingsChanged)
  Q_PROPERTY(QString audioDevice READ audioDevice WRITE setAudioDevice NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioDevicesChanged)  // [{id, label}]
  Q_PROPERTY(QString audioEffect READ audioEffect WRITE setAudioEffect NOTIFY settingsChanged)  // off | night | normalize | loudnorm
  Q_PROPERTY(bool equalizerOn READ equalizerOn WRITE setEqualizerOn NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList equalizer READ equalizer WRITE setEqualizer NOTIFY settingsChanged)  // 10 gains, dB
  Q_PROPERTY(bool skipIntroAuto READ skipIntroAuto WRITE setSkipIntroAuto NOTIFY settingsChanged)
  Q_PROPERTY(bool skipOutroAuto READ skipOutroAuto WRITE setSkipOutroAuto NOTIFY settingsChanged)
  Q_PROPERTY(bool rememberTracks READ rememberTracks WRITE setRememberTracks NOTIFY settingsChanged)
  Q_PROPERTY(bool skipIntroAvailable READ skipIntroAvailable NOTIFY skipChanged)
  Q_PROPERTY(bool skipOutroAvailable READ skipOutroAvailable NOTIFY skipChanged)
  Q_PROPERTY(bool audioOnly READ audioOnly WRITE setAudioOnly NOTIFY displayModeChanged)
  Q_PROPERTY(QString subSearchLang READ subSearchLang WRITE setSubSearchLang NOTIFY settingsChanged)
  Q_PROPERTY(bool mpvLog READ mpvLog WRITE setMpvLog NOTIFY settingsChanged)
  Q_PROPERTY(QString logPath READ logPath CONSTANT)
  Q_PROPERTY(double subScale READ subScale WRITE setSubScale NOTIFY subtitleStyleChanged)
  Q_PROPERTY(double subPos READ subPos WRITE setSubPos NOTIFY subtitleStyleChanged)
  Q_PROPERTY(double subFontSize READ subFontSize WRITE setSubFontSize NOTIFY subtitleStyleChanged)
  Q_PROPERTY(bool subBold READ subBold WRITE setSubBold NOTIFY subtitleStyleChanged)
  Q_PROPERTY(QString subColor READ subColor WRITE setSubColor NOTIFY subtitleStyleChanged)
  Q_PROPERTY(int subBackground READ subBackground WRITE setSubBackground NOTIFY subtitleStyleChanged)
  Q_PROPERTY(double subOutline READ subOutline WRITE setSubOutline NOTIFY subtitleStyleChanged)
  Q_PROPERTY(bool forceSubStyle READ forceSubStyle WRITE setForceSubStyle NOTIFY subtitleStyleChanged)
  // Second (dual) subtitle style. It is drawn by the player, not mpv, so it can use its own color and size.
  Q_PROPERTY(double sub2Scale READ sub2Scale WRITE setSub2Scale NOTIFY subtitleStyleChanged)
  Q_PROPERTY(double sub2Pos READ sub2Pos WRITE setSub2Pos NOTIFY subtitleStyleChanged)
  Q_PROPERTY(double sub2FontSize READ sub2FontSize WRITE setSub2FontSize NOTIFY subtitleStyleChanged)
  Q_PROPERTY(bool sub2Bold READ sub2Bold WRITE setSub2Bold NOTIFY subtitleStyleChanged)
  Q_PROPERTY(QString sub2Color READ sub2Color WRITE setSub2Color NOTIFY subtitleStyleChanged)
  Q_PROPERTY(int sub2Background READ sub2Background WRITE setSub2Background NOTIFY subtitleStyleChanged)
  Q_PROPERTY(QString secondarySubtitleText READ secondarySubtitleText NOTIFY secondarySubtitleTextChanged)

  // Per-file subtitle / audio timing and tracks.
  Q_PROPERTY(double subDelay READ subDelay WRITE setSubDelay NOTIFY delayChanged)  // seconds
  Q_PROPERTY(double sub2Delay READ sub2Delay WRITE setSub2Delay NOTIFY delayChanged)  // seconds, second subtitle
  Q_PROPERTY(double audioDelay READ audioDelay WRITE setAudioDelay NOTIFY delayChanged)  // seconds
  Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
  Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
  Q_PROPERTY(QVariantList videoTracks READ videoTracks NOTIFY tracksChanged)
  Q_PROPERTY(int subtitleTrack READ subtitleTrack NOTIFY tracksChanged)  // 0 = off
  Q_PROPERTY(int secondarySubtitleTrack READ secondarySubtitleTrack NOTIFY tracksChanged)  // 0 = off
  Q_PROPERTY(int audioTrack READ audioTrack NOTIFY tracksChanged)  // 0 = off

  // Video adjustments (reset for every file).
  Q_PROPERTY(double videoZoom READ videoZoom WRITE setVideoZoom NOTIFY adjustmentsChanged)
  Q_PROPERTY(double videoPanX READ videoPanX WRITE setVideoPanX NOTIFY adjustmentsChanged)
  Q_PROPERTY(double videoPanY READ videoPanY WRITE setVideoPanY NOTIFY adjustmentsChanged)
  Q_PROPERTY(int videoRotation READ videoRotation WRITE setVideoRotation NOTIFY adjustmentsChanged)  // 0/90/180/270
  Q_PROPERTY(QString aspect READ aspect WRITE setAspect NOTIFY adjustmentsChanged)  // auto | 16:9 | 4:3 | 21:9 | 1:1
  Q_PROPERTY(QString deinterlace READ deinterlace WRITE setDeinterlace NOTIFY adjustmentsChanged)  // no | yes | auto
  Q_PROPERTY(double brightness READ brightness WRITE setBrightness NOTIFY adjustmentsChanged)  // -100..100
  Q_PROPERTY(double contrast READ contrast WRITE setContrast NOTIFY adjustmentsChanged)
  Q_PROPERTY(double saturation READ saturation WRITE setSaturation NOTIFY adjustmentsChanged)
  Q_PROPERTY(double gamma READ gamma WRITE setGamma NOTIFY adjustmentsChanged)
  Q_PROPERTY(double hue READ hue WRITE setHue NOTIFY adjustmentsChanged)

  // A-B loop.
  Q_PROPERTY(bool abLoopActive READ abLoopActive NOTIFY loopChanged)
  Q_PROPERTY(double loopA READ loopA NOTIFY loopChanged)  // -1 = not set
  Q_PROPERTY(double loopB READ loopB NOTIFY loopChanged)  // -1 = not set

  // Chapters and "stats for nerds".
  Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)  // [{time, title}]
  Q_PROPERTY(int currentChapter READ currentChapter NOTIFY chapterChanged)
  Q_PROPERTY(QVariantMap mediaInfo READ mediaInfo NOTIFY mediaInfoChanged)

  // Playlist and the current file.
  Q_PROPERTY(QVariantList playlist READ playlist NOTIFY playlistChanged)  // [{index, path, title, itemId, current}]
  Q_PROPERTY(int playlistCount READ playlistCount NOTIFY playlistChanged)
  Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
  Q_PROPERTY(QString title READ title NOTIFY currentChanged)
  Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentChanged)
  Q_PROPERTY(QString currentItemId READ currentItemId NOTIFY currentChanged)

 public:
  explicit VideoPlayer(QObject* parent = nullptr);
  ~VideoPlayer() override;

  static VideoPlayer* instance();
  mpv_handle* handle() const { return handle_; }
  // Told by VideoSurface's renderer (render thread) when a render context lives or dies, so the mpv handle
  // is not destroyed while a renderer still uses it at shutdown.
  static void renderContextAlive();
  static void renderContextDead();
  // True once VideoSurface's renderer has created libmpv's render context. mpv only starts the video output
  // (and picks the video track) when one exists, so a file is not sent to mpv until this is true.
  static bool renderContextReady();
  // Thread-safe (render callback runs on an mpv thread): queues frameReady() on this object's thread.
  static void requestFrame();
  void reportRenderError(const QString& message);

  bool available() const { return handle_ != nullptr; }
  bool active() const { return active_; }
  bool loaded() const { return loaded_; }
  bool loading() const { return loading_; }
  bool playing() const { return loaded_ && !paused_ && !ended_ && !loading_; }
  bool paused() const { return paused_; }
  bool ended() const { return ended_; }
  bool buffering() const { return buffering_; }
  QString error() const { return error_; }
  double position() const { return position_; }
  double duration() const { return duration_; }

  int volume() const { return settings_.volume; }
  bool muted() const { return settings_.muted; }
  double speed() const { return settings_.speed; }
  QString repeat() const { return QString::fromStdString(settings_.repeat); }
  bool shuffle() const { return settings_.shuffle; }
  bool autoPlayNext() const { return settings_.autoPlayNext; }
  QString hwdec() const { return QString::fromStdString(settings_.hwdec); }
  bool hwdecFallback() const { return settings_.hwdecFallback; }
  QVariantMap hwdecReport() const { return hwdecReport_; }
  bool hwdecTestRunning() const { return hwdecTestRunning_; }
  bool autoLoadSubs() const { return settings_.autoLoadSubs; }
  bool resumePlayback() const { return settings_.resumePlayback; }
  QString toneMapping() const { return QString::fromStdString(settings_.toneMapping); }
  int targetPeak() const { return settings_.targetPeak; }
  bool hdrComputePeak() const { return settings_.hdrComputePeak; }
  QString audioDevice() const { return QString::fromStdString(settings_.audioDevice); }
  QVariantList audioDevices() const { return audioDevices_; }
  QString audioEffect() const { return QString::fromStdString(settings_.audioEffect); }
  bool equalizerOn() const { return settings_.equalizerOn; }
  QVariantList equalizer() const;
  bool skipIntroAuto() const { return settings_.skipIntroAuto; }
  bool skipOutroAuto() const { return settings_.skipOutroAuto; }
  bool rememberTracks() const { return settings_.rememberTracks; }
  bool skipIntroAvailable() const;
  bool skipOutroAvailable() const;
  bool audioOnly() const { return settings_.audioOnly; }
  QString subSearchLang() const { return QString::fromStdString(settings_.subSearchLang); }
  bool mpvLog() const { return settings_.mpvLog; }
  QString logPath() const;
  double subScale() const { return settings_.subScale; }
  double subPos() const { return settings_.subPos; }
  double subFontSize() const { return settings_.subFontSize; }
  bool subBold() const { return settings_.subBold; }
  QString subColor() const { return QString::fromStdString(settings_.subColor); }
  int subBackground() const { return settings_.subBackground; }
  double subOutline() const { return settings_.subOutline; }
  bool forceSubStyle() const { return settings_.forceSubStyle; }
  double sub2Scale() const { return settings_.sub2Scale; }
  double sub2Pos() const { return settings_.sub2Pos; }
  double sub2FontSize() const { return settings_.sub2FontSize; }
  bool sub2Bold() const { return settings_.sub2Bold; }
  QString sub2Color() const { return QString::fromStdString(settings_.sub2Color); }
  int sub2Background() const { return settings_.sub2Background; }
  QString secondarySubtitleText() const { return secondarySubtitleText_; }

  double subDelay() const { return subDelay_; }
  double sub2Delay() const { return sub2Delay_; }
  double audioDelay() const { return audioDelay_; }
  QVariantList subtitleTracks() const { return subtitleTracks_; }
  QVariantList audioTracks() const { return audioTracks_; }
  QVariantList videoTracks() const { return videoTracks_; }
  int subtitleTrack() const { return subtitleTrack_; }
  int secondarySubtitleTrack() const { return secondaryTrack_; }
  int audioTrack() const { return audioTrack_; }

  double videoZoom() const { return zoom_; }
  double videoPanX() const { return panX_; }
  double videoPanY() const { return panY_; }
  int videoRotation() const { return rotation_; }
  QString aspect() const { return aspect_; }
  QString deinterlace() const { return deinterlace_; }
  double brightness() const { return brightness_; }
  double contrast() const { return contrast_; }
  double saturation() const { return saturation_; }
  double gamma() const { return gamma_; }
  double hue() const { return hue_; }

  bool abLoopActive() const { return loopActive_; }
  double loopA() const { return loopA_; }
  double loopB() const { return loopB_; }

  QVariantList chapters() const { return chapters_; }
  int currentChapter() const { return currentChapter_; }
  QVariantMap mediaInfo() const { return mediaInfo_; }

  QVariantList playlist() const;
  int playlistCount() const { return static_cast<int>(playlist_.size()); }
  int currentIndex() const { return currentIndex_; }
  QString title() const;
  QString currentPath() const;
  QString currentItemId() const;

  void setVolume(int value);
  void setMuted(bool value);
  void setSpeed(double value);
  void setRepeat(const QString& value);
  void setShuffle(bool value);
  void setAutoPlayNext(bool value);
  void setHwdec(const QString& value);
  void setHwdecFallback(bool value);
  void setAutoLoadSubs(bool value);
  void setResumePlayback(bool value);
  void setToneMapping(const QString& value);
  void setTargetPeak(int value);
  void setHdrComputePeak(bool value);
  void setAudioDevice(const QString& value);
  void setAudioEffect(const QString& value);
  void setEqualizerOn(bool value);
  void setEqualizer(const QVariantList& value);
  void setSkipIntroAuto(bool value);
  void setSkipOutroAuto(bool value);
  void setRememberTracks(bool value);
  void setAudioOnly(bool value);
  void setSubSearchLang(const QString& value);
  void setMpvLog(bool value);
  void setSubScale(double value);
  void setSubPos(double value);
  void setSubFontSize(double value);
  void setSubBold(bool value);
  void setSubColor(const QString& value);
  void setSubBackground(int value);
  void setSubOutline(double value);
  void setForceSubStyle(bool value);
  void setSub2Scale(double value);
  void setSub2Pos(double value);
  void setSub2FontSize(double value);
  void setSub2Bold(bool value);
  void setSub2Color(const QString& value);
  void setSub2Background(int value);

  void setSubDelay(double value);
  void setSub2Delay(double value);
  void setAudioDelay(double value);
  void setVideoZoom(double value);
  void setVideoPanX(double value);
  void setVideoPanY(double value);
  void setVideoRotation(int value);
  void setAspect(const QString& value);
  void setDeinterlace(const QString& value);
  void setBrightness(double value);
  void setContrast(double value);
  void setSaturation(double value);
  void setGamma(double value);
  void setHue(double value);

  // The full-window player. show() with a playlist and no file loaded starts the current file.
  Q_INVOKABLE void show();
  Q_INVOKABLE void close();
  // `files`: paths (strings / QUrls) or {path, title, itemId} objects. Existing files only.
  // Returns true when something was loaded.
  Q_INVOKABLE bool openList(const QVariantList& files, int start = 0);
  Q_INVOKABLE bool openFile(const QString& pathOrUrl);
  Q_INVOKABLE void addToPlaylist(const QVariantList& files);
  // Every video file inside a folder (recursively), sorted naturally by name.
  Q_INVOKABLE void openFolder(const QString& folderOrUrl);
  Q_INVOKABLE void playAt(int index);
  Q_INVOKABLE void removeAt(int index);
  Q_INVOKABLE void moveEntry(int from, int to);
  Q_INVOKABLE void clearPlaylist();

  Q_INVOKABLE void togglePause();
  Q_INVOKABLE void play();
  Q_INVOKABLE void pause();
  Q_INVOKABLE void stop();
  Q_INVOKABLE void next();
  Q_INVOKABLE void previous();
  Q_INVOKABLE bool canNext() const;
  Q_INVOKABLE QString nextTitle() const;
  Q_INVOKABLE void seek(double seconds);
  Q_INVOKABLE void seekBy(double delta);
  Q_INVOKABLE void restart();
  Q_INVOKABLE void frameStep();
  Q_INVOKABLE void frameBackStep();

  Q_INVOKABLE void setSubtitleTrack(int id);
  Q_INVOKABLE void setSecondarySubtitleTrack(int id);
  Q_INVOKABLE void setAudioTrack(int id);
  // secondary = true loads it as the second subtitle track (dual subtitles) without replacing the main one.
  // Loading the same file again reuses its existing track instead of adding a duplicate entry.
  Q_INVOKABLE bool addSubtitleFile(const QString& pathOrUrl, bool secondary = false);
  // Removes an external (loaded) subtitle track from the player's list. Embedded tracks cannot be removed.
  Q_INVOKABLE bool removeSubtitleTrack(int id);
  Q_INVOKABLE void toggleSubtitles();
  Q_INVOKABLE void cycleSubtitleTrack();
  Q_INVOKABLE void nudgeSubDelay(int milliseconds);
  Q_INVOKABLE void nudgeSub2Delay(int milliseconds);
  Q_INVOKABLE void nudgeAudioDelay(int milliseconds);

  // Anime / series helpers: skip detected or saved intro/outro, save points, probe hardware decoding.
  Q_INVOKABLE void skipIntro();
  Q_INVOKABLE void skipOutro();
  Q_INVOKABLE void setSkipPoint(const QString& kind);     // introStart | introEnd | outroStart | outroEnd
  Q_INVOKABLE void clearSkipRange(const QString& which);  // intro | outro
  Q_INVOKABLE void detectHwdec();
  Q_INVOKABLE void testHwdec();
  Q_INVOKABLE void setEqualizerBand(int band, int gain);

  Q_INVOKABLE void setLoopA();
  Q_INVOKABLE void setLoopB();
  Q_INVOKABLE void clearLoopAB();
  Q_INVOKABLE void seekToChapter(int index);
  Q_INVOKABLE void takeScreenshot();
  // Ask the seek-bar preview worker for a thumbnail at `seconds` (asynchronous; emits previewReady).
  Q_INVOKABLE void requestPreview(double seconds);
  Q_INVOKABLE void resetVideoAdjustments();
  Q_INVOKABLE QString formatTime(double seconds) const;

 signals:
  void activeChanged();
  void stateChanged();
  void positionChanged();
  void volumeChanged();
  void speedChanged();
  void modeChanged();
  void settingsChanged();
  void subtitleStyleChanged();
  void secondarySubtitleTextChanged();
  void delayChanged();
  void tracksChanged();
  void adjustmentsChanged();
  void loopChanged();
  void chaptersChanged();
  void chapterChanged();
  void mediaInfoChanged();
  void currentChanged();
  void playlistChanged();
  void errorChanged();
  void resumed(double seconds);
  void notice(const QString& message);
  void screenshotSaved(const QString& path);
  void screenshotFailed(const QString& message);
  void previewReady(double seconds, const QString& fileUrl);
  void hwdecReportChanged();
  void hwdecTested(bool hardware, const QString& active, const QString& message);
  void audioDevicesChanged();
  void displayModeChanged();
  void skipChanged();
  // Emitted when a new video frame may be ready: VideoSurface listens and calls update().
  void frameReady();

 private:
  struct Entry {
    QString path;
    QString title;
    QString itemId;
  };

  mpv_handle* createHandle();
  void loadSettings();
  void saveSettingsNow();
  void loadProgress();
  void saveProgressNow();
  void saveCurrentProgress();

  void drain();
  void handleProperty(const char* name, int format, void* data);

  // All mpv property reads happen on a worker thread: a synchronous mpv_get_property on the GUI thread can
  // block forever when the video output is not consuming frames (minimised window, stalled render loop).
  struct Snapshot {
    bool paused = false;
    double duration = 0.0;
    double position = 0.0;
    QVariantList subtitleTracks;
    QVariantList audioTracks;
    QVariantList videoTracks;
    int subtitleTrack = 0;
    int secondaryTrack = 0;
    int audioTrack = 0;
    QVariantList chapters;
    int currentChapter = 0;
    QVariantMap mediaInfo;
    QVariantList audioDevices;
    QString audioDevice;
  };
  static Snapshot buildSnapshot(mpv_handle* handle);
  void requestSnapshot(bool resumeAfterLoad = false);
  void applySnapshot(const Snapshot& snapshot, bool resumeAfterLoad);
  void invalidateSnapshot();

  void setString(const char* name, const QString& value);
  void setDouble(const char* name, double value);
  void setFlag(const char* name, bool value);
  int command(const QStringList& args);

  void applySettingsToMpv();
  void applyVolume();
  void applySubtitleStyle();
  void applySubtitleTiming();
  void applyVideoAdjustments();
  void applyHdrAndToneMapping();
  void applyAudioOutput();
  void applyAudioFilters();
  void applyAudioOnly();
  void setVideoAdjustment(double& field, double value, const char* property);
  void resetPerFileState();
  void requestLoad();
  void loadCurrent();
  void handleFileLoaded();
  void handleEof();
  void setError(const QString& text);
  void scheduleSettingsSave();
  std::vector<Entry> makeEntries(const QVariantList& files) const;

  // Per-show preferences and saved skip ranges ("video-profiles.json").
  void loadProfiles();
  void saveProfilesNow();
  QString showKeyFor(const QString& path) const;
  QString currentShowKey() const;
  bool currentSkipRange(const QString& which, double* start, double* end) const;
  void applyRememberedTracks();
  void rememberTrackLanguage(const QString& field, int trackId, const QVariantList& tracks);
  void maybeAutoSkip();
  void updateSkipState();
  void appendMpvLog(const QString& text, const char* level);

  mpv_handle* handle_ = nullptr;
  rancha::VideoSettings settings_;
  rancha::VideoPositions positions_;

  std::vector<Entry> playlist_;
  int currentIndex_ = -1;

  bool active_ = false;
  bool loaded_ = false;
  bool loading_ = false;
  bool paused_ = false;
  bool ended_ = false;
  bool buffering_ = false;
  bool eofHandled_ = false;
  bool switching_ = false;
  QString error_;
  QString mpvPath_;
  double loadedResumeAt_ = 0.0;
  QString previewRequestPath_;
  int loadToken_ = 0;

  double position_ = 0.0;
  double duration_ = 0.0;

  double subDelay_ = 0.0;
  double sub2Delay_ = 0.0;
  double audioDelay_ = 0.0;
  QVariantList subtitleTracks_;
  QVariantList audioTracks_;
  QVariantList videoTracks_;
  int subtitleTrack_ = 0;
  int secondaryTrack_ = 0;
  int audioTrack_ = 0;
  int lastSubtitleTrack_ = 0;

  double zoom_ = 0.0;
  double panX_ = 0.0;
  double panY_ = 0.0;
  int rotation_ = 0;
  QString aspect_ = QStringLiteral("auto");
  QString deinterlace_ = QStringLiteral("no");
  double brightness_ = 0.0;
  double contrast_ = 0.0;
  double saturation_ = 0.0;
  double gamma_ = 0.0;
  double hue_ = 0.0;

  bool loopActive_ = false;
  double loopA_ = -1.0;
  double loopB_ = -1.0;

  QVariantList chapters_;
  int currentChapter_ = 0;
  QVariantMap mediaInfo_;

  QTimer settingsSave_;
  QTimer progressTick_;
  QTimer loadWait_;
  int loadWaitTries_ = 0;

  int snapshotGen_ = 0;
  bool snapshotPending_ = false;
  bool snapshotDirty_ = false;
  bool snapshotResume_ = false;

  bool screenshotPending_ = false;
  QString screenshotPath_;
  VideoPreview* preview_ = nullptr;

  bool applyingPrefs_ = false;
  bool autoSkippedIntro_ = false;
  bool autoSkippedOutro_ = false;
  QStringList hwdecQueue_;
  int hwdecQueueIndex_ = 0;
  QString pendingSecondaryPath_;
  QString pendingMainPath_;
  QString secondarySubtitleText_;
  QVariantList audioDevices_;
  QVariantMap hwdecReport_;
  bool hwdecTestRunning_ = false;
  QJsonObject profiles_;
  bool skipIntroAvailable_ = false;
  bool skipOutroAvailable_ = false;

  static inline VideoPlayer* s_instance = nullptr;
  static inline std::atomic<int> s_renderContexts{0};
  static inline std::atomic<int> s_snapshotReaders{0};
};
