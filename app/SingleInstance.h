#pragma once
// ONE RANCHA PER USER SESSION (Windows and Linux).
// A second launch (the desktop shortcut, Start menu, or running the AppImage again) asks the
// already-running Rancha to bring its window forward and exits, instead of opening another
// window and another tray icon.
#include <QLocalServer>
#include <QObject>
#include <QString>

class SingleInstance : public QObject {
  Q_OBJECT

 public:
  enum class Result {
    Primary,           // This process owns the single-instance socket and should keep starting.
    SignaledExisting,  // Rancha is already running; it was asked to show its window. Exit now.
  };

  explicit SingleInstance(QObject* parent = nullptr);
  ~SingleInstance() override;

  /// Becomes the primary instance, or asks the existing one to show its window.
  Result start();

  /// Closes the socket without removing a socket another process may have taken over. Used right
  /// before a restart launches a new copy (Settings > Size, update restart) so the new copy can
  /// become primary.
  void release();

  /// Static helpers for bridges that restart the app.
  static SingleInstance* instance();
  static void releaseForHandoff();
  static bool reclaimAfterFailedHandoff();

 signals:
  void activationRequested();

 private:
  void onNewConnection();
  bool listenHere();
  static QString serverName();
  static bool notifyExisting(const QString& name);

  QLocalServer server_;
  bool holding_ = false;
  bool connected_ = false;
};
