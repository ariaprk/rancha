#include "GameRunner.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QUrl>

#include "TrayBridge.h"

#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <signal.h>
#include <sys/wait.h>
#endif

namespace {

QString q(const std::string& text) { return QString::fromStdString(text); }

QStringList qtArgs(const std::vector<std::string>& args, std::size_t from = 0) {
  QStringList out;
  for (std::size_t i = from; i < args.size(); ++i) out << q(args[i]);
  return out;
}

QProcessEnvironment environmentWith(const rancha::EnvVars& extra) {
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  for (const auto& [key, value] : extra) environment.insert(q(key), q(value));
  return environment;
}

#ifdef Q_OS_WIN
DWORD priorityClass(rancha::ProcessPriority priority) {
  switch (priority) {
    case rancha::ProcessPriority::High: return HIGH_PRIORITY_CLASS;
    case rancha::ProcessPriority::Low: return BELOW_NORMAL_PRIORITY_CLASS;
    case rancha::ProcessPriority::Normal: break;
  }
  return NORMAL_PRIORITY_CLASS;
}
#endif

}  // namespace

GameRunner& GameRunner::instance() {
  static GameRunner* runner = new GameRunner(QCoreApplication::instance());
  return *runner;
}

GameRunner::GameRunner(QObject* parent) : QObject(parent) {
  timer_.setInterval(2000);
  connect(&timer_, &QTimer::timeout, this, &GameRunner::poll);
}

std::string GameRunner::run(Job job) {
  if (job.start.plan.type == rancha::LaunchPlan::Type::Error) return job.start.plan.message;
  if (!job.setup.empty()) {
    // The setup step first (winetricks); a failure is told, and the game still starts, as it may run without it.
    auto* setup = new QProcess(this);
    setup->setProgram(q(job.setup.front()));
    setup->setArguments(qtArgs(job.setup, 1));
    setup->setProcessEnvironment(environmentWith(job.setupEnv));
    setup->setProcessChannelMode(QProcess::ForwardedChannels);
    const QString name = q(job.setupName.empty() ? job.setup.front() : job.setupName);
    Job rest = job;
    rest.setup.clear();
    rest.setupEnv.clear();
    connect(setup, &QProcess::finished, this, [this, setup, rest, name](int code, QProcess::ExitStatus status) {
      setup->deleteLater();
      if (status != QProcess::NormalExit || code != 0)
        emit failed(QStringLiteral("%1 did not finish cleanly (exit code %2); the game starts anyway.").arg(name).arg(code));
      const std::string error = run(rest);
      if (!error.empty()) emit failed(q(error));
    });
    connect(setup, &QProcess::errorOccurred, this, [this, setup, rest, name](QProcess::ProcessError error) {
      if (error != QProcess::FailedToStart) return;  // a crash still ends in finished()
      setup->deleteLater();
      emit failed(QStringLiteral("Could not run %1; the game starts without it.").arg(name));
      const std::string message = run(rest);
      if (!message.empty()) emit failed(q(message));
    });
    setup->start();
    return {};
  }
  if (job.start.before.empty()) return startGame(job);

  // The command before the game runs first; the game starts once it has finished, whatever its exit code.
  auto* process = new QProcess(this);
  process->setProgram(q(job.start.before.front()));
  process->setArguments(qtArgs(job.start.before, 1));
  if (!job.start.plan.cwd.empty()) process->setWorkingDirectory(q(job.start.plan.cwd));
  process->setProcessEnvironment(environmentWith(job.extraEnv));
  process->setProcessChannelMode(QProcess::ForwardedChannels);
  connect(process, &QProcess::finished, this, [this, process, job](int, QProcess::ExitStatus) {
    process->deleteLater();
    const std::string error = startGame(job);
    if (!error.empty()) emit failed(q(error));
  });
  connect(process, &QProcess::errorOccurred, this, [this, process, job](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) return;  // a crash still ends in finished()
    process->deleteLater();
    emit failed(QStringLiteral("Could not run the command before the game: %1").arg(q(job.start.before.front())));
  });
  process->start();
  return {};
}

std::string GameRunner::startGame(const Job& job) {
  const rancha::LaunchPlan& plan = job.start.plan;
  qint64 pid = 0;
  void* handle = nullptr;
  switch (plan.type) {
    case rancha::LaunchPlan::Type::Error: return plan.message;
    case rancha::LaunchPlan::Type::Open:
      if (!QDesktopServices::openUrl(QUrl::fromLocalFile(q(plan.path))))
        return "No program is set up to open this kind of file.";
      break;
    case rancha::LaunchPlan::Type::External:
      if (!QDesktopServices::openUrl(QUrl(q(plan.url)))) return "The link could not be opened.";
      break;
    case rancha::LaunchPlan::Type::Spawn: {
      const std::string error = job.start.runAsAdmin ? startElevated(job, &handle, &pid) : startNormal(job, &pid);
      if (!error.empty()) return error;
      break;
    }
  }
  whileRunning(job, pid, handle);
  return {};
}

std::string GameRunner::startNormal(const Job& job, qint64* pid) {
  const rancha::LaunchPlan& plan = job.start.plan;
  QProcess process;
  process.setProgram(q(plan.command));
  process.setArguments(qtArgs(plan.args));
  process.setWorkingDirectory(q(plan.cwd));
  process.setProcessEnvironment(environmentWith(job.extraEnv));
  if (!job.logPath.empty()) {
    // The header first (replacing the last start's log), then the game's stdout and stderr after it.
    const QString path = q(job.logPath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile log(path);
    if (log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
      for (const std::string& line : job.logHeader) log.write(QByteArray::fromStdString(line + "\n"));
      log.write("----\n");
      log.close();
      process.setStandardOutputFile(path, QIODevice::Append);
      process.setStandardErrorFile(path, QIODevice::Append);
    }
  }
  if (!process.startDetached(pid)) return job.failText.empty() ? "The program could not be started." : job.failText;
#ifdef Q_OS_WIN
  if (job.start.priority != rancha::ProcessPriority::Normal && *pid > 0) {
    if (HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, static_cast<DWORD>(*pid))) {
      SetPriorityClass(h, priorityClass(job.start.priority));
      CloseHandle(h);
    }
  }
#endif
  return {};
}

// Windows asks through UAC. The elevated game gets Windows' own environment, not the extra variables.
std::string GameRunner::startElevated(const Job& job, void** handle, qint64* pid) {
#ifdef Q_OS_WIN
  const rancha::LaunchPlan& plan = job.start.plan;
  const std::wstring file = q(plan.command).toStdWString();
  const std::wstring params = q(rancha::windowsCommandLine(plan.args)).toStdWString();
  const std::wstring dir = q(plan.cwd).toStdWString();
  SHELLEXECUTEINFOW info{};
  info.cbSize = sizeof(info);
  info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
  info.lpVerb = L"runas";
  info.lpFile = file.c_str();
  info.lpParameters = params.empty() ? nullptr : params.c_str();
  info.lpDirectory = dir.empty() ? nullptr : dir.c_str();
  info.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&info)) {
    if (GetLastError() == ERROR_CANCELLED) return "Starting the game as administrator was cancelled.";
    return job.failText.empty() ? "The program could not be started as administrator." : job.failText;
  }
  if (info.hProcess) {
    if (job.start.priority != rancha::ProcessPriority::Normal)
      SetPriorityClass(info.hProcess, priorityClass(job.start.priority));
    *handle = info.hProcess;
    *pid = static_cast<qint64>(GetProcessId(info.hProcess));
  }
  return {};
#else
  (void)handle;  // applyGameOptions never asks for it elsewhere
  return startNormal(job, pid);
#endif
}

void GameRunner::whileRunning(const Job& job, qint64 pid, void* handle) {
  const rancha::WhilePlaying mode = job.start.whilePlaying;
  if (mode == rancha::WhilePlaying::Close) {
    // The game is detached, so it keeps running after Rancha has quit.
#ifdef Q_OS_WIN
    if (handle) CloseHandle(static_cast<HANDLE>(handle));
#endif
    if (TrayBridge* tray = TrayBridge::instance()) {
      QTimer::singleShot(1500, tray, &TrayBridge::quitApp);
    } else {
      QTimer::singleShot(1500, QCoreApplication::instance(), &QCoreApplication::quit);
    }
    return;
  }
  bool minimized = false;
  bool trayHidden = false;
  if (mode == rancha::WhilePlaying::Tray) {
    TrayBridge* tray = TrayBridge::instance();
    if (tray && tray->hideForGame()) trayHidden = true;
    else minimized = minimizeWindow();  // no tray icon available: minimize instead
  } else if (mode == rancha::WhilePlaying::Minimize) {
    minimized = minimizeWindow();
  }

  // A file or link the system opened cannot be watched: Rancha stays minimized until the user brings it back.
  if (pid <= 0 && !handle) return;
#ifdef Q_OS_WIN
  if (!handle) handle = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
  if (!handle) return;
#endif
  Watch watch;
  watch.pid = pid;
  watch.handle = handle;
  watch.name = !job.name.empty() ? job.name : QFileInfo(q(job.start.plan.command)).completeBaseName().toStdString();
  watch.itemId = job.itemId;
  watch.after = job.start.after;
  watch.cwd = job.start.plan.cwd;
  watch.env = job.extraEnv;
  watch.minimized = minimized;
  watch.trayHidden = trayHidden;
  if (minimized) ++minimizedGames_;
  if (trayHidden) ++trayGames_;
  watches_.push_back(std::move(watch));
  if (!timer_.isActive()) timer_.start();
  emit gameStarted(QString::fromStdString(watches_.back().name));
  if (!watches_.back().itemId.empty()) emit itemStarted(QString::fromStdString(watches_.back().itemId));
}

bool GameRunner::stopItem(const std::string& itemId) {
  if (itemId.empty()) return false;
  bool found = false;
  for (const Watch& watch : watches_) {
    if (watch.itemId != itemId) continue;
    found = true;
#ifdef Q_OS_WIN
    if (watch.handle) {
      TerminateProcess(static_cast<HANDLE>(watch.handle), 1);
    } else if (watch.pid > 0) {
      if (HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(watch.pid))) {
        TerminateProcess(process, 1);
        CloseHandle(process);
      }
    }
#else
    if (watch.pid > 0) {
      const pid_t pid = static_cast<pid_t>(watch.pid);
      if (::kill(-pid, SIGTERM) != 0) ::kill(pid, SIGTERM);
    }
#endif
  }
  if (!found) return false;
#ifndef Q_OS_WIN
  // A Wine/Proton game may ignore SIGTERM: make sure it really ends after a few seconds. poll() removes the
  // watch as soon as the process is gone, so a recycled pid is never signalled.
  for (const Watch& watch : watches_) {
    if (watch.itemId != itemId || watch.pid <= 0) continue;
    const pid_t pid = static_cast<pid_t>(watch.pid);
    QTimer::singleShot(3000, this, [this, itemId, pid] {
      bool stillRunning = false;
      for (const Watch& current : watches_)
        if (current.itemId == itemId && current.pid == pid) {
          stillRunning = true;
          break;
        }
      if (!stillRunning) return;
      if (::kill(-pid, SIGKILL) != 0) ::kill(pid, SIGKILL);
      QTimer::singleShot(300, this, [this] { poll(); });
    });
  }
#endif
  QTimer::singleShot(250, this, [this] { poll(); });
  return true;
}

bool GameRunner::minimizeWindow() {
  QWindow* window = QGuiApplication::focusWindow();
  if (!window) {
    for (QWindow* candidate : QGuiApplication::topLevelWindows()) {
      if (candidate->isVisible() && candidate->type() == Qt::Window) {
        window = candidate;
        break;
      }
    }
  }
  while (window && window->transientParent()) window = window->transientParent();
  if (!window) return false;
  if (minimizedGames_ == 0 && window->visibility() != QWindow::Minimized) {
    window_ = window;
    savedVisibility_ = window->visibility();
  }
  window->showMinimized();
  return true;
}

void GameRunner::poll() {
  std::vector<Watch> done;
  for (auto it = watches_.begin(); it != watches_.end();) {
#ifdef Q_OS_WIN
    const bool running = WaitForSingleObject(static_cast<HANDLE>(it->handle), 0) == WAIT_TIMEOUT;
#else
    // Wait for the detached child too: a finished child left as a zombie would still answer kill(pid, 0).
    int status = 0;
    const pid_t pid = static_cast<pid_t>(it->pid);
    const pid_t waited = ::waitpid(pid, &status, WNOHANG);
    bool running;
    if (waited == pid) {
      running = false;
    } else if (waited == 0) {
      running = true;
    } else {
      // Not our child (ECHILD): fall back to the signal check; a real error retries next time.
      running = errno == ECHILD ? (::kill(pid, 0) == 0 || errno == EPERM) : true;
    }
#endif
    if (running) {
      ++it;
      continue;
    }
#ifdef Q_OS_WIN
    CloseHandle(static_cast<HANDLE>(it->handle));
#endif
    done.push_back(std::move(*it));
    it = watches_.erase(it);
  }
  if (watches_.empty()) timer_.stop();

  for (const Watch& watch : done) {
    if (!watch.after.empty()) {
      QProcess after;
      after.setProgram(q(watch.after.front()));
      after.setArguments(qtArgs(watch.after, 1));
      if (!watch.cwd.empty()) after.setWorkingDirectory(q(watch.cwd));
      after.setProcessEnvironment(environmentWith(watch.env));
      if (!after.startDetached())
        emit failed(QStringLiteral("Could not run the command after the game: %1").arg(q(watch.after.front())));
    }
    if (watch.minimized && --minimizedGames_ == 0) restoreWindow();
    if (watch.trayHidden && --trayGames_ == 0) {
      if (TrayBridge* tray = TrayBridge::instance()) tray->restoreAfterGame();
    }
    emit gameFinished(QString::fromStdString(watch.name));
    if (!watch.itemId.empty()) emit itemFinished(QString::fromStdString(watch.itemId));
  }
}

void GameRunner::restoreWindow() {
  if (!window_) return;
  const bool hidden = savedVisibility_ == QWindow::Minimized || savedVisibility_ == QWindow::Hidden ||
                      savedVisibility_ == QWindow::AutomaticVisibility;
  window_->setVisibility(hidden ? QWindow::Windowed : savedVisibility_);
  window_->raise();
  window_->requestActivate();
}
