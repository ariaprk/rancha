#pragma once
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QNetworkAccessManager;

// Rancha Store: reads the catalog of theme packs and sound packs from the separate Rancha Store repository
// (catalog.json, see rancha-store/README.md), shows each pack with its preview, downloads a pack into
// <data>/rancha/themes/<id>/ or <data>/rancha/sounds/<id>/, and plays a sound pack's sample.
// The repository address is kStoreBaseUrl below (or RANCHA_STORE_URL); RANCHA_STORE_DIR points at a local copy of the
// store repository for testing without a server. The built-in packs (Rancha theme, Soft Marimba) are always listed.
class StoreBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QString status READ status NOTIFY changed)   // idle | loading | ready | offline
  Q_PROPERTY(QString message READ message NOTIFY changed)
  // [{ id, name, author, description, builtIn, installed, error, minRancha, compatible,
  //    variants: [{ id, name, preview }] }]
  Q_PROPERTY(QVariantList themes READ themes NOTIFY changed)
  // [{ id, name, author, description, builtIn, installed, error, count, previewAvailable }]
  Q_PROPERTY(QVariantList sounds READ sounds NOTIFY changed)
  Q_PROPERTY(QString busyKind READ busyKind NOTIFY changed)  // "" | "theme" | "sound"
  Q_PROPERTY(QString busyId READ busyId NOTIFY changed)
  Q_PROPERTY(QString previewing READ previewing NOTIFY changed)  // sound id whose sample is loading

 public:
  explicit StoreBridge(QObject* parent = nullptr);

  QString status() const { return status_; }
  QString message() const { return message_; }
  QVariantList themes() const;
  QVariantList sounds() const;
  QString busyKind() const { return busyKind_; }
  QString busyId() const { return busyId_; }
  QString previewing() const { return previewing_; }

  Q_INVOKABLE void refresh();
  Q_INVOKABLE void installTheme(const QString& id);
  Q_INVOKABLE void installSound(const QString& id);
  Q_INVOKABLE void previewSound(const QString& id);

 signals:
  void changed();
  void previewReady(const QString& path);
  void installed(const QString& kind, const QString& id);

 private:
  struct PreviewItem {
    QString variant;
    QString label;
    QString image;
  };
  struct ThemeItem {
    QString id;
    QString name;
    QString author;
    QString description;
    QString path;
    bool builtIn = false;
    QString minRancha;  // oldest Rancha version that can use this pack ("" = no minimum)
    QVector<PreviewItem> previews;
    QString error;
  };
  struct SoundItem {
    QString id;
    QString name;
    QString author;
    QString description;
    QString path;
    QString preview;
    bool builtIn = false;
    int count = 0;
    QString error;
  };
  using FetchCallback = std::function<void(bool ok, const QByteArray& data, const QString& error)>;

  void loadFallback();
  bool parseCatalog(const QByteArray& data, QVector<ThemeItem>& themes, QVector<SoundItem>& sounds, QString* error) const;
  void fetchBytes(const QString& relative, qint64 maxBytes, FetchCallback callback);
  QString localStoreDir() const;
  QString storeBaseUrl() const;
  QString resolveSource(const QString& relative) const;
  QString themesFolder() const;
  QString soundsFolder() const;
  bool isThemeInstalled(const ThemeItem& item) const;
  bool isThemeCompatible(const ThemeItem& item) const;
  bool isSoundInstalled(const SoundItem& item) const;
  QString themePreviewSource(const ThemeItem& item, const QString& image) const;
  bool soundPreviewAvailable(const SoundItem& item) const;
  ThemeItem* findTheme(const QString& id);
  SoundItem* findSound(const QString& id);
  const ThemeItem* findTheme(const QString& id) const;
  const SoundItem* findSound(const QString& id) const;
  bool beginStaging(const QString& id, const QByteArray& manifest, QString* error);
  void downloadNext();
  void downloadAsset(int assetIndex);
  void finishInstall();
  void failInstall(const QString& error);

  QNetworkAccessManager* network_ = nullptr;
  QVector<ThemeItem> themeItems_;
  QVector<SoundItem> soundItems_;
  QString status_ = QStringLiteral("idle");
  QString message_;
  QString busyKind_;
  QString busyId_;
  QString previewing_;
  QString installStaging_;
  QString installPath_;
  QStringList installFiles_;
  // Format 3 assets of a theme pack (fonts, pictures): each is checked by size and sha256 before it is kept.
  struct InstallAsset {
    QString path;
    qint64 size = 0;
    QString sha256;
  };
  QVector<InstallAsset> installAssets_;
  int installIndex_ = 0;
};
