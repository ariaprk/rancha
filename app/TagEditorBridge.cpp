// Tag editor (R11), see TagEditorBridge.h.
#include "TagEditorBridge.h"

#include <QDateTime>
#include <QFile>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <memory>
#include <string>

#include "rancha/cover_search.h"
#include "rancha/music_tags.h"
#include "rancha/tag_lookup.h"

namespace {

constexpr qint64 kMaxPicture = 15LL * 1024 * 1024;
constexpr qint64 kMaxJson = 4LL * 1024 * 1024;

QString q(const std::string& s) { return QString::fromStdString(s); }

const char* const kTextFields[] = {"title", "artist", "album", "albumArtist", "genre", "comment"};
const char* const kNumberFields[] = {"year", "track", "trackTotal", "disc", "discTotal"};

std::string* textField(rancha::MusicTags& t, const QString& key) {
  if (key == QLatin1String("title")) return &t.title;
  if (key == QLatin1String("artist")) return &t.artist;
  if (key == QLatin1String("album")) return &t.album;
  if (key == QLatin1String("albumArtist")) return &t.albumArtist;
  if (key == QLatin1String("genre")) return &t.genre;
  if (key == QLatin1String("comment")) return &t.comment;
  return nullptr;
}

int* numberField(rancha::MusicTags& t, const QString& key) {
  if (key == QLatin1String("year")) return &t.year;
  if (key == QLatin1String("track")) return &t.track;
  if (key == QLatin1String("trackTotal")) return &t.trackTotal;
  if (key == QLatin1String("disc")) return &t.disc;
  if (key == QLatin1String("discTotal")) return &t.discTotal;
  return nullptr;
}

QString dataUrl(const QByteArray& bytes, const std::string& mime) {
  if (bytes.isEmpty() || mime.empty()) return {};
  return QStringLiteral("data:") + q(mime) + QStringLiteral(";base64,") + QString::fromLatin1(bytes.toBase64());
}

std::vector<unsigned char> toVector(const QByteArray& bytes) {
  return std::vector<unsigned char>(bytes.begin(), bytes.end());
}

QString localFile(const QString& pathOrUrl) {
  const QUrl url(pathOrUrl);
  if (url.isLocalFile()) return url.toLocalFile();
  return pathOrUrl;
}

}  // namespace

TagEditorBridge::TagEditorBridge(QObject* parent) : QObject(parent), net_(new QNetworkAccessManager(this)) {}

QVariantMap TagEditorBridge::read(const QString& path) const {
  const rancha::MusicInfo info = rancha::readMusicInfo(path.toStdString());
  const rancha::MusicTags& t = info.tags;
  return {{"ok", info.ok},
          {"format", q(info.format)},
          {"title", q(t.title)},
          {"artist", q(t.artist)},
          {"album", q(t.album)},
          {"albumArtist", q(t.albumArtist)},
          {"genre", q(t.genre)},
          {"comment", q(t.comment)},
          {"year", t.year},
          {"track", t.track},
          {"trackTotal", t.trackTotal},
          {"disc", t.disc},
          {"discTotal", t.discTotal},
          {"durationMs", static_cast<double>(info.durationMs)},
          {"bitrateKbps", info.bitrateKbps},
          {"sampleRate", info.sampleRate},
          {"channels", info.channels},
          {"hasCover", info.hasCover},
          {"hasLyrics", !t.lyrics.empty()}};
}

QVariantMap TagEditorBridge::readCommon(const QStringList& paths) const {
  QVariantMap out;
  QStringList mixed;
  bool first = true;
  bool allOk = true;
  for (const QString& path : paths) {
    const QVariantMap one = read(path);
    allOk = allOk && one.value(QStringLiteral("ok")).toBool();
    if (first) {
      out = one;
      first = false;
      continue;
    }
    for (const char* key : kTextFields) {
      const QString k = QLatin1String(key);
      if (!mixed.contains(k) && out.value(k) != one.value(k)) mixed << k;
    }
    for (const char* key : kNumberFields) {
      const QString k = QLatin1String(key);
      if (!mixed.contains(k) && out.value(k) != one.value(k)) mixed << k;
    }
    if (!mixed.contains(QStringLiteral("cover")) && out.value(QStringLiteral("hasCover")) != one.value(QStringLiteral("hasCover")))
      mixed << QStringLiteral("cover");
  }
  for (const QString& k : mixed) {
    if (k == QLatin1String("cover")) continue;
    out[k] = out.value(k).typeId() == QMetaType::QString ? QVariant(QString()) : QVariant(0);
  }
  out[QStringLiteral("ok")] = allOk && !paths.isEmpty();
  out[QStringLiteral("count")] = static_cast<int>(paths.size());
  out[QStringLiteral("mixed")] = mixed;
  return out;
}

QStringList TagEditorBridge::writeSongs(const QStringList& paths, const QVariantMap& fields) {
  QStringList failed, changed;
  for (const QString& path : paths) {
    const std::string p = path.toStdString();
    const rancha::MusicInfo info = rancha::readMusicInfo(p);
    if (!info.ok) {
      failed << path;
      continue;
    }
    rancha::MusicTags tags = info.tags;  // keeps the lyrics and every field not in `fields`
    for (auto it = fields.begin(); it != fields.end(); ++it) {
      if (std::string* s = textField(tags, it.key())) {
        *s = it.value().toString().trimmed().toStdString();
      } else if (int* n = numberField(tags, it.key())) {
        bool ok = false;
        const int v = it.value().toString().trimmed().toInt(&ok);
        *n = ok && v > 0 ? v : 0;
      }
    }
    if (rancha::writeMusicTags(p, tags))
      changed << path;
    else
      failed << path;
  }
  if (!changed.isEmpty()) emit songsChanged(changed);
  return failed;
}

void TagEditorBridge::get(const QString& url, bool picture, Done done) {
  QNetworkRequest request{QUrl(url)};
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Rancha"));
  request.setTransferTimeout(picture ? 30000 : 15000);
  // Every redirect is checked: pictures must stay on the Cover Art Archive hosts.
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  request.setMaximumRedirectsAllowed(5);
  if (!picture) request.setRawHeader("Accept", "application/json");
  QNetworkReply* reply = net_->get(request);
  const qint64 limit = picture ? kMaxPicture : kMaxJson;
  connect(reply, &QNetworkReply::redirected, reply, [reply, picture](const QUrl& to) {
    const std::string s = to.toString(QUrl::FullyEncoded).toStdString();
    const bool ok = picture ? rancha::isCoverHost(s) : rancha::isTagHost(s);  // MusicBrainz or iTunes
    if (ok)
      emit reply->redirectAllowed();
    else
      reply->abort();
  });
  connect(reply, &QNetworkReply::downloadProgress, reply, [reply, limit](qint64 received, qint64 total) {
    if (received > limit || total > limit) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [reply, limit, done = std::move(done)] {
    reply->deleteLater();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() == QNetworkReply::OperationCanceledError) {
      done({}, tr("The download was stopped (too big, or sent to another site)."));
      return;
    }
    if (reply->error() != QNetworkReply::NoError) {
      if (code == 404)
        done({}, tr("This release has no cover picture."));
      else if (code == 503 || code == 429)
        done({}, tr("The server is busy right now. Try again in a moment."));
      else
        done({}, reply->errorString());
      return;
    }
    const QByteArray body = reply->readAll();
    if (body.size() > limit) {
      done({}, tr("The picture is too big."));
      return;
    }
    done(body, {});
  });
}

int TagEditorBridge::searchCovers(const QString& artist, const QString& album, const QString& title) {
  const int ticket = ++ticket_;
  const QString url = q(rancha::coverSearchUrl(artist.toStdString(), album.toStdString(), title.toStdString()));
  if (url.isEmpty()) {
    QTimer::singleShot(0, this, [this, ticket] { emit searchDone(ticket, {}, tr("Type an album or a title first.")); });
    return ticket;
  }
  // MusicBrainz asks for at most one request per second.
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const qint64 at = std::max(now, lastSearchMs_ + 1100);
  lastSearchMs_ = at;
  QTimer::singleShot(static_cast<int>(at - now), this, [this, ticket, url] {
    get(url, false, [this, ticket](const QByteArray& body, const QString& error) {
      if (!error.isEmpty()) {
        emit searchDone(ticket, {}, error);
        return;
      }
      QVariantList out;
      for (const auto& c : rancha::parseCoverSearch(body.toStdString()))
        out << QVariantMap{{"releaseId", q(c.releaseId)}, {"title", q(c.title)},     {"artist", q(c.artist)},
                           {"date", q(c.date)},           {"country", q(c.country)}, {"thumbUrl", q(c.thumbUrl)},
                           {"imageUrl", q(c.imageUrl)},   {"fullUrl", q(c.fullUrl)}};
      emit searchDone(ticket, out, out.isEmpty() ? tr("No cover found for this title and artist.") : QString());
    });
  });
  return ticket;
}

namespace {

QVariantMap tagMap(const rancha::TagCandidate& c) {
  return {{"source", q(c.source)},           {"title", q(c.title)},   {"artist", q(c.artist)},
          {"album", q(c.album)},             {"albumArtist", q(c.albumArtist)},
          {"genre", q(c.genre)},             {"year", c.year},        {"track", c.track},
          {"trackTotal", c.trackTotal},      {"disc", c.disc},        {"discTotal", c.discTotal},
          {"coverUrl", q(c.coverUrl)},      {"thumbUrl", q(c.thumbUrl)}};
}

}  // namespace

int TagEditorBridge::searchTags(const QString& artist, const QString& album, const QString& title) {
  const int ticket = ++ticket_;
  const QString mbUrl = q(rancha::musicBrainzTagUrl(artist.toStdString(), album.toStdString(), title.toStdString()));
  const QString itUrl = q(rancha::itunesTagUrl(artist.toStdString(), title.toStdString()));
  if (mbUrl.isEmpty() || itUrl.isEmpty()) {
    QTimer::singleShot(0, this, [this, ticket] { emit tagsFound(ticket, {}, tr("Type a title first.")); });
    return ticket;
  }
  struct Pending {
    int left = 2;
    QVariantList itunes, musicBrainz;
    QStringList errors;
  };
  const auto state = std::make_shared<Pending>();
  const auto finish = [this, ticket, state] {
    if (--state->left > 0) return;
    QVariantList all = state->itunes;
    all += state->musicBrainz;
    QString error;
    if (all.isEmpty())
      error = state->errors.isEmpty() ? tr("No match found online for this title and artist.") : state->errors.join(QStringLiteral(" "));
    emit tagsFound(ticket, all, error);
  };
  get(itUrl, false, [state, finish](const QByteArray& body, const QString& error) {
    if (!error.isEmpty())
      state->errors << tr("iTunes: %1").arg(error);
    else
      for (const auto& c : rancha::parseItunesTags(body.toStdString())) state->itunes << tagMap(c);
    finish();
  });
  // MusicBrainz asks for at most one request per second (shared with the cover search).
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const qint64 at = std::max(now, lastSearchMs_ + 1100);
  lastSearchMs_ = at;
  QTimer::singleShot(static_cast<int>(at - now), this, [this, mbUrl, state, finish] {
    get(mbUrl, false, [state, finish](const QByteArray& body, const QString& error) {
      if (!error.isEmpty())
        state->errors << tr("MusicBrainz: %1").arg(error);
      else
        for (const auto& c : rancha::parseMusicBrainzTags(body.toStdString())) state->musicBrainz << tagMap(c);
      finish();
    });
  });
  return ticket;
}

int TagEditorBridge::downloadCover(const QString& url) {
  const int ticket = ++ticket_;
  if (!rancha::isCoverHost(url.toStdString())) {
    QTimer::singleShot(0, this, [this, ticket, url] {
      emit coverDownloaded(ticket, url, {}, 0, 0, tr("Pictures can only come from the Cover Art Archive."));
    });
    return ticket;
  }
  if (downloads_.contains(url)) {
    const QByteArray bytes = downloads_.value(url);
    QTimer::singleShot(0, this, [this, ticket, url, bytes] {
      const QImage image = QImage::fromData(bytes);
      emit coverDownloaded(ticket, url, dataUrl(bytes, rancha::imageMimeType(toVector(bytes))), image.width(),
                           image.height(), {});
    });
    return ticket;
  }
  get(url, true, [this, ticket, url](const QByteArray& body, const QString& error) {
    if (!error.isEmpty()) {
      emit coverDownloaded(ticket, url, {}, 0, 0, error);
      return;
    }
    const std::string mime = rancha::imageMimeType(toVector(body));
    const QImage image = QImage::fromData(body);
    if (mime.empty() || image.isNull()) {
      emit coverDownloaded(ticket, url, {}, 0, 0, tr("The reply was not a picture."));
      return;
    }
    downloads_.insert(url, body);
    emit coverDownloaded(ticket, url, dataUrl(body, mime), image.width(), image.height(), {});
  });
  return ticket;
}

QStringList TagEditorBridge::writeCover(const QStringList& paths, const std::vector<unsigned char>& data) {
  rancha::MusicCover cover;
  cover.data = data;
  cover.mimeType = data.empty() ? std::string() : rancha::imageMimeType(data);
  QStringList failed, changed;
  if (!data.empty() && cover.mimeType.empty()) return paths;  // not a JPEG, PNG or WebP picture
  for (const QString& path : paths) {
    if (rancha::writeMusicCover(path.toStdString(), cover))
      changed << path;
    else
      failed << path;
  }
  if (!changed.isEmpty()) emit songsChanged(changed);
  return failed;
}

QStringList TagEditorBridge::applyCover(const QStringList& paths, const QString& downloadedUrl) {
  if (!downloads_.contains(downloadedUrl)) return paths;
  return writeCover(paths, toVector(downloads_.value(downloadedUrl)));
}

QStringList TagEditorBridge::applyCoverFile(const QStringList& paths, const QString& imageFile) {
  QFile file(localFile(imageFile));
  if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxPicture || file.size() <= 0) return paths;
  const QByteArray bytes = file.readAll();
  if (QImage::fromData(bytes).isNull()) return paths;
  return writeCover(paths, toVector(bytes));
}

QStringList TagEditorBridge::removeCover(const QStringList& paths) { return writeCover(paths, {}); }

QString TagEditorBridge::coverDataUrl(const QString& path) const {
  const rancha::MusicCover cover = rancha::readMusicCover(path.toStdString());
  if (cover.data.empty()) return {};
  const QByteArray bytes(reinterpret_cast<const char*>(cover.data.data()), static_cast<qsizetype>(cover.data.size()));
  std::string mime = cover.mimeType.empty() ? rancha::imageMimeType(cover.data) : cover.mimeType;
  if (mime.empty()) mime = "image/jpeg";
  return dataUrl(bytes, mime);
}

void TagEditorBridge::clearDownloads() { downloads_.clear(); }
