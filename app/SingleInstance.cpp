#include "SingleInstance.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QLocalSocket>
#include <QStandardPaths>

#if defined(Q_OS_UNIX)
#include <unistd.h>
#endif

namespace {
SingleInstance* g_instance = nullptr;
}  // namespace

SingleInstance::SingleInstance(QObject* parent) : QObject(parent) { g_instance = this; }

SingleInstance::~SingleInstance() {
  release();
  if (g_instance == this) g_instance = nullptr;
}

SingleInstance* SingleInstance::instance() { return g_instance; }

QString SingleInstance::serverName() {
#if defined(Q_OS_UNIX)
  const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  if (!runtime.isEmpty()) return QDir(runtime).filePath(QStringLiteral("rancha-single-instance.sock"));
  return QDir(QDir::tempPath()).filePath(QStringLiteral("rancha-single-instance-%1.sock").arg(static_cast<qulonglong>(::getuid())));
#else
  // Windows named pipe: one per user, with a hash so names with spaces or non-ASCII characters are safe.
  QString user = qEnvironmentVariable("USERNAME");
  if (user.isEmpty()) user = qEnvironmentVariable("USER");
  if (user.isEmpty()) user = QDir::homePath();
  const QString key =
      QString::fromLatin1(QCryptographicHash::hash(user.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
  return QStringLiteral("rancha-single-instance-") + key;
#endif
}

bool SingleInstance::notifyExisting(const QString& name) {
  QLocalSocket socket;
  socket.connectToServer(name);
  if (!socket.waitForConnected(300)) return false;
  socket.write("show\n");
  socket.flush();
  socket.waitForBytesWritten(300);
  socket.disconnectFromServer();
  if (socket.state() != QLocalSocket::UnconnectedState) socket.waitForDisconnected(200);
  return true;
}

bool SingleInstance::listenHere() {
  server_.setSocketOptions(QLocalServer::UserAccessOption);
  if (!server_.listen(serverName())) return false;
  if (!connected_) {
    connect(&server_, &QLocalServer::newConnection, this, &SingleInstance::onNewConnection, Qt::UniqueConnection);
    connected_ = true;
  }
  holding_ = true;
  g_instance = this;
  return true;
}

SingleInstance::Result SingleInstance::start() {
  if (holding_) return Result::Primary;
  const QString name = serverName();
  if (notifyExisting(name)) return Result::SignaledExisting;
  QLocalServer::removeServer(name);  // stale file after a crash
  if (!listenHere()) {
    // Another start may have won the race between the connect attempt and listen().
    if (notifyExisting(name)) return Result::SignaledExisting;
    qWarning("Rancha: single-instance socket could not be opened: %s", qPrintable(server_.errorString()));
  }
  return Result::Primary;
}

void SingleInstance::release() {
  if (!holding_) return;
  server_.close();
  QLocalServer::removeServer(serverName());
  holding_ = false;
}

void SingleInstance::releaseForHandoff() {
  if (g_instance) g_instance->release();
}

bool SingleInstance::reclaimAfterFailedHandoff() {
  if (!g_instance) return true;
  if (g_instance->holding_) return true;
  if (g_instance->listenHere()) return true;
  qWarning("Rancha: single-instance socket could not be reopened: %s", qPrintable(g_instance->server_.errorString()));
  return false;
}

void SingleInstance::onNewConnection() {
  while (QLocalSocket* socket = server_.nextPendingConnection()) {
    socket->readAll();
    socket->disconnectFromServer();
    socket->deleteLater();
    emit activationRequested();
  }
}
