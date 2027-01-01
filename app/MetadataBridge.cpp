#include "MetadataBridge.h"

#include <QBuffer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <memory>
#include <nlohmann/json.hpp>

#include "SettingsAccess.h"
#include "rancha/online_art.h"
#include "rancha/settings.h"

namespace metadata = rancha::metadata;
namespace online = rancha::online;

namespace {

QString unreadable(metadata::Source source) {
  return QStringLiteral("%1 answered with something that could not be read.").arg(QString::fromUtf8(metadata::sourceName(source)));
}

QVariantList picturesOf(const std::vector<metadata::Artwork>& list) {
  QVariantList out;
  for (const metadata::Artwork& art : list)
    out << QVariantMap{{QStringLiteral("id"), QString::fromStdString(art.id)},
                       {QStringLiteral("thumb"), QString::fromStdString(art.thumb)},
                       {QStringLiteral("url"), QString::fromStdString(art.url)},
                       {QStringLiteral("width"), art.width},
                       {QStringLiteral("height"), art.height},
                       {QStringLiteral("style"), QString::fromStdString(art.style)}};
  return out;
}

}  // namespace

MetadataBridge::MetadataBridge(QObject* parent) : QObject(parent) {}

MetadataBridge::~MetadataBridge() {
  for (const QString& path : tempPictures_) QFile::remove(path);
}

std::string MetadataBridge::keyFor(metadata::Source source) const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  if (!store) return {};
  const rancha::Settings& settings = store->get();
  if (source == metadata::Source::SteamGridDb) return settings.steamGridDbKey;
  if (source == metadata::Source::Tmdb) return settings.tmdbKey;
  return {};
}

void MetadataBridge::later(std::function<void()> fn) {
  QMetaObject::invokeMethod(this, std::move(fn), Qt::QueuedConnection);
}

QVariantList MetadataBridge::sources(const QString& itemKind) const {
  QVariantList list;
  // A video / anime folder (a collection) uses the video sources for its automatic cover lookup.
  const std::string kind = itemKind == QLatin1String("collection") ? std::string("video") : itemKind.toStdString();
  for (const metadata::Source source : metadata::sourcesForKind(kind)) {
    const bool needsKey = metadata::sourceNeedsKey(source);
    list << QVariantMap{{QStringLiteral("id"), QString::fromUtf8(metadata::sourceId(source))},
                        {QStringLiteral("name"), QString::fromUtf8(metadata::sourceName(source))},
                        {QStringLiteral("needsKey"), needsKey},
                        {QStringLiteral("hasKey"), !needsKey || !keyFor(source).empty()}};
  }
  return list;
}

void MetadataBridge::sendJson(metadata::Source source, const metadata::Request& request, JsonDone done) {
  QNetworkRequest net{QUrl(QString::fromStdString(request.url))};
  net.setTransferTimeout(online::kTimeoutMs);
  net.setRawHeader("User-Agent", "Rancha");
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  bool hasAccept = false;
  for (const auto& [name, value] : request.headers) {
    if (QString::fromStdString(name).compare(QStringLiteral("Accept"), Qt::CaseInsensitive) == 0) hasAccept = true;
    net.setRawHeader(QByteArray::fromStdString(name), QByteArray::fromStdString(value));
  }
  if (!hasAccept) net.setRawHeader("Accept", "application/json");
  QNetworkReply* reply = request.method == "POST" ? network_.post(net, QByteArray::fromStdString(request.body))
                                                  : network_.get(net);
  connect(reply, &QNetworkReply::finished, this, [reply, source, done = std::move(done)] {
    reply->deleteLater();
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (!status.isValid()) {
      done({}, QString::fromStdString(metadata::unreachableError(source)));
      return;
    }
    const std::string statusMessage = metadata::statusError(source, status.toInt());
    if (!statusMessage.empty()) {
      done({}, QString::fromStdString(statusMessage));
      return;
    }
    const QByteArray bytes = reply->readAll();
    const nlohmann::json body = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
    if (body.is_discarded()) {
      done({}, unreadable(source));
      return;
    }
    done(body, {});
  });
}

int MetadataBridge::search(const QString& term, const QStringList& sourceIds, const QString& itemKind) {
  const int ticket = ++nextTicket_;
  const auto fail = [this, ticket](const QString& error) {
    later([this, ticket, error] { emit searchDone(ticket, {}, error); });
  };
  const std::string clean = online::cleanTerm(term.toStdString());
  if (clean.empty()) {
    fail({});
    return ticket;
  }
  // A video / anime folder uses the video sources for its automatic cover lookup (same as sources()).
  const std::string kind = itemKind == QLatin1String("collection") ? std::string("video") : itemKind.toStdString();

  struct State {
    int remaining = 0;
    QVariantList results;
    QString firstError;
    bool anySuccess = false;
    bool graceStarted = false;
    bool finished = false;
  };
  const auto state = std::make_shared<State>();
  std::vector<QPair<metadata::Source, metadata::Request>> ready;
  for (const QString& id : sourceIds) {
    const auto source = metadata::sourceFromId(id.toStdString());
    if (!source) continue;
    try {
      ready.emplace_back(*source, metadata::searchRequest(*source, clean, keyFor(*source), kind));
    } catch (const std::exception& error) {
      if (state->firstError.isEmpty()) state->firstError = QString::fromUtf8(error.what());
    }
  }
  if (ready.empty()) {
    fail(state->firstError.isEmpty() ? QStringLiteral("No metadata database is available for this kind of item.")
                                     : state->firstError);
    return ticket;
  }
  state->remaining = static_cast<int>(ready.size());

  const auto finish = [this, ticket, state] {
    if (state->finished) return;
    state->finished = true;
    if (state->anySuccess) emit searchDone(ticket, state->results, {});
    else emit searchDone(ticket, {}, state->firstError.isEmpty() ? QStringLiteral("No answer from the metadata databases.") : state->firstError);
  };
  const auto finishIfDone = [finish, state] {
    if (state->remaining > 0) return;
    finish();
  };

  for (const auto& [source, request] : ready) {
    sendJson(source, request, [this, ticket, source, state, finish, finishIfDone](const nlohmann::json& body, const QString& error) {
      if (state->finished) return;
      if (!error.isEmpty()) {
        if (state->firstError.isEmpty()) state->firstError = error;
      } else {
        try {
          for (const metadata::Candidate& candidate : metadata::parseSearch(source, body)) {
            state->results << QVariantMap{
                {QStringLiteral("source"), QString::fromUtf8(metadata::sourceId(candidate.source))},
                {QStringLiteral("sourceName"), QString::fromUtf8(metadata::sourceName(candidate.source))},
                {QStringLiteral("id"), QString::fromStdString(candidate.id)},
                {QStringLiteral("name"), QString::fromStdString(candidate.name)},
                {QStringLiteral("year"), candidate.year.value_or(0)},
                {QStringLiteral("note"), QString::fromStdString(candidate.note)},
                {QStringLiteral("thumb"), QString::fromStdString(candidate.thumb)}};
          }
          state->anySuccess = true;
        } catch (const std::exception&) {
          if (state->firstError.isEmpty()) state->firstError = unreadable(source);
        }
      }
      --state->remaining;
      // A blocked or very slow database (TVmaze often times out on restricted networks) must not hold the
      // answers that already arrived: once something has answered, give the rest only a short grace period.
      if (state->anySuccess && !state->graceStarted) {
        state->graceStarted = true;
        QTimer::singleShot(3500, this, [finish] { finish(); });
      }
      finishIfDone();
    });
  }
  return ticket;
}

int MetadataBridge::details(const QString& sourceId, const QString& id) {
  const int ticket = ++nextTicket_;
  const auto fail = [this, ticket](const QString& error) {
    later([this, ticket, error] { emit detailsDone(ticket, {}, error); });
  };
  const auto source = metadata::sourceFromId(sourceId.toStdString());
  if (!source) {
    fail(QStringLiteral("Unknown metadata database."));
    return ticket;
  }
  std::vector<metadata::Request> requests;
  try {
    requests = metadata::detailsRequests(*source, id.toStdString(), keyFor(*source));
  } catch (const std::exception& error) {
    fail(QString::fromUtf8(error.what()));
    return ticket;
  }
  if (requests.empty()) {
    fail(QStringLiteral("No details are available here."));
    return ticket;
  }

  struct State {
    int remaining = 0;
    std::vector<nlohmann::json> answers;
    QString firstError;
    bool anySuccess = false;
    bool primarySuccess = false;
    bool graceStarted = false;
    bool finished = false;
  };
  const auto state = std::make_shared<State>();
  state->remaining = static_cast<int>(requests.size());
  state->answers.resize(requests.size());

  const auto finish = [this, ticket, source, id, state] {
    if (state->finished) return;
    state->finished = true;
    if (!state->anySuccess) {
      emit detailsDone(ticket, {},
                       state->firstError.isEmpty() ? QString::fromStdString(metadata::unreachableError(*source))
                                                   : state->firstError);
      return;
    }
    metadata::Details details;
    try {
      details = metadata::parseDetails(*source, id.toStdString(), state->answers);
    } catch (const std::exception&) {
      emit detailsDone(ticket, {}, unreadable(*source));
      return;
    }
    QVariantList tags;
    for (const std::string& tag : details.tags) tags << QString::fromStdString(tag);
    const QVariantList covers = picturesOf(details.covers);
    const QVariantList wallpapers = picturesOf(details.wallpapers);
    if (details.title.empty() && details.description.empty() && tags.isEmpty() && covers.isEmpty() &&
        wallpapers.isEmpty()) {
      emit detailsDone(ticket, {}, QStringLiteral("No metadata was found for this title."));
      return;
    }
    emit detailsDone(ticket,
                     QVariantMap{{QStringLiteral("title"), QString::fromStdString(details.title)},
                                 {QStringLiteral("description"), QString::fromStdString(details.description)},
                                 {QStringLiteral("tags"), tags},
                                 {QStringLiteral("info"), QString::fromStdString(details.info)},
                                 {QStringLiteral("covers"), covers},
                                 {QStringLiteral("wallpapers"), wallpapers}},
                     {});
  };
  const auto finishIfDone = [finish, state] {
    if (state->remaining > 0) return;
    finish();
  };

  for (std::size_t i = 0; i < requests.size(); ++i) {
    sendJson(*source, requests[i],
             [this, i, state, finish, finishIfDone](const nlohmann::json& body, const QString& error) {
               if (state->finished) return;
               if (!error.isEmpty()) {
                 if (state->firstError.isEmpty()) state->firstError = error;
               } else {
                 state->answers[i] = body;
                 state->anySuccess = true;
                 if (i == 0) state->primarySuccess = true;
               }
               --state->remaining;
               // The main answer is enough to show the details; a slow secondary request (Kitsu genres...)
               // only gets a short grace period instead of holding the whole lookup (and the cover) back.
               if (state->primarySuccess && !state->graceStarted) {
                 state->graceStarted = true;
                 QTimer::singleShot(3000, this, [finish] { finish(); });
               }
               finishIfDone();
             });
  }
  return ticket;
}

int MetadataBridge::download(const QString& sourceId, const QString& url) {
  const int ticket = ++nextTicket_;
  const auto fail = [this, ticket](const QString& error) {
    later([this, ticket, error] { emit downloadDone(ticket, {}, error); });
  };
  const auto source = metadata::sourceFromId(sourceId.toStdString());
  if (!source) {
    fail(QStringLiteral("Unknown metadata database."));
    return ticket;
  }
  const metadata::Source s = *source;
  if (!metadata::downloadAllowed(s, url.toStdString())) {
    fail(QStringLiteral("That picture address is not allowed."));
    return ticket;
  }

  QNetworkRequest net{QUrl(url)};
  net.setTransferTimeout(online::kPictureTimeoutMs);
  net.setRawHeader("User-Agent", "Rancha");
  // A redirect is followed only to a host that is allowed too.
  net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  QNetworkReply* reply = network_.get(net);

  struct State {
    bool blocked = false;
    bool tooBig = false;
  };
  const auto state = std::make_shared<State>();
  connect(reply, &QNetworkReply::redirected, reply, [reply, s, state](const QUrl& next) {
    if (metadata::downloadAllowed(s, next.toString().toStdString())) {
      emit reply->redirectAllowed();
    } else {
      state->blocked = true;
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::downloadProgress, reply, [reply, state](qint64 received, qint64 total) {
    const auto limit = static_cast<qint64>(online::kMaxArtBytes);
    if (received > limit || total > limit) {
      state->tooBig = true;
      reply->abort();
    }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, ticket, state, url] {
    reply->deleteLater();
    const auto done = [this, ticket, url](const QString& file, const QString& error) {
      if (!error.isEmpty()) qWarning().noquote() << "Metadata picture download failed" << url << error;
      emit downloadDone(ticket, file, error);
    };
    if (state->blocked) return done({}, QStringLiteral("That picture address is not allowed."));
    if (state->tooBig) return done({}, QStringLiteral("The picture is empty or too large."));
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (!status.isValid())
      return done({}, QStringLiteral("Could not download the picture: %1").arg(reply->errorString()));
    const int code = status.toInt();
    if (code < 200 || code > 299) return done({}, QStringLiteral("Could not download the picture (%1).").arg(code));
    QByteArray bytes = reply->readAll();
    if (bytes.isEmpty() || bytes.size() > static_cast<qsizetype>(online::kMaxArtBytes))
      return done({}, QStringLiteral("The picture is empty or too large."));

    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    if (format.isEmpty() || reader.read().isNull()) return done({}, QStringLiteral("The downloaded picture could not be read."));
    buffer.close();

    const QString path = QDir::temp().filePath(QStringLiteral("rancha-metadata-%1.%2")
                                                   .arg(QUuid::createUuid().toString(QUuid::WithoutBraces),
                                                        QString::fromLatin1(format)));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
      file.close();
      QFile::remove(path);
      return done({}, QStringLiteral("The downloaded picture could not be stored."));
    }
    file.close();
    tempPictures_ << path;
    done(QUrl::fromLocalFile(path).toString(), {});
  });
  return ticket;
}
