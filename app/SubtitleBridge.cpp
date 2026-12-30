#include "SubtitleBridge.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QTemporaryFile>
#include <QUrl>
#include <QUrlQuery>
#include <QVector>
#include <QtGlobal>

#include <algorithm>
#include <exception>

#include "SettingsAccess.h"
#include "VideoPlayer.h"
#include "rancha/data_paths.h"
#include "rancha/rar_archive.h"
#include "rancha/settings.h"
#include "rancha/zip_archive.h"

namespace {

constexpr qint64 kMaxSubtitleBytes = 32 * 1024 * 1024;
constexpr qint64 kMaxArchiveBytes = 64 * 1024 * 1024;
const QString kUserAgent = QStringLiteral("Rancha v1.0");
const QString kSubDlApiBase = QStringLiteral("https://api.subdl.com");
const QString kSubDlDownloadBase = QStringLiteral("https://dl.subdl.com");

bool isSubtitleFile(const QString& path) {
  const QString lower = path.toLower();
  for (const char* ext : {".srt", ".ass", ".ssa", ".sub", ".idx", ".sup", ".vtt", ".smi", ".sbv"})
    if (lower.endsWith(QLatin1String(ext))) return true;
  return false;
}

QString subtitleExtension(const QString& name) {
  const QString ext = QFileInfo(name).suffix().toLower();
  for (const char* allowed : {"srt", "ass", "ssa", "sub", "vtt", "smi", "sbv"})
    if (ext == QLatin1String(allowed)) return ext;
  return {};
}

bool isSubtitleExtension(const QString& ext) { return !subtitleExtension(QStringLiteral("x.") + ext).isEmpty(); }

QString languageLabel(const QString& code) {
  static const QHash<QString, QString> names{
      {QStringLiteral("en"), QStringLiteral("English")},   {QStringLiteral("eng"), QStringLiteral("English")},
      {QStringLiteral("english"), QStringLiteral("English")},
      {QStringLiteral("fa"), QStringLiteral("Persian")},  {QStringLiteral("per"), QStringLiteral("Persian")},
      {QStringLiteral("farsi"), QStringLiteral("Persian")}, {QStringLiteral("persian"), QStringLiteral("Persian")},
      {QStringLiteral("ar"), QStringLiteral("Arabic")}, {QStringLiteral("ara"), QStringLiteral("Arabic")},
      {QStringLiteral("arabic"), QStringLiteral("Arabic")},
      {QStringLiteral("fr"), QStringLiteral("French")}, {QStringLiteral("fre"), QStringLiteral("French")},
      {QStringLiteral("fra"), QStringLiteral("French")}, {QStringLiteral("french"), QStringLiteral("French")},
      {QStringLiteral("es"), QStringLiteral("Spanish")}, {QStringLiteral("spa"), QStringLiteral("Spanish")},
      {QStringLiteral("spanish"), QStringLiteral("Spanish")},
      {QStringLiteral("de"), QStringLiteral("German")}, {QStringLiteral("ger"), QStringLiteral("German")},
      {QStringLiteral("deu"), QStringLiteral("German")}, {QStringLiteral("german"), QStringLiteral("German")},
      {QStringLiteral("tr"), QStringLiteral("Turkish")}, {QStringLiteral("tur"), QStringLiteral("Turkish")},
      {QStringLiteral("turkish"), QStringLiteral("Turkish")},
      {QStringLiteral("ru"), QStringLiteral("Russian")}, {QStringLiteral("rus"), QStringLiteral("Russian")},
      {QStringLiteral("russian"), QStringLiteral("Russian")},
      {QStringLiteral("ja"), QStringLiteral("Japanese")}, {QStringLiteral("jpn"), QStringLiteral("Japanese")},
      {QStringLiteral("japanese"), QStringLiteral("Japanese")},
      {QStringLiteral("ko"), QStringLiteral("Korean")}, {QStringLiteral("kor"), QStringLiteral("Korean")},
      {QStringLiteral("korean"), QStringLiteral("Korean")},
      {QStringLiteral("zh"), QStringLiteral("Chinese")}, {QStringLiteral("chi"), QStringLiteral("Chinese")},
      {QStringLiteral("chinese"), QStringLiteral("Chinese")},
      {QStringLiteral("pt"), QStringLiteral("Portuguese")}, {QStringLiteral("por"), QStringLiteral("Portuguese")},
      {QStringLiteral("portuguese"), QStringLiteral("Portuguese")},
      {QStringLiteral("it"), QStringLiteral("Italian")}, {QStringLiteral("ita"), QStringLiteral("Italian")},
      {QStringLiteral("italian"), QStringLiteral("Italian")},
      {QStringLiteral("nl"), QStringLiteral("Dutch")}, {QStringLiteral("dut"), QStringLiteral("Dutch")},
      {QStringLiteral("dutch"), QStringLiteral("Dutch")},
      {QStringLiteral("pl"), QStringLiteral("Polish")}, {QStringLiteral("pol"), QStringLiteral("Polish")},
      {QStringLiteral("polish"), QStringLiteral("Polish")},
      {QStringLiteral("sv"), QStringLiteral("Swedish")}, {QStringLiteral("swe"), QStringLiteral("Swedish")},
      {QStringLiteral("swedish"), QStringLiteral("Swedish")},
      {QStringLiteral("hi"), QStringLiteral("Hindi")}, {QStringLiteral("hin"), QStringLiteral("Hindi")},
      {QStringLiteral("hindi"), QStringLiteral("Hindi")},
      {QStringLiteral("ur"), QStringLiteral("Urdu")}, {QStringLiteral("urd"), QStringLiteral("Urdu")},
      {QStringLiteral("urdu"), QStringLiteral("Urdu")},
      {QStringLiteral("uk"), QStringLiteral("Ukrainian")}, {QStringLiteral("ukrainian"), QStringLiteral("Ukrainian")},
      {QStringLiteral("he"), QStringLiteral("Hebrew")}, {QStringLiteral("hebrew"), QStringLiteral("Hebrew")},
      {QStringLiteral("id"), QStringLiteral("Indonesian")}, {QStringLiteral("indonesian"), QStringLiteral("Indonesian")},
  };
  const QString lower = code.trimmed().toLower();
  return names.value(lower, lower.isEmpty() ? QStringLiteral("Unknown") : lower.toUpper());
}

QString subdlLanguageCode(const QString& raw) {
  const QString lower = raw.trimmed().toLower();
  if (lower.isEmpty()) return {};
  static const QHash<QString, QString> map{
      {QStringLiteral("english"), QStringLiteral("en")}, {QStringLiteral("eng"), QStringLiteral("en")},
      {QStringLiteral("persian"), QStringLiteral("fa")}, {QStringLiteral("farsi"), QStringLiteral("fa")},
      {QStringLiteral("arabic"), QStringLiteral("ar")}, {QStringLiteral("french"), QStringLiteral("fr")},
      {QStringLiteral("spanish"), QStringLiteral("es")}, {QStringLiteral("german"), QStringLiteral("de")},
      {QStringLiteral("turkish"), QStringLiteral("tr")}, {QStringLiteral("russian"), QStringLiteral("ru")},
      {QStringLiteral("japanese"), QStringLiteral("ja")}, {QStringLiteral("korean"), QStringLiteral("ko")},
      {QStringLiteral("chinese"), QStringLiteral("zh")}, {QStringLiteral("portuguese"), QStringLiteral("pt")},
      {QStringLiteral("italian"), QStringLiteral("it")}, {QStringLiteral("dutch"), QStringLiteral("nl")},
      {QStringLiteral("polish"), QStringLiteral("pl")}, {QStringLiteral("swedish"), QStringLiteral("sv")},
      {QStringLiteral("hindi"), QStringLiteral("hi")}, {QStringLiteral("urdu"), QStringLiteral("ur")},
      {QStringLiteral("ukrainian"), QStringLiteral("uk")}, {QStringLiteral("hebrew"), QStringLiteral("he")},
      {QStringLiteral("indonesian"), QStringLiteral("id")},
  };
  const auto it = map.constFind(lower);
  return it == map.constEnd() ? lower : it.value();
}

QStringList requestedLanguageCodes(const QString& languages) {
  QStringList out;
  for (const QString& part : languages.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
    const QString code = subdlLanguageCode(part);
    if (!code.isEmpty() && !out.contains(code)) out.append(code);
  }
  return out;
}

QString subdlRequestLanguages(const QString& languages) {
  return requestedLanguageCodes(languages).join(QLatin1Char(','));
}

QString singleRequestedLanguage(const QString& languages) {
  const QStringList codes = requestedLanguageCodes(languages);
  return codes.size() == 1 ? codes.first() : QString();
}

const QRegularExpression& episodeRegex() {
  // Accepts S01E01 / S1 E1 / S1 Ep01 / S1 Episode 1 / Season 1 Episode 1 / 1x01.
  static const QRegularExpression re(QStringLiteral(
      R"((?i)(?:season[\s._-]*(\d{1,2})[\s._-]*(?:episode|ep|e)[\s._-]*(\d{1,3})|s(\d{1,2})[\s._-]*(?:episode|ep|e)[\s._-]*(\d{1,3})|(\d{1,2})x(\d{1,3})))"));
  return re;
}

bool parseEpisodeTag(const QString& text, int& season, int& episode) {
  auto matches = episodeRegex().globalMatch(text);
  while (matches.hasNext()) {
    const QRegularExpressionMatch m = matches.next();
    int s = 0, e = 0;
    if (!m.captured(1).isEmpty()) {
      s = m.captured(1).toInt();
      e = m.captured(2).toInt();
    } else if (!m.captured(3).isEmpty()) {
      s = m.captured(3).toInt();
      e = m.captured(4).toInt();
    } else {
      s = m.captured(5).toInt();
      e = m.captured(6).toInt();
    }
    if (s > 0 && e > 0) {
      season = s;
      episode = e;
      return true;
    }
  }
  return false;
}

bool episodeNameMatches(const QString& name, int season, int episode) {
  int s = 0, e = 0;
  return parseEpisodeTag(name, s, e) && s == season && e == episode;
}

QString stripEpisodeTag(const QString& text) {
  QString result = text;
  result.remove(episodeRegex());
  result.replace(QRegularExpression(QStringLiteral(R"([._]+)")), QStringLiteral(" "));
  result = result.simplified();
  const QString trimChars = QStringLiteral(" -_.:/,");
  while (!result.isEmpty() && trimChars.contains(result.front())) result.remove(0, 1);
  while (!result.isEmpty() && trimChars.contains(result.back())) result.chop(1);
  return result.trimmed();
}

QString normalizedToken(const QString& text) {
  QString out;
  out.reserve(text.size());
  for (const QChar ch : text) {
    if (ch.isLetterOrNumber()) out.append(ch.toLower());
  }
  return out;
}

int seasonFromFolders(const QString& entryName) {
  QString path = entryName;
  path.replace(QLatin1Char('\\'), QLatin1Char('/'));
  const int slash = path.lastIndexOf(QLatin1Char('/'));
  if (slash <= 0) return -1;
  const QStringList parts = path.left(slash).split(QLatin1Char('/'), Qt::SkipEmptyParts);
  static const QRegularExpression re(
      QStringLiteral(R"((?:season|saison|temporada|staffel|stagione|الموسم)[\s._-]*0*(\d{1,2})|(?:^|[^a-z0-9])s0*(\d{1,2})(?:[^a-z0-9]|$))"),
      QRegularExpression::CaseInsensitiveOption);
  for (int i = parts.size() - 1; i >= 0; --i) {
    const QRegularExpressionMatch match = re.match(parts.at(i));
    if (!match.hasMatch()) continue;
    const QString value = !match.captured(1).isEmpty() ? match.captured(1) : match.captured(2);
    return value.toInt();
  }
  return -1;
}

bool hasStandaloneNumber(const QString& text, int number) {
  static const QRegularExpression re(QStringLiteral(R"(\d+)"));
  auto matches = re.globalMatch(QFileInfo(text).completeBaseName());
  while (matches.hasNext()) {
    if (matches.next().captured(0).toInt() == number) return true;
  }
  return false;
}

QString entryBaseName(const QString& path) {
  QString p = path;
  p.replace(QLatin1Char('\\'), QLatin1Char('/'));
  const int slash = p.lastIndexOf(QLatin1Char('/'));
  return slash >= 0 ? p.mid(slash + 1) : p;
}

int chooseSubtitleEntry(const QStringList& names, const QString& release, int season, int episode) {
  if (names.isEmpty()) return -1;
  if (names.size() == 1) return 0;
  if (season > 0 && episode > 0) {
    bool anyExplicit = false;
    for (int i = 0; i < names.size(); ++i) {
      int s = 0, e = 0;
      if (!parseEpisodeTag(names.at(i), s, e)) continue;
      anyExplicit = true;
      if (s == season && e == episode) return i;
    }
    if (anyExplicit) return -1;
    bool hasSeasonFolders = false;
    for (const QString& name : names) {
      if (seasonFromFolders(name) >= 0) {
        hasSeasonFolders = true;
        break;
      }
    }
    int found = -1;
    for (int i = 0; i < names.size(); ++i) {
      if (hasSeasonFolders && seasonFromFolders(names.at(i)) != season) continue;
      if (!hasStandaloneNumber(entryBaseName(names.at(i)), episode)) continue;
      if (found >= 0) return -1;
      found = i;
    }
    return found;
  }
  const QString wanted = normalizedToken(QFileInfo(release).completeBaseName());
  const QString wantedFull = normalizedToken(release);
  if (!wanted.isEmpty() || !wantedFull.isEmpty()) {
    int best = 0;
    int bestScore = -1;
    for (int i = 0; i < names.size(); ++i) {
      const QString actual = normalizedToken(QFileInfo(entryBaseName(names.at(i))).completeBaseName());
      int score = 0;
      if (actual == wantedFull || actual == wanted) {
        score = 1000000;
      } else {
        for (const QString& token : {wanted, wantedFull}) {
          if (token.isEmpty()) continue;
          if (actual == token) score = std::max(score, 500000);
          else if (actual.contains(token) || token.contains(actual))
            score = std::max(score, static_cast<int>(std::min(actual.size(), token.size())));
        }
      }
      if (score > bestScore) {
        best = i;
        bestScore = score;
      }
    }
    if (bestScore > 0) return best;
  }
  return 0;
}

QString guessLanguage(const QString& fileName) {
  const QString base = QFileInfo(fileName).completeBaseName().toLower();
  static const QRegularExpression re(QStringLiteral(R"((?:^|[._\- ])(en|eng|fa|per|farsi|ar|ara|fr|fre|fra|es|spa|de|ger|deu|tr|tur|ru|rus|ja|jpn|ko|kor|zh|chi|pt|por|it|ita|nl|dut|pl|pol|sv|swe|hi|hin|ur|urd)(?:$|[._\- ]))"), QRegularExpression::CaseInsensitiveOption);
  const auto match = re.match(base);
  if (!match.hasMatch()) return QStringLiteral("Unknown");
  return languageLabel(match.captured(1));
}

QString cleanName(const QString& name) {
  QString base = QFileInfo(name).fileName();
  if (base.isEmpty()) base = QStringLiteral("subtitle.srt");
  base.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|%\x00-\x1f])")), QStringLiteral("_"));
  base = base.trimmed();
  while (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' '))) base.chop(1);
  if (base.isEmpty()) base = QStringLiteral("subtitle.srt");
  if (base.size() > 120) base = base.left(120);
  return base;
}

// Downloaded subtitles are kept in one folder per video so the Subtitles panel can show just this video's files.
QString cacheFolderForVideo(const QString& videoPath) {
  const QString cleanPath = QDir::cleanPath(QFileInfo(videoPath).absoluteFilePath());
  QString base = QFileInfo(cleanPath).completeBaseName();
  base.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|%\x00-\x1f])")), QStringLiteral("_"));
  base = base.trimmed();
  while (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' '))) base.chop(1);
  if (base.isEmpty()) base = QStringLiteral("video");
  if (base.size() > 60) base = base.left(60);
  const QString hash = QString::fromLatin1(
      QCryptographicHash::hash(cleanPath.toUtf8(), QCryptographicHash::Sha1).toHex().left(10));
  return base + QLatin1Char('-') + hash;
}

QString compactNameKey(const QString& text) {
  QString out;
  out.reserve(text.size());
  for (const QChar ch : text) {
    if (ch.isLetterOrNumber()) out.append(ch.toLower());
  }
  return out;
}

QString cleanMediaStem(const QString& name) {
  QString base = QFileInfo(name).completeBaseName();
  base.remove(QRegularExpression(QStringLiteral(R"(\[[^\]]*\])")));
  base.remove(QRegularExpression(QStringLiteral(R"(\([^)]*\))")));
  base.remove(QRegularExpression(QStringLiteral(
      "(?i)[._ -](?:2160p|1080p|720p|480p|bluray|brrip|webrip|web-dl|webdl|hdtv|dvdrip|x264|x265|hevc|avc|10bit|aac|dts|remux|proper|repack).*$")));
  base.replace(QLatin1Char('.'), QLatin1Char(' '));
  base.replace(QLatin1Char('_'), QLatin1Char(' '));
  return compactNameKey(base.simplified());
}

QString episodeTitleKey(const QString& name) {
  QString base = QFileInfo(name).completeBaseName();
  base.remove(QRegularExpression(QStringLiteral(R"(\[[^\]]*\])")));
  base.remove(QRegularExpression(QStringLiteral(R"(\([^)]*\))")));
  const QRegularExpressionMatch match = episodeRegex().match(base);
  if (match.hasMatch()) base = base.left(match.capturedStart());
  return compactNameKey(base);
}

// A legacy cache file belongs to the video in the initial list only when its name matches the video name.
bool subtitleMatchesVideoName(const QString& subtitleName, const QString& videoName) {
  const QString subBase = QFileInfo(subtitleName).completeBaseName().toLower();
  const QString videoBase = QFileInfo(videoName).completeBaseName().toLower();
  if (subBase.isEmpty() || videoBase.isEmpty()) return false;
  if (subBase.startsWith(videoBase) || videoBase.startsWith(subBase)) return true;
  const QString subKey = cleanMediaStem(subtitleName);
  const QString videoKey = cleanMediaStem(videoName);
  if (subKey.size() >= 3 && videoKey.size() >= 3 &&
      (subKey.startsWith(videoKey) || videoKey.startsWith(subKey)))
    return true;
  int s1 = 0, e1 = 0, s2 = 0, e2 = 0;
  if (parseEpisodeTag(subtitleName, s1, e1) && parseEpisodeTag(videoName, s2, e2) && s1 == s2 && e1 == e2) {
    const QString subTitle = episodeTitleKey(subtitleName);
    const QString videoTitle = episodeTitleKey(videoName);
    if (subTitle.size() >= 3 && videoTitle.size() >= 3 &&
        (subTitle.startsWith(videoTitle) || videoTitle.startsWith(subTitle)))
      return true;
  }
  return false;
}

QString folderVideoLabel(const QString& folderName) {
  static const QRegularExpression hashSuffix(QStringLiteral("-[0-9a-fA-F]{10}$"));
  QString label = folderName;
  label.remove(hashSuffix);
  return label.isEmpty() ? folderName : label;
}

QString stripApiKeyParam(QString link) {
  const int q = link.indexOf(QLatin1Char('?'));
  if (q < 0) return link;
  const QString base = link.left(q);
  QStringList kept;
  for (const QString& part : link.mid(q + 1).split(QLatin1Char('&'), Qt::SkipEmptyParts)) {
    if (!part.startsWith(QStringLiteral("api_key="), Qt::CaseInsensitive)) kept.append(part);
  }
  return kept.isEmpty() ? base : base + QLatin1Char('?') + kept.join(QLatin1Char('&'));
}

QString jsonErrorMessage(const QByteArray& body) {
  QJsonParseError parseError;
  const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
  if (!doc.isObject()) return {};
  const QJsonObject root = doc.object();
  const QJsonValue error = root.value(QStringLiteral("error"));
  if (error.isObject()) {
    const QJsonObject obj = error.toObject();
    QString message = obj.value(QStringLiteral("message")).toString();
    if (message.isEmpty()) message = obj.value(QStringLiteral("code")).toString();
    if (!message.isEmpty()) return message;
  } else if (error.isString() && !error.toString().isEmpty()) {
    return error.toString();
  }
  return root.value(QStringLiteral("message")).toString();
}

}  // namespace

SubtitleBridge::SubtitleBridge(QObject* parent) : QObject(parent), net_(new QNetworkAccessManager(this)) {
  if (VideoPlayer* player = VideoPlayer::instance()) {
    connect(player, &VideoPlayer::currentChanged, this, [this] {
      refreshLocal();
      clearResults();
    });
  }
  refreshLocal();
}

QString SubtitleBridge::subDlApiKey() const {
  if (auto* store = sharedSettingsStoreOrNull()) return QString::fromStdString(store->get().subdlApiKey).trimmed();
  return {};
}

QString SubtitleBridge::suggestedQuery() const {
  VideoPlayer* player = VideoPlayer::instance();
  if (!player) return {};
  QString base = QFileInfo(player->currentPath()).completeBaseName();
  if (base.isEmpty()) base = player->title();
  // Drop common release tags so the search finds the show/film, not the encoder group.
  base.remove(QRegularExpression(QStringLiteral(R"(\[[^\]]*\])")));
  base.remove(QRegularExpression(QStringLiteral(R"(\([^)]*\))")));
  base.remove(QRegularExpression(QStringLiteral("(?i)[._ -](?:2160p|1080p|720p|480p|bluray|brrip|webrip|web-dl|webdl|hdtv|dvdrip|x264|x265|hevc|avc|10bit|aac|dts|remux|proper|repack).*$")));
  base.replace(QLatin1Char('.'), QLatin1Char(' '));
  base.replace(QLatin1Char('_'), QLatin1Char(' '));
  base = base.simplified();
  return base;
}

void SubtitleBridge::refreshLocal() {
  QVariantList list;
  QSet<QString> seen;
  VideoPlayer* player = VideoPlayer::instance();
  const QString videoPath = player ? player->currentPath() : QString();
  QString root;
  try {
    root = QString::fromStdU16String(rancha::dataPaths().subtitles().u16string());
  } catch (const std::exception&) {
  }

  auto addFiles = [&](const QString& dirPath, bool filterForVideo, const QString& source) {
    if (dirPath.isEmpty()) return;
    QDir dir(dirPath);
    if (!dir.exists()) return;
    const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
    for (const QFileInfo& info : files) {
      if (!isSubtitleFile(info.fileName())) continue;
      if (filterForVideo && !videoPath.isEmpty() && !subtitleMatchesVideoName(info.fileName(), videoPath))
        continue;
      const QString absolute = QDir::cleanPath(info.absoluteFilePath());
      if (seen.contains(absolute)) continue;
      seen.insert(absolute);
      QVariantMap map;
      map[QStringLiteral("path")] = absolute;
      map[QStringLiteral("name")] = info.fileName();
      const QString lang = guessLanguage(info.fileName());
      map[QStringLiteral("language")] = lang;
      map[QStringLiteral("langLabel")] = lang;
      map[QStringLiteral("source")] = source;
      map[QStringLiteral("canDelete")] = source != QLatin1String("sidecar");
      list.append(map);
      if (list.size() >= 60) break;
    }
  };

  if (!videoPath.isEmpty()) {
    addFiles(QDir(root).filePath(cacheFolderForVideo(videoPath)), false, QStringLiteral("downloaded"));
    addFiles(QFileInfo(videoPath).absolutePath(), true, QStringLiteral("sidecar"));
    // Older downloads kept directly in the subtitles folder are listed for this video only when the name matches.
    addFiles(root, true, QStringLiteral("cache"));
  }
  localResults_ = list;

  // Every subtitle downloaded or cached in the data folder, for the Cached tab in Find subtitles.
  QVariantList cached;
  if (!root.isEmpty()) {
    struct CachedFile {
      QFileInfo info;
      QString source;
      QString video;
    };
    QVector<CachedFile> found;
    QDir rootDir(root);
    if (rootDir.exists()) {
      const QFileInfoList topFiles = rootDir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
      for (const QFileInfo& info : topFiles) {
        if (!isSubtitleFile(info.fileName())) continue;
        found.append({info, QStringLiteral("cache"), QString()});
      }
      const QFileInfoList folders = rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
      for (const QFileInfo& folder : folders) {
        const QDir dir(folder.absoluteFilePath());
        const QString label = folderVideoLabel(folder.fileName());
        const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& info : files) {
          if (!isSubtitleFile(info.fileName())) continue;
          found.append({info, QStringLiteral("downloaded"), label});
        }
      }
    }
    std::sort(found.begin(), found.end(), [](const CachedFile& a, const CachedFile& b) {
      return a.info.lastModified() > b.info.lastModified();
    });
    for (const CachedFile& entry : found) {
      QVariantMap map;
      map[QStringLiteral("path")] = QDir::cleanPath(entry.info.absoluteFilePath());
      map[QStringLiteral("name")] = entry.info.fileName();
      const QString lang = guessLanguage(entry.info.fileName());
      map[QStringLiteral("language")] = lang;
      map[QStringLiteral("langLabel")] = lang;
      map[QStringLiteral("source")] = entry.source;
      map[QStringLiteral("video")] = entry.video;
      map[QStringLiteral("canDelete")] = true;
      cached.append(map);
      if (cached.size() >= 500) break;
    }
  }
  cachedResults_ = cached;
  emit localChanged();
}

void SubtitleBridge::clearResults() {
  ++searchGen_;
  searching_ = false;
  status_ = QStringLiteral("idle");
  error_.clear();
  results_.clear();
  emit statusChanged();
  emit resultsChanged();
}

void SubtitleBridge::search(const QString& query, const QString& languages) {
  refreshLocal();
  const QString text = query.trimmed();
  auto fail = [this](const QString& message) {
    ++searchGen_;
    searching_ = false;
    status_ = QStringLiteral("error");
    error_ = message;
    results_.clear();
    emit statusChanged();
    emit resultsChanged();
  };
  if (text.isEmpty()) {
    fail(tr("Type the name of the film or show to search for."));
    return;
  }
  if (subDlApiKey().isEmpty()) {
    fail(tr("Add your SubDL API key in Settings > Video player to search and download subtitles. Local subtitle files still work."));
    return;
  }

  ++searchGen_;
  const int gen = searchGen_;
  searching_ = true;
  status_ = QStringLiteral("searching");
  error_.clear();
  results_.clear();
  emit statusChanged();
  emit resultsChanged();

  const QString langText = languages.trimmed().isEmpty() ? QStringLiteral("en") : languages.trimmed();
  startSubDlSearch(text, langText, gen);
}

void SubtitleBridge::startSubDlSearch(const QString& query, const QString& languages, int gen) {
  int season = 0, episode = 0;
  const bool hasEpisode = parseEpisodeTag(query, season, episode);
  QString title = query;
  if (hasEpisode) {
    const QString stripped = stripEpisodeTag(query);
    if (!stripped.isEmpty()) title = stripped;
  }
  const QString subKey = subDlApiKey();
  QUrl url(kSubDlApiBase + QStringLiteral("/api/v2/subtitles/search"));
  QUrlQuery q;
  q.addQueryItem(QStringLiteral("film_name"), title);
  if (hasEpisode) {
    // The query names an episode explicitly: ask for that TV episode.
    q.addQueryItem(QStringLiteral("type"), QStringLiteral("tv"));
    q.addQueryItem(QStringLiteral("season"), QString::number(season));
    q.addQueryItem(QStringLiteral("episode"), QString::number(episode));
  }
  // Without an episode tag leave "type" out: SubDL detects movies and TV shows on its own.
  // Forcing type=movie made TV searches (e.g. "snow white with the red hair") return nothing.
  const QString requestLangs = subdlRequestLanguages(languages);
  if (!requestLangs.isEmpty()) q.addQueryItem(QStringLiteral("languages"), requestLangs);
  q.addQueryItem(QStringLiteral("unpack"), QStringLiteral("1"));
  q.addQueryItem(QStringLiteral("subs_per_page"), QStringLiteral("30"));
  url.setQuery(q);
  QNetworkRequest request(url);
  request.setRawHeader("Authorization", "Bearer " + subKey.toUtf8());
  request.setRawHeader("X-API-Key", subKey.toUtf8());
  request.setRawHeader("Accept", "application/json");
  request.setRawHeader("User-Agent", kUserAgent.toUtf8());
  request.setTransferTimeout(20000);
  QNetworkReply* reply = net_->get(request);
  const QString singleLang = singleRequestedLanguage(languages);
  connect(reply, &QNetworkReply::finished, this, [this, reply, gen, title, season, episode, hasEpisode, singleLang] {
    reply->deleteLater();
    if (gen != searchGen_) return;
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError || code != 200) {
      const QString apiMsg = jsonErrorMessage(body);
      QString msg;
      if (code == 401 || code == 403)
        msg = tr("SubDL refused your API key (%1). Check the API key in Settings > Video player.").arg(code);
      else if (code == 402)
        msg = apiMsg.isEmpty() ? tr("SubDL requires a paid plan for this request (402).") : tr("SubDL: %1").arg(apiMsg);
      else if (code == 429)
        msg = apiMsg.isEmpty() ? tr("SubDL's daily search limit was reached (429). Try again later.") : tr("SubDL: %1").arg(apiMsg);
      else
        msg = apiMsg.isEmpty() ? tr("SubDL search failed: %1").arg(code > 0 ? QStringLiteral("HTTP %1").arg(code) : reply->errorString())
                               : tr("SubDL: %1").arg(apiMsg);
      finishSearch(gen, {}, msg);
      return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) {
      finishSearch(gen, {}, tr("SubDL returned an invalid response."));
      return;
    }
    const QJsonObject root = doc.object();
    const QJsonValue errorValue = root.value(QStringLiteral("error"));
    const bool statusFalse = root.contains(QStringLiteral("status")) && root.value(QStringLiteral("status")).isBool() &&
                             !root.value(QStringLiteral("status")).toBool();
    if (statusFalse || errorValue.isObject() || errorValue.isString()) {
      QString msg = jsonErrorMessage(body);
      if (msg.isEmpty()) msg = tr("SubDL returned an error.");
      finishSearch(gen, {}, tr("SubDL: %1").arg(msg));
      return;
    }
    QString topTitle = title;
    int topYear = 0;
    const QJsonArray results = root.value(QStringLiteral("results")).toArray();
    if (!results.isEmpty()) {
      const QJsonObject firstResult = results.first().toObject();
      const QString resultName = firstResult.value(QStringLiteral("name")).toString();
      if (!resultName.isEmpty()) topTitle = resultName;
      topYear = firstResult.value(QStringLiteral("year")).toInt();
    }
    QVariantList out;
    const QJsonArray subtitles = root.value(QStringLiteral("subtitles")).toArray();
    for (const QJsonValue& value : subtitles) {
      if (out.size() >= 80) break;
      const QJsonObject group = value.toObject();
      const QString groupLangRaw = group.value(QStringLiteral("language")).toString(group.value(QStringLiteral("lang")).toString());
      const QString groupRelease = group.value(QStringLiteral("release_name")).toString(group.value(QStringLiteral("name")).toString());
      const QString groupName = group.value(QStringLiteral("name")).toString();
      const QString groupUrl = group.value(QStringLiteral("url")).toString();
      QString groupNid = group.value(QStringLiteral("n_id")).toString();
      if (groupNid.isEmpty()) groupNid = group.value(QStringLiteral("nId")).toString();
      if (groupNid.isEmpty()) groupNid = group.value(QStringLiteral("nid")).toString();
      const int groupSeason = group.value(QStringLiteral("season")).toInt();
      const int groupEpisode = group.value(QStringLiteral("episode")).toInt();

      auto appendRow = [&](const QString& rawLang, const QString& release, const QString& entryName,
                           const QString& urlPath, const QString& nid, const QString& fileNid,
                           const QString& formatValue, int rowSeason, int rowEpisode, bool hi) {
        if (out.size() >= 80) return;
        QString codeLang = subdlLanguageCode(rawLang);
        if (codeLang.isEmpty()) codeLang = singleLang;
        QString ext = formatValue.trimmed().toLower();
        if (!isSubtitleExtension(ext)) ext = subtitleExtension(entryName);
        if (ext.isEmpty()) ext = subtitleExtension(QUrl(urlPath).path());
        QString formatLabel = ext.toUpper();
        if (formatLabel.isEmpty() && !urlPath.isEmpty()) formatLabel = QFileInfo(QUrl(urlPath).path()).suffix().toUpper();
        QString rel = release.trimmed();
        if (rel.isEmpty()) rel = entryName;
        QVariantMap row;
        row[QStringLiteral("id")] = !fileNid.isEmpty() ? fileNid : (!nid.isEmpty() ? nid : urlPath);
        row[QStringLiteral("fileId")] = 0;
        row[QStringLiteral("language")] = codeLang;
        row[QStringLiteral("langLabel")] = languageLabel(codeLang);
        row[QStringLiteral("title")] = topTitle;
        row[QStringLiteral("year")] = topYear;
        row[QStringLiteral("release")] = rel;
        row[QStringLiteral("format")] = formatLabel;
        row[QStringLiteral("downloads")] = 0;
        row[QStringLiteral("rating")] = 0.0;
        row[QStringLiteral("hearingImpaired")] = hi;
        row[QStringLiteral("season")] = rowSeason;
        row[QStringLiteral("episode")] = rowEpisode;
        row[QStringLiteral("source")] = QStringLiteral("subdl");
        row[QStringLiteral("nId")] = nid;
        row[QStringLiteral("fileNId")] = fileNid;
        row[QStringLiteral("entryName")] = entryName;
        row[QStringLiteral("url")] = stripApiKeyParam(urlPath);
        out.append(row);
      };

      const QJsonArray unpack = group.value(QStringLiteral("unpack_files")).toArray();
      int addedFromUnpack = 0;
      for (const QJsonValue& fileValue : unpack) {
        if (out.size() >= 80) break;
        const QJsonObject file = fileValue.toObject();
        const QString entryName = file.value(QStringLiteral("name")).toString(file.value(QStringLiteral("file_name")).toString());
        const int fileSeason = file.value(QStringLiteral("season")).toInt(0);
        const int fileEpisode = file.value(QStringLiteral("episode")).toInt(0);
        if (hasEpisode) {
          const bool matches = fileSeason > 0 && fileEpisode > 0
                                   ? (fileSeason == season && fileEpisode == episode)
                                   : episodeNameMatches(entryName, season, episode);
          if (!matches) continue;
        }
        const QString fileNid = file.value(QStringLiteral("file_n_id")).toString();
        const QString fileLang = file.value(QStringLiteral("language")).toString(file.value(QStringLiteral("lang")).toString());
        const QString fileRelease = file.value(QStringLiteral("release_name")).toString(groupRelease);
        const QString fileFormat = file.value(QStringLiteral("format")).toString();
        const bool fileHi = file.value(QStringLiteral("hi")).toBool(false);
        QString fileUrl = file.value(QStringLiteral("url")).toString();
        if (fileUrl.isEmpty() && !groupNid.isEmpty() && !fileNid.isEmpty())
          fileUrl = QStringLiteral("/subtitle/%1/%2").arg(groupNid, fileNid);
        appendRow(fileLang.isEmpty() ? groupLangRaw : fileLang, fileRelease, entryName.isEmpty() ? fileRelease : entryName,
                  fileUrl, groupNid, fileNid, fileFormat, fileSeason > 0 ? fileSeason : groupSeason,
                  fileEpisode > 0 ? fileEpisode : groupEpisode, fileHi);
        ++addedFromUnpack;
      }
      if (!addedFromUnpack && (!groupUrl.isEmpty() || !groupNid.isEmpty())) {
        const bool groupHi = group.value(QStringLiteral("hi")).toBool(false);
        appendRow(groupLangRaw, groupRelease, groupName, groupUrl, groupNid, QString(),
                  group.value(QStringLiteral("format")).toString(), groupSeason, groupEpisode, groupHi);
      }
    }
    finishSearch(gen, out, {});
  });
}

void SubtitleBridge::finishSearch(int gen, const QVariantList& rows, const QString& error) {
  if (gen != searchGen_) return;
  results_ = rows;
  searching_ = false;
  error_.clear();
  if (results_.isEmpty()) {
    if (!error.isEmpty()) {
      status_ = QStringLiteral("error");
      error_ = error;
    } else {
      status_ = QStringLiteral("done");
      error_ = tr("No subtitles found. Try a shorter title or another language.");
    }
  } else {
    status_ = QStringLiteral("done");
  }
  emit statusChanged();
  emit resultsChanged();
}

bool SubtitleBridge::loadLocal(int index, bool asSecondary) {
  if (index < 0 || index >= localResults_.size()) return false;
  VideoPlayer* player = VideoPlayer::instance();
  if (!player) return false;
  return player->addSubtitleFile(localResults_.at(index).toMap().value(QStringLiteral("path")).toString(), asSecondary);
}

bool SubtitleBridge::loadCached(int index, bool asSecondary) {
  if (index < 0 || index >= cachedResults_.size()) return false;
  VideoPlayer* player = VideoPlayer::instance();
  if (!player) return false;
  return player->addSubtitleFile(cachedResults_.at(index).toMap().value(QStringLiteral("path")).toString(), asSecondary);
}

bool SubtitleBridge::removeLocal(int index) {
  if (index < 0 || index >= localResults_.size()) return false;
  const QVariantMap row = localResults_.at(index).toMap();
  if (row.value(QStringLiteral("source")).toString() == QLatin1String("sidecar")) return false;
  return removeCachedPath(row.value(QStringLiteral("path")).toString());
}

bool SubtitleBridge::removeCached(int index) {
  if (index < 0 || index >= cachedResults_.size()) return false;
  return removeCachedPath(cachedResults_.at(index).toMap().value(QStringLiteral("path")).toString());
}

bool SubtitleBridge::removeCachedPath(const QString& path) {
  if (path.isEmpty()) return false;
  QString root;
  try {
    root = QString::fromStdU16String(rancha::dataPaths().subtitles().u16string());
  } catch (const std::exception&) {
    return false;
  }
  const QString cleanRoot = QDir::cleanPath(QFileInfo(root).absoluteFilePath());
  const QString cleanPath = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
  if (!cleanPath.startsWith(cleanRoot + QLatin1Char('/'))) return false;
  if (!isSubtitleFile(cleanPath)) return false;
  const QFileInfo info(cleanPath);
  if (!info.exists() || !info.isFile()) return false;
  if (VideoPlayer* player = VideoPlayer::instance()) {
    for (const QVariant& entry : player->subtitleTracks()) {
      const QVariantMap map = entry.toMap();
      const QString file = map.value(QStringLiteral("externalFile")).toString();
      if (file.isEmpty()) continue;
      if (QDir::cleanPath(QFileInfo(file).absoluteFilePath()) == cleanPath)
        player->removeSubtitleTrack(map.value(QStringLiteral("id")).toInt());
    }
  }
  if (!QFile::remove(cleanPath)) return false;
  const QFileInfo parentInfo(cleanPath);
  const QString parentPath = QDir::cleanPath(parentInfo.absoluteDir().absolutePath());
  if (parentPath != cleanRoot) QDir().rmdir(parentPath);
  refreshLocal();
  emit notice(tr("Removed cached subtitle: %1").arg(info.fileName()));
  return true;
}

void SubtitleBridge::download(int index, bool asSecondary) {
  downloadSubDl(index, asSecondary);
}

void SubtitleBridge::downloadSubDl(int index, bool asSecondary) {
  if (index < 0 || index >= results_.size()) return;
  if (downloadStatus_ == QLatin1String("downloading")) return;
  const QVariantMap row = results_.at(index).toMap();
  const QString key = subDlApiKey();
  if (key.isEmpty()) {
    finishDownloadError(tr("Add your SubDL API key in Settings > Video player to download from SubDL."));
    return;
  }
  VideoPlayer* player = VideoPlayer::instance();
  if (!player || !player->loaded()) {
    downloadError_ = tr("Open a video first, then download its subtitle.");
    downloadStatus_ = QStringLiteral("error");
    emit downloadChanged();
    emit notice(downloadError_);
    return;
  }
  const QString nId = row.value(QStringLiteral("nId")).toString().trimmed();
  QString link = stripApiKeyParam(row.value(QStringLiteral("url")).toString().trimmed());
  if (link.startsWith(QStringLiteral("//"))) {
    link = QStringLiteral("https:") + link;
  } else if (!link.isEmpty() && !link.startsWith(QStringLiteral("http://")) && !link.startsWith(QStringLiteral("https://"))) {
    if (link.startsWith(QStringLiteral("/subtitle/")))
      link = kSubDlDownloadBase + link;
    else if (link.startsWith(QStringLiteral("/api/")))
      link = kSubDlApiBase + link;
    else if (link.startsWith(QLatin1Char('/')))
      link = kSubDlDownloadBase + link;
    else
      link = kSubDlDownloadBase + QLatin1Char('/') + link;
  }
  if (link.isEmpty() && !nId.isEmpty()) {
    link = kSubDlApiBase + QStringLiteral("/api/v2/subtitles/") +
           QString::fromLatin1(QUrl::toPercentEncoding(nId)) + QStringLiteral("/download?format=zip");
  }
  if (link.isEmpty()) {
    finishDownloadError(tr("This SubDL result has no download link. Try another result."));
    return;
  }
  QUrl url(link);
  if (url.host().endsWith(QStringLiteral("dl.subdl.com"))) {
    QUrlQuery query(url);
    if (!query.hasQueryItem(QStringLiteral("api_key"))) query.addQueryItem(QStringLiteral("api_key"), key);
    url.setQuery(query);
  }
  const QString videoPath = player->currentPath();
  downloadStatus_ = QStringLiteral("downloading");
  downloadError_.clear();
  downloadingIndex_ = index;
  downloadingSecondary_ = asSecondary;
  emit downloadChanged();
  QNetworkRequest request(url);
  request.setRawHeader("Authorization", "Bearer " + key.toUtf8());
  request.setRawHeader("X-API-Key", key.toUtf8());
  request.setRawHeader("User-Agent", kUserAgent.toUtf8());
  request.setRawHeader("Accept", "*/*");
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  request.setTransferTimeout(60000);
  QNetworkReply* reply = net_->get(request);
  connect(reply, &QNetworkReply::finished, this, [this, reply, row, asSecondary, videoPath] {
    reply->deleteLater();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray bytes = reply->readAll();
    if (reply->error() != QNetworkReply::NoError || code != 200) {
      const QString apiMsg = jsonErrorMessage(bytes);
      if (code == 401 || code == 403)
        finishDownloadError(tr("SubDL refused your API key (%1). Check the API key in Settings > Video player.").arg(code));
      else if (code == 402)
        finishDownloadError(apiMsg.isEmpty() ? tr("SubDL requires a paid plan for this download (402).") : tr("SubDL: %1").arg(apiMsg));
      else if (code == 429)
        finishDownloadError(apiMsg.isEmpty() ? tr("SubDL's daily download limit was reached (429). Try again tomorrow.")
                                             : tr("SubDL: %1").arg(apiMsg));
      else
        finishDownloadError(apiMsg.isEmpty()
                                ? tr("Could not download the subtitle from SubDL: %1")
                                      .arg(code > 0 ? QStringLiteral("HTTP %1").arg(code) : reply->errorString())
                                : tr("SubDL: %1").arg(apiMsg));
      return;
    }
    if (bytes.isEmpty() || bytes.size() > kMaxArchiveBytes) {
      finishDownloadError(tr("The SubDL download was empty or too large."));
      return;
    }
    if (bytes.startsWith('{') || bytes.startsWith('[')) {
      const QString apiMsg = jsonErrorMessage(bytes);
      finishDownloadError(apiMsg.isEmpty() ? tr("SubDL returned an unexpected response instead of a subtitle.")
                                           : tr("SubDL: %1").arg(apiMsg));
      return;
    }
    static const QByteArray zipMagic("PK\x03\x04", 4);
    static const QByteArray zipEmptyMagic("PK\x05\x06", 4);
    static const QByteArray rarMagic("Rar!\x1a\x07", 6);
    int targetSeason = row.value(QStringLiteral("season")).toInt();
    int targetEpisode = row.value(QStringLiteral("episode")).toInt();
    if (targetSeason <= 0 || targetEpisode <= 0) {
      targetSeason = 0;
      targetEpisode = 0;
      if (VideoPlayer* player = VideoPlayer::instance()) {
        if (!parseEpisodeTag(QFileInfo(player->currentPath()).completeBaseName(), targetSeason, targetEpisode)) {
          targetSeason = 0;
          targetEpisode = 0;
        }
      }
    }
    QByteArray subtitleBytes;
    QString ext;
    const bool isArchive = bytes.startsWith(zipMagic) || bytes.startsWith(zipEmptyMagic) || bytes.startsWith(rarMagic);
    if (isArchive) {
      QString error;
      if (!extractSubtitleArchive(bytes, row, targetSeason, targetEpisode, subtitleBytes, ext, error)) {
        finishDownloadError(error);
        return;
      }
    } else {
      subtitleBytes = bytes;
      QString rawExt = row.value(QStringLiteral("format")).toString().trimmed().toLower();
      if (!isSubtitleExtension(rawExt)) rawExt = subtitleExtension(row.value(QStringLiteral("entryName")).toString());
      if (rawExt.isEmpty()) rawExt = subtitleExtension(QUrl(row.value(QStringLiteral("url")).toString()).path());
      if (rawExt.isEmpty()) rawExt = QStringLiteral("srt");
      ext = rawExt;
    }
    QString base = row.value(QStringLiteral("release")).toString().trimmed();
    if (base.isEmpty()) base = row.value(QStringLiteral("title")).toString().trimmed();
    if (base.isEmpty()) base = QStringLiteral("subtitle");
    if (!subtitleExtension(base).isEmpty()) base = QFileInfo(base).completeBaseName();
    base = cleanName(base);
    QString lang = row.value(QStringLiteral("language")).toString().trimmed();
    QString fileName = base;
    if (!lang.isEmpty()) fileName += QLatin1Char('.') + lang;
    fileName += QLatin1Char('.') + ext;
    saveSubtitleBytes(subtitleBytes, fileName, asSecondary, videoPath);
  });
}

bool SubtitleBridge::extractSubtitleArchive(const QByteArray& bytes, const QVariantMap& row, int season, int episode,
                                             QByteArray& outBytes, QString& outExt, QString& error) {
  QTemporaryFile temp(QDir(QDir::tempPath()).filePath(QStringLiteral("rancha-subdl-XXXXXX.tmp")));
  if (!temp.open()) {
    error = tr("Could not create a temporary file for the SubDL archive.");
    return false;
  }
  if (temp.write(bytes) != bytes.size()) {
    error = tr("Could not write the SubDL archive to a temporary file.");
    return false;
  }
  temp.flush();
  temp.close();
  const std::filesystem::path archivePath(temp.fileName().toStdWString());
  const QString release = row.value(QStringLiteral("release")).toString();
  static const QByteArray zipMagic("PK\x03\x04", 4);
  static const QByteArray zipEmptyMagic("PK\x05\x06", 4);
  static const QByteArray rarMagic("Rar!\x1a\x07", 6);
  try {
    if (bytes.startsWith(zipMagic) || bytes.startsWith(zipEmptyMagic)) {
      rancha::ZipArchive archive = rancha::ZipArchive::open(archivePath);
      const auto& entries = archive.entries();
      QStringList names;
      QVector<int> indexes;
      for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        QString name = QString::fromStdString(entries.at(i).name);
        name.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (name.endsWith(QLatin1Char('/')) || subtitleExtension(name).isEmpty()) continue;
        names.append(name);
        indexes.append(i);
      }
      const int pick = chooseSubtitleEntry(names, release, season, episode);
      if (pick < 0) {
        if (season > 0 && episode > 0)
          error = tr("The SubDL archive does not contain a subtitle for S%1E%2.").arg(season, 2, 10, QLatin1Char('0')).arg(episode, 2, 10, QLatin1Char('0'));
        else
          error = tr("The SubDL archive contains no subtitle file.");
        return false;
      }
      const std::vector<std::uint8_t> data = archive.read(entries.at(indexes.at(pick)));
      if (data.empty() || data.size() > static_cast<std::size_t>(kMaxSubtitleBytes)) {
        error = tr("The subtitle file inside the SubDL archive was empty or too large.");
        return false;
      }
      outBytes = QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()));
      outExt = subtitleExtension(names.at(pick));
      return true;
    }
    if (bytes.startsWith(rarMagic)) {
      rancha::RarArchive archive = rancha::RarArchive::open(archivePath);
      const auto& entries = archive.entries();
      QStringList names;
      QVector<int> indexes;
      for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        QString name = QString::fromStdString(entries.at(i).name);
        name.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (name.endsWith(QLatin1Char('/')) || subtitleExtension(name).isEmpty()) continue;
        names.append(name);
        indexes.append(i);
      }
      const int pick = chooseSubtitleEntry(names, release, season, episode);
      if (pick < 0) {
        if (season > 0 && episode > 0)
          error = tr("The SubDL archive does not contain a subtitle for S%1E%2.").arg(season, 2, 10, QLatin1Char('0')).arg(episode, 2, 10, QLatin1Char('0'));
        else
          error = tr("The SubDL archive contains no subtitle file.");
        return false;
      }
      const std::vector<std::uint8_t> data = archive.read(static_cast<std::size_t>(indexes.at(pick)));
      if (data.empty() || data.size() > static_cast<std::size_t>(kMaxSubtitleBytes)) {
        error = tr("The subtitle file inside the SubDL archive was empty or too large.");
        return false;
      }
      outBytes = QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()));
      outExt = subtitleExtension(names.at(pick));
      return true;
    }
    error = tr("SubDL sent an unsupported archive type.");
    return false;
  } catch (const std::exception& e) {
    error = tr("Could not open the SubDL subtitle archive: %1").arg(QString::fromUtf8(e.what()));
    return false;
  }
}

bool SubtitleBridge::saveSubtitleBytes(const QByteArray& bytes, const QString& fileName, bool asSecondary,
                                       const QString& videoPath) {
  if (bytes.isEmpty() || bytes.size() > kMaxSubtitleBytes) {
    finishDownloadError(tr("The subtitle file was empty or too large."));
    return false;
  }
  VideoPlayer* player = VideoPlayer::instance();
  QString directory;
  try {
    const QString root = QString::fromStdU16String(rancha::dataPaths().subtitles().u16string());
    directory = videoPath.isEmpty() ? root : QDir(root).filePath(cacheFolderForVideo(videoPath));
  } catch (const std::exception&) {
    finishDownloadError(tr("Could not find the data folder for subtitles."));
    return false;
  }
  if (!QDir().mkpath(directory)) {
    finishDownloadError(tr("Could not create the subtitles folder."));
    return false;
  }
  const QString clean = cleanName(fileName);
  QString path = QDir(directory).filePath(clean);
  const QFileInfo info(path);
  const QString base = info.completeBaseName();
  const QString ext = info.suffix().isEmpty() ? QStringLiteral("srt") : info.suffix();
  for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
    path = QDir(directory).filePath(QStringLiteral("%1-%2.%3").arg(base).arg(n).arg(ext));
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
    finishDownloadError(tr("Could not save the subtitle file."));
    return false;
  }
  refreshLocal();
  if (!player || !player->addSubtitleFile(path, asSecondary)) {
    finishDownloadError(tr("The subtitle was saved but could not be loaded into the player."));
    return false;
  }
  downloadStatus_ = QStringLiteral("done");
  downloadError_.clear();
  downloadingIndex_ = -1;
  downloadingSecondary_ = false;
  emit downloadChanged();
  emit notice(asSecondary ? tr("Downloaded and loaded as the second subtitle: %1").arg(clean)
                          : tr("Downloaded and loaded: %1").arg(clean));
  return true;
}

void SubtitleBridge::finishDownloadError(const QString& error) {
  downloadStatus_ = QStringLiteral("error");
  downloadError_ = error;
  downloadingIndex_ = -1;
  downloadingSecondary_ = false;
  emit downloadChanged();
  emit notice(error);
}
