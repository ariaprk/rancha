#pragma once
// GAME RUNNER (R10e): starts a game with its start options (core/game_options.h). It runs the command before the
// game first (and waits for it), starts the game detached, then watches it: once it has closed, the command after the
// game runs and a minimized Rancha comes back. "Close" quits Rancha once the game has started.
// The game is watched by its process id, so a launcher that starts the real game and closes at once counts as
// closed early. Only programs Rancha starts itself are watched; a file or link the system opens is not.
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWindow>

#include <string>
#include <vector>

#include "rancha/game_options.h"
#include "rancha/wine.h"

class GameRunner : public QObject {
  Q_OBJECT

 public:
  struct Job {
    std::string name;          // the game's name (tray menu, "the game has closed" notification); "" = the program
    std::string itemId;        // the library item this start belongs to ("" = none): lets the UI stop it
    rancha::GameStart start;   // from applyGameOptions
    rancha::EnvVars extraEnv;  // added to Rancha's own environment (the game's and the Wine launch's variables)
    std::string failText;      // shown when the program cannot be started ("" = a plain text)
    // Wine/Proton games: the program's output goes to this file (replaced at each start), after the header lines
    // (the system info and the launch command). "" = the output is not kept.
    std::string logPath;
    std::vector<std::string> logHeader;
    bool logHeaderWritten = false;  // the header is already at the top of the log (written before the setup step)
    // Run before everything else (the winetricks verbs the prefix still lacks): the command and its arguments, and
    // its own variables. The rest of the job follows once it has finished, also when it failed. Empty = none.
    std::vector<std::string> setup;
    rancha::EnvVars setupEnv;
    std::string setupName;  // shown when it fails ("winetricks")
  };

  static GameRunner& instance();

  /// "" = started, or it will start once the command before it is done (a later failure is sent as failed()).
  std::string run(Job job);
  /// Stops a running watched game of this library item (SIGTERM to its process group, then SIGKILL after a while
  /// on Linux; on Windows its windows get WM_CLOSE first, then TerminateProcess after 3 seconds). True when a
  /// watched game of that item was found.
  bool stopItem(const std::string& itemId);

 signals:
  void failed(const QString& message);
  /// A watched game has started (after the command before it) or has closed.
  void gameStarted(const QString& name);
  void gameFinished(const QString& name);
  /// The same events for the library item the game belongs to ("" jobs send nothing).
  void itemStarted(const QString& itemId);
  void itemFinished(const QString& itemId);

 private:
  explicit GameRunner(QObject* parent);

  struct Watch {
    qint64 pid = 0;
    void* handle = nullptr;  // Windows: the process handle
    std::string name;        // shown in the tray menu and the closed notification
    std::string itemId;      // the library item this watch belongs to
    std::vector<std::string> after;
    std::string cwd;
    rancha::EnvVars env;
    bool minimized = false;
    bool trayHidden = false;
    // Steam links (steam://rungameid/<id>) are opened by Steam, not by Rancha: the game process belongs to the
    // Steam client. It is found by its Steam app id in /proc (Linux) or its executable under the install folder
    // (Windows), so Close can stop the game without stopping Steam itself.
    bool external = false;
    std::string steamAppId;
    std::string steamInstallPath;
    qint64 externalStartedAt = 0;  // when Rancha asked Steam to start it
    bool externalSeen = false;     // the game process has been seen at least once
    bool externalStopping = false; // the user pressed Close before the game appeared
  };

  std::string startGame(const Job& job);
  std::string startNormal(const Job& job, qint64* pid);
  std::string startElevated(const Job& job, void** handle, qint64* pid);
  void whileRunning(const Job& job, qint64 pid, void* handle);
  bool minimizeWindow();
  void poll();
  void restoreWindow();

  std::vector<Watch> watches_;
  QTimer timer_;
  QPointer<QWindow> window_;
  QWindow::Visibility savedVisibility_ = QWindow::Windowed;
  int minimizedGames_ = 0;
  int trayGames_ = 0;
};
