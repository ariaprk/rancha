#include "rancha/file_identity.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>
#include <vector>

#include "rancha/file_kinds.h"
#include "rancha/sha1.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace rancha {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
std::string lowerAscii(std::string text) {
  for (char& c : text)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return text;
}
#endif

std::string slashes(std::string text) {
  for (char& c : text)
    if (c == '\\') c = '/';
  while (text.size() > 1 && text.back() == '/') text.pop_back();
  return text;
}

std::string decodeMountInfo(std::string_view text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\' && i + 3 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '7' && text[i + 2] >= '0' &&
        text[i + 2] <= '7' && text[i + 3] >= '0' && text[i + 3] <= '7') {
      const int value = (text[i + 1] - '0') * 64 + (text[i + 2] - '0') * 8 + (text[i + 3] - '0');
      out.push_back(static_cast<char>(value));
      i += 3;
    } else {
      out.push_back(text[i]);
    }
  }
  return out;
}

#ifndef _WIN32

std::string mountedSource(const std::string& absolutePath) {
  std::ifstream file("/proc/self/mountinfo");
  if (!file) return {};
  std::string bestSource;
  std::size_t bestLength = 0;
  std::string line;
  while (std::getline(file, line)) {
    const auto sep = line.find(" - ");
    if (sep == std::string::npos) continue;
    std::istringstream before(line.substr(0, sep));
    std::string mountId, parentId, majorMinor, root, mountPoint;
    if (!(before >> mountId >> parentId >> majorMinor >> root >> mountPoint)) continue;
    mountPoint = decodeMountInfo(mountPoint);
    const bool matches = absolutePath == mountPoint ||
                         (absolutePath.size() > mountPoint.size() && absolutePath.compare(0, mountPoint.size(), mountPoint) == 0 &&
                          (mountPoint == "/" || absolutePath[mountPoint.size()] == '/'));
    if (!matches || mountPoint.size() < bestLength) continue;
    std::istringstream after(line.substr(sep + 3));
    std::string source;
    if (!(after >> source)) continue;
    bestLength = mountPoint.size();
    bestSource = decodeMountInfo(source);
  }
  return bestSource;
}

std::string uuidOfSource(const std::string& source) {
  if (source.empty() || source.rfind("/dev/", 0) != 0) return {};
  std::error_code ec;
  const fs::path realSource = fs::weakly_canonical(fs::path(source), ec);
  if (ec) return {};
  fs::directory_iterator it("/dev/disk/by-uuid", ec);
  if (ec) return {};
  for (; it != fs::directory_iterator(); it.increment(ec)) {
    if (ec) break;
    std::error_code linkError;
    const fs::path target = fs::weakly_canonical(it->path(), linkError);
    if (!linkError && target == realSource) return utf8Of(it->path().filename());
  }
  return {};
}

#endif

}  // namespace

PathInfo pathInfo(const std::filesystem::path& path, bool follow) {
  PathInfo info;
  if (path.empty()) return info;
#ifdef _WIN32
  const DWORD flags = FILE_READ_ATTRIBUTES | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT);
  HANDLE handle = CreateFileW(path.c_str(), flags, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    // A file that exists but cannot be opened (locked / no permission) is not "gone".
    const DWORD error = GetLastError();
    if (error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION) {
      info.exists = true;
      info.readable = false;
    }
    return info;
  }
  BY_HANDLE_FILE_INFORMATION data{};
  if (GetFileInformationByHandle(handle, &data)) {
    info.exists = true;
    info.isDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    info.isSymlink = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    info.volume = data.dwVolumeSerialNumber;
    info.inode = (static_cast<std::uint64_t>(data.nFileIndexHigh) << 32) | data.nFileIndexLow;
    info.device = info.volume;
    info.size = (static_cast<std::int64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    ULARGE_INTEGER ticks{};
    ticks.LowPart = data.ftLastWriteTime.dwLowDateTime;
    ticks.HighPart = data.ftLastWriteTime.dwHighDateTime;
    // FILETIME: 100 ns ticks since 1601-01-01.
    constexpr std::uint64_t kUnixEpoch = 116444736000000000ULL;
    info.mtimeNs = ticks.QuadPart > kUnixEpoch ? static_cast<std::int64_t>((ticks.QuadPart - kUnixEpoch) * 100) : 0;
  }
  CloseHandle(handle);
  return info;
#else
  struct stat data {};
  const std::string encoded = utf8Of(path);
  const int flags = follow ? 0 : AT_SYMLINK_NOFOLLOW;
  if (::fstatat(AT_FDCWD, encoded.c_str(), &data, flags) != 0) {
    const int error = errno;
    if (error == EACCES || error == EPERM) {
      info.exists = true;  // present, just not readable
      info.readable = false;
    }
    return info;
  }
  info.exists = true;
  info.isSymlink = S_ISLNK(data.st_mode);
  info.isDirectory = S_ISDIR(data.st_mode);
  info.device = static_cast<std::uint64_t>(data.st_dev);
  info.inode = static_cast<std::uint64_t>(data.st_ino);
  info.volume = info.device;
  info.size = static_cast<std::int64_t>(data.st_size);
#if defined(__APPLE__)
  info.mtimeNs = static_cast<std::int64_t>(data.st_mtimespec.tv_sec) * 1000000000LL + data.st_mtimespec.tv_nsec;
#else
  info.mtimeNs = static_cast<std::int64_t>(data.st_mtim.tv_sec) * 1000000000LL + data.st_mtim.tv_nsec;
#endif
  return info;
#endif
}

PathInfo pathInfoUtf8(const std::string& path, bool follow) { return pathInfo(pathFromUtf8(path), follow); }

std::string partialFileHash(const std::filesystem::path& path, std::size_t bytes) {
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec || fs::is_directory(path, ec)) return {};
  std::ifstream file(path, std::ios::binary);
  if (!file) return {};
  std::string data;
  data.reserve(static_cast<std::size_t>(std::min<std::uintmax_t>(size, bytes * 2)) + 64);
  data += "rancha-partial-v1:";
  data += std::to_string(size);
  data += ':';
  const std::size_t first = static_cast<std::size_t>(std::min<std::uintmax_t>(size, bytes));
  std::vector<char> buffer(first);
  if (first > 0) {
    file.read(buffer.data(), static_cast<std::streamsize>(first));
    data.append(buffer.data(), static_cast<std::size_t>(file.gcount()));
  }
  if (size > bytes * 2) {
    file.clear();
    file.seekg(-static_cast<std::streamoff>(bytes), std::ios::end);
    std::vector<char> tail(bytes);
    file.read(tail.data(), static_cast<std::streamsize>(bytes));
    data.append(tail.data(), static_cast<std::size_t>(file.gcount()));
  } else if (size > first) {
    file.clear();
    file.seekg(static_cast<std::streamoff>(first), std::ios::beg);
    std::vector<char> rest(static_cast<std::size_t>(size - first));
    file.read(rest.data(), static_cast<std::streamsize>(rest.size()));
    data.append(rest.data(), static_cast<std::size_t>(file.gcount()));
  }
  return sha1Hex(data);
}

std::string partialFileHashUtf8(const std::string& path, std::size_t bytes) {
  return partialFileHash(pathFromUtf8(path), bytes);
}

std::string volumeIdentity(const std::filesystem::path& path) {
  const PathInfo info = pathInfo(path, true);
  if (!info.exists) return {};
#ifdef _WIN32
  wchar_t volumePath[MAX_PATH];
  if (GetVolumePathNameW(path.c_str(), volumePath, MAX_PATH)) {
    DWORD serial = 0;
    if (GetVolumeInformationW(volumePath, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0))
      return "serial:" + std::to_string(serial);
  }
  return info.volume ? "device:" + std::to_string(info.volume) : std::string();
#else
  std::error_code ec;
  const std::string absolute = fs::absolute(path, ec).lexically_normal().string();
  if (!ec) {
    if (const std::string uuid = uuidOfSource(mountedSource(absolute)); !uuid.empty()) return "uuid:" + uuid;
  }
  return "device:" + std::to_string(info.device);
#endif
}

std::string volumeIdentityUtf8(const std::string& path) { return volumeIdentity(pathFromUtf8(path)); }

bool pathIsUnder(const std::filesystem::path& path, const std::filesystem::path& root) {
  const std::string p = normalizedPathKey(utf8Of(path.lexically_normal()));
  const std::string r = normalizedPathKey(utf8Of(root.lexically_normal()));
  if (r.empty()) return false;
  if (p == r) return true;
  if (p.size() <= r.size() || p.compare(0, r.size(), r) != 0) return false;
  return p[r.size()] == '/' || r.back() == '/';
}

bool pathIsUnderUtf8(const std::string& path, const std::string& root) {
  return pathIsUnder(pathFromUtf8(path), pathFromUtf8(root));
}

std::string relativeTo(const std::filesystem::path& path, const std::filesystem::path& root) {
  const std::string p = slashes(utf8Of(path.lexically_normal()));
  const std::string r = slashes(utf8Of(root.lexically_normal()));
  if (r.empty()) return {};
  const std::string pp = normalizedPathKey(p);
  const std::string rr = normalizedPathKey(r);
  if (pp.size() <= rr.size()) return {};
  if (pp.compare(0, rr.size(), rr) != 0) return {};
  if (pp[rr.size()] != '/' && rr.back() != '/') return {};
  return p.substr(rr.size() + (rr.back() == '/' ? 0 : 1));
}

std::string relativeToUtf8(const std::string& path, const std::string& root) {
  return relativeTo(pathFromUtf8(path), pathFromUtf8(root));
}

std::string normalizedPathKey(const std::string& path) {
  std::string key = slashes(path);
#ifdef _WIN32
  key = lowerAscii(std::move(key));
#endif
  return key;
}

}  // namespace rancha
