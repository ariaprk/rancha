#include "OnlineArtBridge.h"

#include <QBuffer>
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
#include "rancha/settings.h"

namespace online = rancha::online;

namespace {

// The texts of ART_PROVIDERS in src/shared/online.ts (the core keeps only ids and names).
QString aboutOf(online::Provider provider) {
  switch (provider) {
    case online::Provider::SteamGridDb: return QStringLiteral("Games: covers and wallpapers");
    case online::Provider::Tmdb: return QStringLiteral("Movies and series: posters and backdrops");
    case online::Provider::AniList: return QStringLiteral("Anime and manga: covers and banners (no key needed)");
    case online::Provider::TvMaze: return QStringLiteral("TV series: posters and backgrounds (no key needed)");
  }
  return {};
}

QStringList signupOf(online::Provider provider) {
  switch (provider) {
    case online::Provider::SteamGridDb:
      return {QStringLiteral("Make a free account at steamgriddb.com and sign in."),
              QStringLiteral("Open your preferences and go to the API section; copy your key."),
              QStringLiteral("Paste it in this app: Settings, Online covers.")};
    case online::Provider::Tmdb:
      return {QStringLiteral("Make a free account at themoviedb.org and sign in."),
              QStringLiteral("Open Settings > API on the site and request an API key (personal use)."),
              QStringLiteral("Copy the \"API Key\" and paste it in this app: Settings, Online covers.")};
    default: return {};
  }
}

bool needsKey(online::Provider provider) {
  return provider == online::Provider::SteamGridDb || provider == online::Provider::Tmdb;
}

QString unreadable(online::Provider provider) {
  return QStringLiteral("%1 answered with something that could not be read.").arg(QString::fromUtf8(online::providerName(provider)));
}

}  // namespace

OnlineArtBridge::OnlineArtBridge(QObject* parent) : QObject(parent) {}

OnlineArtBridge::~OnlineArtBridge() {
  for (const QString& path : tempPictures_) QFile::remove(path);
}

std::string OnlineArtBridge::keyFor(online::Provider provider) const {
  const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
  if (!store) return {};
  const rancha::Settings& settings = store->get();
  if (provider == online::Provider::SteamGridDb) return settings.steamGridDbKey;
  if (provider == online::Provider::Tmdb) return settings.tmdbKey;
  return {};
}

void OnlineArtBridge::later(std::function<void()> fn) {
  QMetaObject::invokeMethod(this, std::move(fn), Qt::QueuedConnection);
}

QVariantList OnlineArtBridge::providers(const QString& itemKind) const {
  QVariantList list;
  for (const online::Provider provider : online::recommendedProviders(itemKind.toStdString())) {
    list << QVariantMap{{QStringLiteral("id"), QString::fromUtf8(online::providerId(provider))},
                        {QStringLiteral("name"), QString::fromUtf8(online::providerName(provider))},
                        {QStringLiteral("about"), aboutOf(provider)},
                        {QStringLiteral("needsKey"), needsKey(provider)},
                        {QStringLiteral("hasKey"), !needsKey(provider) || !keyFor(provider).empty()},
                        {QStringLiteral("signup"), signupOf(provider)}};
  }
  return list;
}

void OnlineArtBridge::sendJson(online::Provider provider, const online::Request& request, JsonDone done) {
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
  connect(reply, &QNetworkReply::finished, this, [reply, provider, done = std::move(done)] {
    reply->deleteLater();
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (!status.isValid()) {  // no answer at all: offline, timed out, name not found...
      done({}, QString::fromStdString(online::unreachableError(provider)));
      return;
    }
    const std::string statusMessage = online::statusError(provider, status.toInt());
    if (!statusMessage.empty()) {
      done({}, QString::fromStdString(statusMessage));
      return;
    }
    const QByteArray bytes = reply->readAll();
    const nlohmann::json body = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
    if (body.is_discarded()) {
      done({}, unreadable(provider));
      return;
    }
    done(body, {});
  });
}

int OnlineArtBridge::search(const QString& providerId, const QString& term) {
  const int ticket = ++nextTicket_;
  const auto fail = [this, ticket](const QString& error) {
    later([this, ticket, error] { emit searchDone(ticket, {}, error); });
  };
  const auto provider = online::providerFromId(providerId.toStdString());
  if (!provider) {
    fail(QStringLiteral("Unknown picture database."));
    return ticket;
  }
  const std::string clean = online::cleanTerm(term.toStdString());
  if (clean.empty()) {  // nothing to search: no request is made
    fail({});
    return ticket;
  }
  online::Request request;
  try {
    request = online::searchRequest(*provider, clean, keyFor(*provider));
  } catch (const std::exception& error) {
    fail(QString::fromUtf8(error.what()));
    return ticket;
  }
  const online::Provider p = *provider;
  sendJson(p, request, [this, ticket, p](const nlohmann::json& body, const QString& error) {
    if (!error.isEmpty()) {
      emit searchDone(ticket, {}, error);
      return;
    }
    QVariantList games;
    try {
      for (const online::ArtGame& game : online::parseSearch(p, body))
        games << QVariantMap{{QStringLiteral("id"), QString::fromStdString(game.id)},
                             {QStringLiteral("name"), QString::fromStdString(game.name)},
                             {QStringLiteral("year"), game.year.value_or(0)},
                             {QStringLiteral("note"), QString::fromStdString(game.note)}};
    } catch (const std::exception&) {
      emit searchDone(ticket, {}, unreadable(p));
      return;
    }
    emit searchDone(ticket, games, {});
  });
  return ticket;
}

int OnlineArtBridge::listImages(const QString& providerId, const QString& id, const QString& kindId) {
  const int ticket = ++nextTicket_;
  const auto fail = [this, ticket](const QString& error) {
    later([this, ticket, error] { emit imagesDone(ticket, {}, error); });
  };
  const auto provider = online::providerFromId(providerId.toStdString());
  const auto kind = online::artKindFromId(kindId.toStdString());
  if (!provider || !kind) {
    fail(QStringLiteral("Unknown picture database."));
    return ticket;
  }
  online::Request request;
  try {
    request = online::imagesRequest(*provider, id.toStdString(), *kind, keyFor(*provider));
  } catch (const std::exception& error) {
    fail(QString::fromUtf8(error.what()));
    return ticket;
  }
  const online::Provider p = *provider;
  const online::ArtKind k = *kind;
  sendJson(p, request, [this, ticket, p, k](const nlohmann::json& body, const QString& error) {
    if (!error.isEmpty()) {
      emit imagesDone(ticket, {}, error);
      return;
    }
    QVariantList images;
    try {
      for (const online::ArtImage& image : online::parseImages(p, k, body))
        images << QVariantMap{{QStringLiteral("id"), QString::fromStdString(image.id)},
                              {QStringLiteral("thumb"), QString::fromStdString(image.thumb)},
                              {QStringLiteral("url"), QString::fromStdString(image.url)},
                              {QStringLiteral("width"), image.width},
                              {QStringLiteral("height"), image.height},
                              {QStringLiteral("style"), QString::fromStdString(image.style)}};
    } catch (const std::exception&) {
      emit imagesDone(ticket, {}, unreadable(p));
      return;
    }
    emit imagesDone(ticket, images, {});
  });
  return ticket;
}

int OnlineArtBridge::download(const QString& providerId, const QString& url, const QString& fallbackUrl) {
  const int ticket = ++nextTicket_;
  const auto fail = [this, ticket](const QString& error) {
    later([this, ticket, error] { emit downloadDone(ticket, {}, error); });
  };
  const auto provider = online::providerFromId(providerId.toStdString());
  if (!provider) {
    fail(QStringLiteral("Unknown picture database."));
    return ticket;
  }
  const online::Provider p = *provider;
  if (!online::downloadAllowed(p, url.toStdString())) {
    fail(QStringLiteral("That picture address is not allowed."));
    return ticket;
  }

  // The full picture first, then (when it differs) the smaller preview picture the dialog already loaded,
  // as a fallback for hosts that stall on the big file.
  QStringList candidates;
  candidates << url;
  if (!fallbackUrl.isEmpty() && fallbackUrl != url && online::downloadAllowed(p, fallbackUrl.toStdString()))
    candidates << fallbackUrl;

  // One quick retry after a network failure: connections to some picture hosts are flaky and a second try often
  // works. A timeout goes straight to the next candidate instead of waiting the same long timeout again.
  const auto attempt = std::make_shared<std::function<void(int, int)>>();
  *attempt = [this, p, candidates, ticket, attempt](int index, int triesLeft) {
    const QString current = candidates.at(index);
    QNetworkRequest net{QUrl(current)};
    net.setTransferTimeout(online::kPictureTimeoutMs);
    net.setRawHeader("User-Agent", "Rancha");
    net.setRawHeader("Accept", "image/*,*/*;q=0.8");
    // A redirect is followed only to a host that is allowed too (fetch would follow any).
    net.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    QNetworkReply* reply = network_.get(net);

    struct State {
      bool blocked = false;
      bool tooBig = false;
    };
    const auto state = std::make_shared<State>();
    connect(reply, &QNetworkReply::redirected, reply, [reply, p, state](const QUrl& next) {
      if (online::downloadAllowed(p, next.toString().toStdString())) {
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
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, ticket, state, index, triesLeft, attempt, candidates] {
      const QString networkError = reply->errorString().trimmed();
      const bool timedOut = reply->error() == QNetworkReply::TimeoutError;
      const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
      reply->deleteLater();

      // `retrySame` is only for a short network failure (no HTTP answer, not a timeout); an HTTP error or a
      // timeout moves on to the fallback picture at once.
      const auto retryOrFinish = [this, ticket, index, triesLeft, attempt, candidates, timedOut](const QString& message,
                                                                                               bool retrySame) {
        if (retrySame && triesLeft > 1) {
          QTimer::singleShot(800, this, [attempt, index, triesLeft] { (*attempt)(index, triesLeft - 1); });
          return;
        }
        if (index + 1 < candidates.size()) {
          (*attempt)(index + 1, 2);
          return;
        }
        emit downloadDone(ticket, {}, message);
      };

      if (state->blocked) return retryOrFinish(QStringLiteral("That picture address is not allowed."), false);
      if (state->tooBig) return retryOrFinish(QStringLiteral("The picture is empty or too large."), false);
      if (!status.isValid()) {
        const QString detail = networkError;
        return retryOrFinish(detail.isEmpty() ? QStringLiteral("Could not download the picture.")
                                              : QStringLiteral("Could not download the picture: %1.").arg(detail),
                             !timedOut);
      }
      const int code = status.toInt();
      if (code < 200 || code > 299)
        return retryOrFinish(QStringLiteral("Could not download the picture (%1).").arg(code), false);
      QByteArray bytes = reply->readAll();
      if (bytes.isEmpty() || bytes.size() > static_cast<qsizetype>(online::kMaxArtBytes))
        return retryOrFinish(QStringLiteral("The picture is empty or too large."), false);

      QBuffer buffer(&bytes);
      buffer.open(QIODevice::ReadOnly);
      QImageReader reader(&buffer);
      const QByteArray format = reader.format();
      if (format.isEmpty() || reader.read().isNull())
        return retryOrFinish(QStringLiteral("The downloaded picture could not be read."), false);
      buffer.close();

      const QString path = QDir::temp().filePath(QStringLiteral("rancha-online-%1.%2")
                                                     .arg(QUuid::createUuid().toString(QUuid::WithoutBraces),
                                                          QString::fromLatin1(format)));
      QFile file(path);
      if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        file.close();
        QFile::remove(path);
        return retryOrFinish(QStringLiteral("The downloaded picture could not be stored."), false);
      }
      file.close();
      tempPictures_ << path;
      emit downloadDone(ticket, QUrl::fromLocalFile(path).toString(), {});
    });
  };
  (*attempt)(0, 2);
  return ticket;
}
