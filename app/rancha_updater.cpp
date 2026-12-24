// Small standalone Windows helper for self-updates. It has no Qt dependency and links the static
// C runtime, so the release zip can carry it without extra DLLs. After the old Rancha process has
// exited it swaps the extracted payload folder into the install folder (keeping one backup) and,
// when asked, launches the new executable.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>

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

bool isSafeExeName(const std::wstring& name) {
  if (name.empty() || name == L"." || name == L"..") return false;
  return name.find(L'/') == std::wstring::npos && name.find(L'\\') == std::wstring::npos;
}

bool samePath(const fs::path& a, const fs::path& b) {
  return a.lexically_normal() == b.lexically_normal();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return 1;

  std::wstring waitPidText;
  std::wstring targetW, stagingW, backupW, exeW, reportW;
  bool launch = false;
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
    } else {
      badArgs = true;
    }
  }
  LocalFree(argv);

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
  if (!waitPidText.empty()) {
    wchar_t* end = nullptr;
    const unsigned long long parsed = wcstoull(waitPidText.c_str(), &end, 10);
    if (end == waitPidText.c_str() || (end && *end != L'\0') || parsed > 0xFFFFFFFFull) {
      writeReport(reportPath, false, "The update helper received an invalid process id.");
      cleanupLock();
      return 1;
    }
    const DWORD pid = static_cast<DWORD>(parsed);
    if (pid != 0 && pid != GetCurrentProcessId()) {
      HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!process) process = OpenProcess(SYNCHRONIZE, FALSE, pid);
      if (process) {
        const DWORD waitResult = WaitForSingleObject(process, 120000);
        CloseHandle(process);
        if (waitResult != WAIT_OBJECT_0) {
          writeReport(reportPath, false, "Rancha did not close in time; the update was not applied.");
          cleanupLock();
          return 1;
        }
      }
    }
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
