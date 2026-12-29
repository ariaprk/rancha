#include "GameRunner.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QUrl>

#include "TrayBridge.h"
#include "rancha/steam_library.h"

#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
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
// Posts WM_CLOSE to every visible top-level window of the process (the same as pressing its X button), so the game
// can save and quit cleanly. False when it has no window to ask (a console tool, or a launcher that hides itself).
bool requestClose(DWORD pid) {
  struct Search {
    DWORD pid;
    bool posted;
  } search{pid, false};
  EnumWindows(
      [](HWND window, LPARAM param) -> BOOL {
        auto* s = reinterpret_cast<Search*>(param);
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner == s->pid && IsWindowVisible(window) && PostMessageW(window, WM_CLOSE, 0, 0)) s->posted = true;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.posted;
}

DWORD priorityClass(rancha::ProcessPriority priority) {
  switch (priority) {
    case rancha::ProcessPriority::High: return HIGH_PRIORITY_CLASS;
    case rancha::ProcessPriority::Low: return BELOW_NORMAL_PRIORITY_CLASS;
    case rancha::ProcessPriority::Normal: break;
  }
  return NORMAL_PRIORITY_CLASS;
}
#endif

QString canonicalDir(const QString& path) {
  if (path.isEmpty()) return {};
  const QString canonical = QFileInfo(path).canonicalFilePath();
  return QDir::cleanPath(canonical.isEmpty() ? path : canonical);
}

// The install folder of a locally installed Steam game (empty when Steam or the game was not found).
std::string steamInstallPathFor(const std::string& appId) {
  try {
    const QString home = QDir::homePath();
#ifdef Q_OS_WIN
    std::vector<std::string> registry;
    const auto read = [&registry](const QString& key, const QString& name) {
      const QSettings settings(key, QSettings::NativeFormat);
      const QString value = settings.value(name).toString().trimmed();
      if (!value.isEmpty()) registry.push_back(value.toStdString());
    };
    read(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QStringLiteral("SteamPath"));
    read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QStringLiteral("InstallPath"));
    read(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam"), QStringLiteral("InstallPath"));
    const auto candidates = rancha::steam::windowsSteamCandidates(
        registry, qEnvironmentVariable("ProgramFiles(x86)").toStdString(),
        qEnvironmentVariable("ProgramFiles").toStdString());
#else
    (void)home;
    const auto candidates = rancha::linuxSteamDirs(QDir::homePath().toStdString());
#endif
    const rancha::steam::SteamFs fs = rancha::steam::realSteamFs();
    const auto installs = rancha::steam::steamInstalls(candidates, fs);
    const auto libraries = rancha::steam::steamLibraries(installs, fs);
    for (const rancha::steam::SteamGame& game : rancha::steam::installedGames(libraries, fs)) {
      if (game.appId == appId) return canonicalDir(QString::fromStdString(game.installPath)).toStdString();
    }
  } catch (const std::exception&) {
  }
  return {};
}

// Every process that belongs to this Steam app: on Linux /proc is checked for SteamAppId / SteamGameId in the
// environment and for an executable inside the game's install folder; on Windows every process image under the
// install folder. The Steam client itself is never included, so stopping a game leaves Steam running.
QSet<qint64> steamGamePids(const std::string& appId, const std::string& installPath) {
  QSet<qint64> out;
  if (appId.empty()) return out;
  const QString install = canonicalDir(QString::fromStdString(installPath));
#ifdef Q_OS_WIN
  if (install.isEmpty()) return out;
  const QString prefix = install + QLatin1Char('/');
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE) return out;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  const DWORD self = GetCurrentProcessId();
  if (Process32FirstW(snapshot, &entry)) {
    do {
      if (entry.th32ProcessID == 0 || entry.th32ProcessID == self) continue;
      HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
      if (!process) continue;
      wchar_t buffer[32768];
      DWORD length = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
      QString image;
      if (QueryFullProcessImageNameW(process, 0, buffer, &length))
        image = QDir::fromNativeSeparators(QString::fromWCharArray(buffer, static_cast<int>(length)));
      CloseHandle(process);
      if (!image.isEmpty() && image.startsWith(prefix, Qt::CaseInsensitive))
        out.insert(static_cast<qint64>(entry.th32ProcessID));
    } while (Process32NextW(snapshot, &entry));
  }
  CloseHandle(snapshot);
#else
  const QByteArray wantedA = QByteArray("SteamAppId=") + QByteArray::fromStdString(appId);
  const QByteArray wantedB = QByteArray("SteamGameId=") + QByteArray::fromStdString(appId);
  const QByteArray wantedC = QByteArray("SteamOverlayGameId=") + QByteArray::fromStdString(appId);
  const QString prefix = install.isEmpty() ? QString() : install + QLatin1Char('/');
  const QDir proc(QStringLiteral("/proc"));
  const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  const qint64 self = QCoreApplication::applicationPid();
  for (const QString& name : entries) {
    bool ok = false;
    const qint64 pid = name.toLongLong(&ok);
    if (!ok || pid <= 0 || pid == self) continue;
    bool matched = false;
    if (!prefix.isEmpty()) {
      const QString exe = QFileInfo(QStringLiteral("/proc/%1/exe").arg(name)).symLinkTarget();
      QString resolved = exe;
      if (resolved.endsWith(QStringLiteral(" (deleted)"))) resolved.chop(10);
      if (!resolved.isEmpty() && resolved.startsWith(prefix)) matched = true;
    }
    if (!matched) {
      QFile environ(QStringLiteral("/proc/%1/environ").arg(name));
      if (environ.open(QIODevice::ReadOnly)) {
        const QByteArray raw = environ.readAll();
        const QList<QByteArray> parts = raw.split('\0');
        for (const QByteArray& part : parts) {
          if (part == wantedA || part == wantedB || part == wantedC) {
            matched = true;
            break;
          }
        }
      }
    }
    if (matched) out.insert(pid);
  }
#endif
  return out;
}

}  // namespace

GameRunner& GameRunner::instance() {
  static GameRunner* runner = new GameRunner(QCoreApplication::instance());
  return *runner;
}

GameRunner::GameRunner(QObject* parent) : QObject(parent) {
  timer_.setInterval(1000);
  connect(&timer_, &QTimer::timeout, this, &GameRunner::poll);
}

std::string GameRunner::run(Job job) {
  if (job.start.plan.type == rancha::LaunchPlan::Type::Error) return job.start.plan.message;
  if (!job.setup.empty()) {
    // The setup step first (winetricks); a failure is told, and the game still starts, as it may run without it.
    auto* setup = new QProcess(this);
    setup->setProgram(q(job.setup.front()));
    setup->setArguments(qtArgs(job.setup, 1));
    if (!job.start.plan.cwd.empty()) setup->setWorkingDirectory(q(job.start.plan.cwd));
    setup->setProcessEnvironment(environmentWith(job.setupEnv));
    const QString name = q(job.setupName.empty() ? job.setup.front() : job.setupName);
    // Its output goes into the start's log under the header; without a log it is forwarded as before.
    bool headerWritten = false;
    if (!job.logPath.empty()) {
      const QString path = q(job.logPath);
      QDir().mkpath(QFileInfo(path).absolutePath());
      QFile log(path);
      if (log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        for (const std::string& line : job.logHeader) log.write(QByteArray::fromStdString(line + "\n"));
        log.write("----\n");
        headerWritten = log.error() == QFileDevice::NoError;
        log.close();
      }
      if (headerWritten) {
        setup->setStandardOutputFile(path, QIODevice::Append);
        setup->setStandardErrorFile(path, QIODevice::Append);
      }
    }
    if (!headerWritten) setup->setProcessChannelMode(QProcess::ForwardedChannels);
    Job rest = job;
    rest.setup.clear();
    rest.setupEnv.clear();
    rest.logHeaderWritten = headerWritten;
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
    // Like a failed setup step: the failure is told and the game still starts without it.
    emit failed(QStringLiteral("Could not run the command before the game: %1; the game starts without it.")
                    .arg(q(job.start.before.front())));
    const std::string message = startGame(job);
    if (!message.empty()) emit failed(q(message));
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
#ifdef Q_OS_WIN
      // ShellExecuteEx gives the process handle for a program the system opens, so Rancha can still watch it
      // and Close can end it (QDesktopServices returns no process id at all). lpDirectory is the game's own
      // folder (or the Working folder from its start options), not Rancha's folder.
      {
        const std::wstring file = q(plan.path).toStdWString();
        const std::wstring dir = q(plan.cwd).toStdWString();
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        info.lpVerb = L"open";
        info.lpFile = file.c_str();
        info.lpDirectory = dir.empty() ? nullptr : dir.c_str();
        info.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&info)) {
          if (!QDesktopServices::openUrl(QUrl::fromLocalFile(q(plan.path))))
            return "No program is set up to open this kind of file.";
        } else if (info.hProcess) {
          handle = info.hProcess;
          pid = static_cast<qint64>(GetProcessId(info.hProcess));
        }
      }
#else
      if (!QDesktopServices::openUrl(QUrl::fromLocalFile(q(plan.path))))
        return "No program is set up to open this kind of file.";
#endif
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
    // The header first (replacing the last start's log), then the game's stdout and stderr after it. When the setup
    // step ran first (winetricks), the header and its output are already at the top of the file.
    const QString path = q(job.logPath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    bool ready = job.logHeaderWritten;
    if (!ready) {
      QFile log(path);
      if (log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        for (const std::string& line : job.logHeader) log.write(QByteArray::fromStdString(line + "\n"));
        log.write("----\n");
        ready = log.error() == QFileDevice::NoError;
        log.close();
      }
    }
    if (ready) {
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

  // A Steam game is started by the Steam client, so there is no child process of Rancha to wait for. It is
  // followed through /proc or the process list instead: Play becomes Close at once, and Close ends the game
  // without ending Steam. Other links and files the system opened stay untracked.
  if (pid <= 0 && !handle) {
    std::string steamAppId;
    if (job.start.plan.type == rancha::LaunchPlan::Type::External) {
      if (const auto id = rancha::steam::appIdOfLink(job.start.plan.url)) steamAppId = *id;
    }
    if (steamAppId.empty()) return;
    Watch watch;
    watch.external = true;
    watch.steamAppId = steamAppId;
    watch.steamInstallPath = steamInstallPathFor(steamAppId);
    watch.externalStartedAt = QDateTime::currentMSecsSinceEpoch();
    watch.name = !job.name.empty() ? job.name : ("Steam game " + steamAppId);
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
    return;
  }
#ifdef Q_OS_WIN
  // The handle must allow both waiting and ending the game (TerminateProcess needs PROCESS_TERMINATE). A handle
  // returned by ShellExecuteEx is replaced when a normal process handle can be opened; an elevated process
  // refuses that, so its own handle stays.
  if (pid > 0) {
    if (HANDLE better = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid))) {
      if (handle) CloseHandle(static_cast<HANDLE>(handle));
      handle = better;
    }
  }
  if (!handle) return;
#endif
  Watch watch;
  watch.pid = pid;
  watch.handle = handle;
  const std::string source =
      !job.start.plan.command.empty() ? job.start.plan.command : job.start.plan.path;
  watch.name = !job.name.empty() ? job.name : QFileInfo(q(source)).completeBaseName().toStdString();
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
  for (Watch& watch : watches_) {
    if (watch.itemId != itemId) continue;
    found = true;
    if (watch.external) {
      watch.externalStopping = true;
      const QSet<qint64> pids = steamGamePids(watch.steamAppId, watch.steamInstallPath);
#ifdef Q_OS_WIN
      for (qint64 pid : pids) {
        if (HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid))) {
          TerminateProcess(process, 1);
          CloseHandle(process);
        }
      }
#else
      for (qint64 pid : pids) ::kill(static_cast<pid_t>(pid), SIGTERM);
      if (!pids.isEmpty() || watch.externalSeen) {
        const std::string appId = watch.steamAppId;
        const std::string install = watch.steamInstallPath;
        QTimer::singleShot(3000, this, [this, itemId, appId, install] {
          bool stillRunning = false;
          for (const Watch& current : watches_) {
            if (current.itemId == itemId && current.external && current.steamAppId == appId) {
              stillRunning = true;
              break;
            }
          }
          if (!stillRunning) return;
          for (qint64 pid : steamGamePids(appId, install)) ::kill(static_cast<pid_t>(pid), SIGKILL);
          QTimer::singleShot(300, this, [this] { poll(); });
        });
      }
#endif
      continue;
    }
#ifdef Q_OS_WIN
    // Ask the game's windows to close first (it can save); a game that does not close within 3 seconds is ended.
    const qint64 pid = watch.pid;
    if (pid > 0 && requestClose(static_cast<DWORD>(pid))) {
      QTimer::singleShot(3000, this, [this, itemId, pid] {
        bool stillRunning = false;
        for (const Watch& current : watches_) {
          if (current.itemId == itemId && !current.external && current.pid == pid) {
            stillRunning = true;
            break;
          }
        }
        if (!stillRunning) return;
        if (HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid))) {
          TerminateProcess(process, 1);
          CloseHandle(process);
        }
        QTimer::singleShot(300, this, [this] { poll(); });
      });
    } else if (pid > 0) {  // no window to ask (a console tool): end it at once
      if (HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid))) {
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
    if (watch.itemId != itemId || watch.external || watch.pid <= 0) continue;
    const pid_t pid = static_cast<pid_t>(watch.pid);
    QTimer::singleShot(3000, this, [this, itemId, pid] {
      bool stillRunning = false;
      for (const Watch& current : watches_)
        if (current.itemId == itemId && !current.external && current.pid == pid) {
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
  if (!window || !window->isVisible()) return false;  // hidden in the tray: there is nothing to minimize
  if (minimizedGames_ == 0) {
    window_ = window;
    savedVisibility_ = window->visibility();  // also when it was already minimized, so it stays minimized afterwards
  }
  window->showMinimized();
  return true;
}

void GameRunner::poll() {
  std::vector<Watch> done;
  for (auto it = watches_.begin(); it != watches_.end();) {
    bool running = false;
    if (it->external) {
      const QSet<qint64> pids = steamGamePids(it->steamAppId, it->steamInstallPath);
      if (!pids.isEmpty()) {
        it->externalSeen = true;
        running = true;
      } else if (it->externalSeen || it->externalStopping) {
        running = false;
      } else {
        // Steam may take a few seconds to bring the game up (or ask the user to sign in): wait for it.
        running = QDateTime::currentMSecsSinceEpoch() - it->externalStartedAt < 120000;
      }
    } else {
#ifdef Q_OS_WIN
      running = WaitForSingleObject(static_cast<HANDLE>(it->handle), 0) == WAIT_TIMEOUT;
#else
      // Wait for the detached child too: a finished child left as a zombie would still answer kill(pid, 0).
      int status = 0;
      const pid_t pid = static_cast<pid_t>(it->pid);
      const pid_t waited = ::waitpid(pid, &status, WNOHANG);
      if (waited == pid) {
        running = false;
      } else if (waited == 0) {
        running = true;
      } else {
        // Not our child (ECHILD): fall back to the signal check; a real error retries next time.
        running = errno == ECHILD ? (::kill(pid, 0) == 0 || errno == EPERM) : true;
      }
#endif
    }
    if (running) {
      ++it;
      continue;
    }
#ifdef Q_OS_WIN
    if (!it->external && it->handle) CloseHandle(static_cast<HANDLE>(it->handle));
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
  if (savedVisibility_ == QWindow::Minimized) return;  // already minimized before the game: leave it as it was
  const bool unknown = savedVisibility_ == QWindow::Hidden || savedVisibility_ == QWindow::AutomaticVisibility;
  window_->setVisibility(unknown ? QWindow::Windowed : savedVisibility_);
  window_->raise();
  window_->requestActivate();
}
