// Small standalone Windows helper for self-updates and uninstalling. It has no Qt dependency and
// links the static C runtime, so the release zip can carry it without extra DLLs.
// Update mode: after the old Rancha process has exited it swaps the extracted payload folder into
// the install folder (keeping one backup) and, when asked, launches the new executable.
// Uninstall mode (--uninstall): after Rancha exits it removes the installed folder, its backup, the
// Start Menu shortcut, temporary install staging and the update workspace. User data is not touched.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <cstdint>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "rancha/app_update.h"

namespace fs = std::filesystem;

namespace {

std::string jsonEscape(const std::string& input) {
  std::string out;
  out.reserve(input.size() + 16);
  for (unsigned char c : input) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          static const char* hex = "0123456789abcdef";
          out += "\\u00";
          out += hex[(c >> 4) & 0xF];
          out += hex[c & 0xF];
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out;
}

bool writeUtf8File(const fs::path& path, const std::string& text) {
  std::error_code ec;
  if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
  HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const DWORD size = static_cast<DWORD>(text.size());
  const BOOL ok = WriteFile(handle, text.data(), size, &written, nullptr);
  CloseHandle(handle);
  return ok && written == size;
}

void writeReport(const fs::path& reportPath, bool ok, const std::string& error) {
  if (reportPath.empty()) return;
  std::string json = "{\"ok\":";
  json += ok ? "true" : "false";
  if (!ok) {
    json += ",\"error\":\"";
    json += jsonEscape(error);
    json += "\"";
  }
  json += "}\n";
  writeUtf8File(reportPath, json);
}

std::wstring toWide(const std::string& utf8) {
  if (utf8.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  if (size <= 0) return {};
  std::wstring out(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
  return out;
}

std::string toUtf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  if (size <= 0) return {};
  std::string out(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
  return out;
}

void showMessage(const std::wstring& text, UINT icon) {
  MessageBoxW(nullptr, text.c_str(), L"Rancha", MB_OK | icon);
}

bool isSafeExeName(const std::wstring& name) {
  if (name.empty() || name == L"." || name == L"..") return false;
  return name.find(L'/') == std::wstring::npos && name.find(L'\\') == std::wstring::npos;
}

std::wstring lowerWide(std::wstring text) {
  for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
  return text;
}

bool samePath(const fs::path& a, const fs::path& b) {
  return lowerWide(a.lexically_normal().wstring()) == lowerWide(b.lexically_normal().wstring());
}

bool hasExpectedFileName(const fs::path& path, const wchar_t* expected) {
  return path.has_parent_path() && lowerWide(path.filename().wstring()) == lowerWide(expected);
}

bool waitForProcess(const std::wstring& waitPidText, const wchar_t* invalidMessage, const wchar_t* timeoutMessage,
                    std::wstring* error) {
  if (waitPidText.empty()) return true;
  wchar_t* end = nullptr;
  const unsigned long long parsed = wcstoull(waitPidText.c_str(), &end, 10);
  if (end == waitPidText.c_str() || (end && *end != L'\0') || parsed > 0xFFFFFFFFull) {
    if (error) *error = invalidMessage;
    return false;
  }
  const DWORD pid = static_cast<DWORD>(parsed);
  if (pid != 0 && pid != GetCurrentProcessId()) {
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (process) {
      const DWORD waitResult = WaitForSingleObject(process, 120000);
      CloseHandle(process);
      if (waitResult != WAIT_OBJECT_0) {
        if (error) *error = timeoutMessage;
        return false;
      }
    }
  }
  return true;
}

// The uninstaller runs from a temporary copy outside the installed folder. Once it exits, a hidden
// cmd removes that copy; if that fails, Windows removes it on the next reboot.
void scheduleSelfDelete() {
  wchar_t self[MAX_PATH] = {};
  const DWORD selfLen = GetModuleFileNameW(nullptr, self, MAX_PATH);
  if (selfLen == 0 || selfLen >= MAX_PATH) return;
  wchar_t systemDir[MAX_PATH] = {};
  const UINT systemLen = GetSystemDirectoryW(systemDir, MAX_PATH);
  if (systemLen == 0 || systemLen >= MAX_PATH) return;
  std::wstring cmdPath(systemDir, systemLen);
  cmdPath += L"\\cmd.exe";
  std::wstring cmdLine = L"\"" + cmdPath + L"\" /d /s /c \"ping 127.0.0.1 -n 2 >nul & del /f /q \"";
  cmdLine += self;
  cmdLine += L"\"\"";
  std::vector<wchar_t> buffer(cmdLine.begin(), cmdLine.end());
  buffer.push_back(L'\0');
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  const BOOL started = CreateProcessW(nullptr, buffer.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                      &startup, &process);
  if (started) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return;
  }
  MoveFileExW(self, nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

int runUninstall(const std::wstring& waitPidText, const std::wstring& targetW, const std::wstring& backupW,
                 const std::wstring& stagingW, const std::wstring& shortcutW, const std::wstring& updatesW) {
  const fs::path targetPath(targetW);
  const fs::path backupPath(backupW);
  const fs::path stagingPath(stagingW);
  const fs::path shortcutPath(shortcutW);
  const fs::path updatesPath(updatesW);

  // Never let a bad argument point deletion at user folders. Only the exact names Rancha creates
  // are accepted.
  if (!hasExpectedFileName(targetPath, L"Rancha") || !hasExpectedFileName(backupPath, L"Rancha-backup")) {
    showMessage(L"The uninstaller received invalid install paths.", MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }
  if (!stagingW.empty() && !hasExpectedFileName(stagingPath, L"Rancha-installing")) {
    showMessage(L"The uninstaller received an invalid staging path.", MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }
  if (!shortcutW.empty() && !hasExpectedFileName(shortcutPath, L"Rancha.lnk")) {
    showMessage(L"The uninstaller received an invalid shortcut path.", MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }
  if (!updatesW.empty() && !hasExpectedFileName(updatesPath, L"updates")) {
    showMessage(L"The uninstaller received an invalid update folder path.", MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }
  if (samePath(targetPath, backupPath) || samePath(targetPath, stagingPath) || samePath(targetPath, updatesPath) ||
      samePath(backupPath, stagingPath) || samePath(backupPath, updatesPath) ||
      (!stagingW.empty() && samePath(stagingPath, updatesPath))) {
    showMessage(L"The uninstaller paths are not distinct.", MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }

  std::wstring waitError;
  if (!waitForProcess(waitPidText, L"The uninstaller received an invalid process id.",
                      L"Rancha did not close in time; nothing was removed.", &waitError)) {
    showMessage(waitError, MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }

  std::string error;
  if (!rancha::removePathRecursive(targetPath, &error)) {
    const std::wstring message = L"Rancha could not be removed:\n" + toWide(error);
    showMessage(message, MB_ICONERROR);
    scheduleSelfDelete();
    return 1;
  }

  std::string cleanupError;
  auto removeDir = [&cleanupError](const fs::path& path) {
    if (path.empty() || !cleanupError.empty()) return;
    std::string failure;
    if (!rancha::removePathRecursive(path, &failure)) cleanupError = failure;
  };
  removeDir(backupPath);
  if (!stagingW.empty()) removeDir(stagingPath);
  if (!updatesW.empty()) removeDir(updatesPath);
  if (!shortcutW.empty()) {
    std::error_code ec;
    fs::remove(shortcutPath, ec);
    if (ec && cleanupError.empty()) cleanupError = "Could not remove the Start Menu shortcut: " + ec.message();
  }
  if (!cleanupError.empty()) {
    const std::wstring message = L"Rancha was removed, but some leftover files could not be deleted:\n" + toWide(cleanupError);
    showMessage(message, MB_ICONWARNING);
  }
  scheduleSelfDelete();
  return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return 1;

  std::wstring waitPidText;
  std::wstring targetW, stagingW, backupW, exeW, reportW, shortcutW, updatesW;
  bool launch = false;
  bool uninstallMode = false;
  bool badArgs = false;
  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    auto takeValue = [&](std::wstring& dest) {
      if (i + 1 >= argc) {
        badArgs = true;
        return;
      }
      dest = argv[++i];
    };
    if (arg == L"--launch") {
      launch = true;
    } else if (arg == L"--uninstall") {
      uninstallMode = true;
    } else if (arg == L"--wait-pid") {
      takeValue(waitPidText);
    } else if (arg == L"--target") {
      takeValue(targetW);
    } else if (arg == L"--staging") {
      takeValue(stagingW);
    } else if (arg == L"--backup") {
      takeValue(backupW);
    } else if (arg == L"--exe") {
      takeValue(exeW);
    } else if (arg == L"--report") {
      takeValue(reportW);
    } else if (arg == L"--shortcut") {
      takeValue(shortcutW);
    } else if (arg == L"--updates") {
      takeValue(updatesW);
    } else {
      badArgs = true;
    }
  }
  LocalFree(argv);

  if (uninstallMode) {
    if (badArgs || targetW.empty() || backupW.empty()) {
      showMessage(L"The uninstaller received invalid arguments.", MB_ICONERROR);
      scheduleSelfDelete();
      return 1;
    }
    return runUninstall(waitPidText, targetW, backupW, stagingW, shortcutW, updatesW);
  }

  if (badArgs || targetW.empty() || stagingW.empty() || backupW.empty() || exeW.empty() || reportW.empty() ||
      !isSafeExeName(exeW)) {
    writeReport(fs::path(reportW), false, "The update helper received invalid arguments.");
    return 1;
  }

  const fs::path reportPath(reportW);
  const fs::path targetPath(targetW);
  const fs::path stagingPath(stagingW);
  const fs::path backupPath(backupW);
  if (samePath(targetPath, stagingPath) || samePath(targetPath, backupPath) || samePath(stagingPath, backupPath)) {
    writeReport(reportPath, false, "The update paths are not distinct.");
    return 1;
  }

  // Only one helper may work at a time; a second one exits quietly.
  std::error_code ec;
  if (reportPath.has_parent_path()) fs::create_directories(reportPath.parent_path(), ec);
  const fs::path lockPath = reportPath.wstring() + L".lock";
  HANDLE lock = CreateFileW(lockPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (lock == INVALID_HANDLE_VALUE) return 0;

  auto cleanupLock = [&] {
    CloseHandle(lock);
    DeleteFileW(lockPath.c_str());
  };

  // Wait for the old Rancha process to leave so its folder and executable can be moved.
  std::wstring waitError;
  if (!waitForProcess(waitPidText, L"The update helper received an invalid process id.",
                      L"Rancha did not close in time; the update was not applied.", &waitError)) {
    writeReport(reportPath, false, toUtf8(waitError));
    cleanupLock();
    return 1;
  }

  std::string error;
  bool ok = false;
  try {
    ok = rancha::replaceDirectoryWithBackup(stagingPath, targetPath, backupPath, &error);
  } catch (const std::exception& exception) {
    ok = false;
    error = exception.what();
  }
  if (!ok) {
    if (error.empty()) error = "Could not replace the installed files.";
    writeReport(reportPath, false, error);
    cleanupLock();
    return 1;
  }

  // Mark the kept copy so running the old backup never installs itself over the new version.
  if (fs::is_directory(backupPath, ec)) {
    writeUtf8File(backupPath / L"rancha-backup.json",
                  "{\n  \"backup\": true,\n  \"note\": \"Previous Rancha version kept by the updater.\"\n}\n");
  }

  if (launch) {
    const fs::path exePath = targetPath / exeW;
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, targetPath.c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<std::intptr_t>(result) <= 32) {
      writeReport(reportPath, false, "The update was installed, but the new Rancha could not be started.");
      cleanupLock();
      return 1;
    }
  }

  writeReport(reportPath, true, {});
  cleanupLock();
  return 0;
}
