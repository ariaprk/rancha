#include "rancha/app_update.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <system_error>

namespace rancha {
namespace fs = std::filesystem;

namespace {

bool setError(std::string* error, std::string message) {
  if (error) *error = std::move(message);
  return false;
}

std::string lowerAscii(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string_view trim(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  return text;
}

bool parseNumeric(std::string_view text, int& out) {
  if (text.empty()) return false;
  long long value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
    if (value > std::numeric_limits<int>::max()) return false;
  }
  out = static_cast<int>(value);
  return true;
}

bool isIdentifierChar(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) || c == '-';
}

std::string joinError(const std::string& what, const std::error_code& ec) {
  return what + ": " + ec.message();
}

std::string pathText(const fs::path& path) {
  const std::u8string utf8 = path.u8string();
  return std::string(utf8.begin(), utf8.end());
}

bool existsNoThrow(const fs::path& path) {
  std::error_code ec;
  return fs::exists(path, ec);
}

bool isDirectoryNoThrow(const fs::path& path) {
  std::error_code ec;
  return fs::is_directory(path, ec);
}

bool samePath(const fs::path& a, const fs::path& b) {
  return a.lexically_normal() == b.lexically_normal();
}

bool moveDirectoryIntoPlace(const fs::path& staging, const fs::path& target, std::string* error) {
  std::error_code ec;
  fs::rename(staging, target, ec);
  if (!ec) return true;
  // Different filesystem (or a filesystem that refuses directory renames): copy, then remove staging.
  const std::error_code renameError = ec;
  ec.clear();
  if (existsNoThrow(target)) {
    return setError(error, joinError("Could not move the new version into place", renameError));
  }
  std::string copyError;
  if (!copyDirectoryRecursive(staging, target, &copyError)) {
    removePathRecursive(target);
    return setError(error, "Could not copy the new version into place: " + copyError);
  }
  if (!removePathRecursive(staging)) {
    // The new version is already in place; a leftover staging folder is harmless.
  }
  return true;
}

}  // namespace

std::optional<Version> parseVersion(std::string_view text) {
  text = trim(text);
  if (text.size() > 1 && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
  if (text.empty()) return std::nullopt;

  // Build metadata ("+...") never affects precedence.
  const std::size_t plus = text.find('+');
  if (plus != std::string_view::npos) text = text.substr(0, plus);
  if (text.empty()) return std::nullopt;

  Version version;
  std::string_view prePart;
  const std::size_t dash = text.find('-');
  if (dash != std::string_view::npos) {
    prePart = text.substr(dash + 1);
    text = text.substr(0, dash);
    if (prePart.empty()) return std::nullopt;
  }

  // Core: dot-separated numeric parts (at least one).
  std::size_t start = 0;
  while (true) {
    const std::size_t dot = text.find('.', start);
    const std::string_view part = dot == std::string_view::npos ? text.substr(start) : text.substr(start, dot - start);
    int number = 0;
    if (!parseNumeric(part, number)) return std::nullopt;
    version.core.push_back(number);
    if (dot == std::string_view::npos) break;
    start = dot + 1;
  }
  if (version.core.empty()) return std::nullopt;

  if (dash != std::string_view::npos) {
    version.hasPre = true;
    start = 0;
    while (true) {
      const std::size_t dot = prePart.find('.', start);
      const std::string_view part = dot == std::string_view::npos ? prePart.substr(start) : prePart.substr(start, dot - start);
      if (part.empty()) return std::nullopt;
      for (char c : part) {
        if (!isIdentifierChar(c)) return std::nullopt;
      }
      version.pre.emplace_back(part);
      if (dot == std::string_view::npos) break;
      start = dot + 1;
    }
  }

  version.valid = true;
  return version;
}

bool isValidVersion(std::string_view text) {
  return parseVersion(text).has_value();
}

std::string normalizedVersion(std::string_view text) {
  text = trim(text);
  if (text.size() > 1 && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
  return std::string(text);
}

int compareVersions(std::string_view a, std::string_view b) {
  const auto va = parseVersion(a);
  const auto vb = parseVersion(b);
  if (!va || !vb) {
    if (va) return 1;
    if (vb) return -1;
    return 0;
  }

  const std::size_t count = std::max(va->core.size(), vb->core.size());
  for (std::size_t i = 0; i < count; ++i) {
    const int left = i < va->core.size() ? va->core[i] : 0;
    const int right = i < vb->core.size() ? vb->core[i] : 0;
    if (left != right) return left < right ? -1 : 1;
  }

  if (!va->hasPre && !vb->hasPre) return 0;
  if (!va->hasPre) return 1;   // A release is newer than any prerelease of the same core.
  if (!vb->hasPre) return -1;

  const std::size_t preCount = std::max(va->pre.size(), vb->pre.size());
  for (std::size_t i = 0; i < preCount; ++i) {
    if (i >= va->pre.size()) return -1;
    if (i >= vb->pre.size()) return 1;
    const std::string& left = va->pre[i];
    const std::string& right = vb->pre[i];
    const bool leftNumeric = !left.empty() && std::all_of(left.begin(), left.end(), [](unsigned char c) { return std::isdigit(c); });
    const bool rightNumeric = !right.empty() && std::all_of(right.begin(), right.end(), [](unsigned char c) { return std::isdigit(c); });
    if (leftNumeric && rightNumeric) {
      int l = 0, r = 0;
      const bool lOk = parseNumeric(left, l);
      const bool rOk = parseNumeric(right, r);
      if (lOk && rOk) {
        if (l != r) return l < r ? -1 : 1;
      } else if (left != right) {
        return left < right ? -1 : 1;
      }
    } else if (leftNumeric != rightNumeric) {
      return leftNumeric ? -1 : 1;  // Numeric identifiers sort before alphanumeric ones.
    } else if (left != right) {
      return left < right ? -1 : 1;
    }
  }
  return 0;
}

bool isSafeAssetFileName(std::string_view name) {
  if (name.empty() || name == "." || name == "..") return false;
  return name.find('/') == std::string_view::npos && name.find('\\') == std::string_view::npos &&
         name.find('\0') == std::string_view::npos;
}

bool isUpdateAssetForPlatform(std::string_view name, Platform platform) {
  if (!isSafeAssetFileName(name)) return false;
  const std::string lower = lowerAscii(name);
  if (platform == Platform::Linux) {
    return lower.size() > 9 && lower.ends_with(".appimage") && lower.find("linux") != std::string::npos;
  }
  if (!lower.ends_with(".zip")) return false;
  if (lower.find("windows") == std::string::npos) return false;
  return lower.find("source") == std::string::npos;
}

std::optional<std::size_t> selectUpdateAsset(const std::vector<UpdateAsset>& assets, Platform platform,
                                             std::string_view version) {
  const std::string ver = lowerAscii(normalizedVersion(version));
  std::vector<std::string> preferred;
  if (!ver.empty()) {
    if (platform == Platform::Linux) {
      preferred.push_back("rancha-" + ver + "-linux-x86_64.appimage");
    } else {
      preferred.push_back("rancha-" + ver + "-windows-x86_64.zip");
      preferred.push_back("rancha-" + ver + "-windows-portable.zip");
    }
  }
  for (const std::string& wanted : preferred) {
    for (std::size_t i = 0; i < assets.size(); ++i) {
      if (lowerAscii(assets[i].name) == wanted && isUpdateAssetForPlatform(assets[i].name, platform)) return i;
    }
  }
  for (std::size_t i = 0; i < assets.size(); ++i) {
    if (isUpdateAssetForPlatform(assets[i].name, platform)) return i;
  }
  return std::nullopt;
}

bool removePathRecursive(const fs::path& path, std::string* error) {
  std::error_code ec;
  if (!fs::exists(path, ec)) {
    ec.clear();
    if (!fs::is_symlink(fs::symlink_status(path, ec))) return true;
  }
  ec.clear();
  fs::remove_all(path, ec);
  if (ec) return setError(error, joinError("Could not remove " + pathText(path), ec));
  return true;
}

bool copyDirectoryRecursive(const fs::path& source, const fs::path& dest, std::string* error) {
  std::error_code ec;
  if (!fs::is_directory(source, ec)) {
    return setError(error, "The source folder does not exist: " + pathText(source));
  }
  if (existsNoThrow(dest)) {
    return setError(error, "The destination folder already exists: " + pathText(dest));
  }
  fs::create_directories(dest, ec);
  if (ec) return setError(error, joinError("Could not create " + pathText(dest), ec));

  std::error_code iterError;
  fs::directory_iterator it(source, fs::directory_options::skip_permission_denied, iterError);
  if (iterError) return setError(error, joinError("Could not read " + pathText(source), iterError));
  for (const fs::directory_entry& entry : it) {
    const fs::path target = dest / entry.path().filename();
    std::error_code typeError;
    const fs::file_status status = entry.symlink_status(typeError);
    if (typeError) return setError(error, joinError("Could not inspect " + pathText(entry.path()), typeError));
    if (fs::is_symlink(status)) {
      std::error_code linkError;
      fs::copy_symlink(entry.path(), target, linkError);
      if (linkError) return setError(error, joinError("Could not copy " + pathText(entry.path()), linkError));
    } else if (fs::is_directory(status)) {
      std::string nestedError;
      if (!copyDirectoryRecursive(entry.path(), target, &nestedError)) return setError(error, nestedError);
    } else if (fs::is_regular_file(status)) {
      std::error_code copyError;
      fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, copyError);
      if (copyError) return setError(error, joinError("Could not copy " + pathText(entry.path()), copyError));
      std::error_code permError;
      const fs::perms perms = fs::status(entry.path(), permError).permissions();
      if (!permError) {
        std::error_code setErrorCode;
        fs::permissions(target, perms, fs::perm_options::replace, setErrorCode);
      }
    }
  }
  return true;
}

bool replaceFileWithBackup(const fs::path& source, const fs::path& target, const fs::path& backup,
                           std::string* error) {
  std::error_code ec;
  if (!fs::is_regular_file(source, ec)) {
    return setError(error, "The downloaded update file is missing: " + pathText(source));
  }
  if (samePath(source, target) || samePath(source, backup) || samePath(target, backup)) {
    return setError(error, "The update paths are not distinct");
  }
  const fs::path parent = target.has_parent_path() ? target.parent_path() : fs::path(".");
  if (!parent.empty()) {
    fs::create_directories(parent, ec);
    if (ec) return setError(error, joinError("Could not create " + pathText(parent), ec));
  }

  fs::path temp = target;
  temp += ".rancha-new";
  if (!removePathRecursive(temp, error)) return false;

  fs::copy_file(source, temp, fs::copy_options::overwrite_existing, ec);
  if (ec) {
    removePathRecursive(temp);
    return setError(error, joinError("Could not prepare the new version", ec));
  }
  // Keep the execute bits of the source, or add them if the filesystem lost them.
  std::error_code permError;
  const fs::perms sourcePerms = fs::status(source, permError).permissions();
  if (!permError) {
    std::error_code setPermsError;
    fs::permissions(temp, sourcePerms | fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                    fs::perm_options::replace, setPermsError);
  }

  const bool hadTarget = existsNoThrow(target);
  if (hadTarget) {
    if (!removePathRecursive(backup, error)) {
      removePathRecursive(temp);
      return false;
    }
    fs::rename(target, backup, ec);
    if (ec) {
      removePathRecursive(temp);
      return setError(error, joinError("Could not back up the current version", ec));
    }
  }

  ec.clear();
  fs::rename(temp, target, ec);
  if (ec) {
    const std::string failure = joinError("Could not replace the current version", ec);
    removePathRecursive(temp);
    if (hadTarget) {
      std::error_code rollbackError;
      fs::rename(backup, target, rollbackError);
      if (rollbackError) {
        return setError(error, failure + "; the previous version is still available at the backup path");
      }
    }
    return setError(error, failure);
  }
  return true;
}

bool replaceDirectoryWithBackup(const fs::path& staging, const fs::path& target, const fs::path& backup,
                                std::string* error) {
  std::error_code ec;
  if (!fs::is_directory(staging, ec)) {
    return setError(error, "The prepared update folder is missing: " + pathText(staging));
  }
  if (samePath(staging, target) || samePath(staging, backup) || samePath(target, backup)) {
    return setError(error, "The update paths are not distinct");
  }
  if (existsNoThrow(target) && !isDirectoryNoThrow(target)) {
    return setError(error, "The install target is not a folder: " + pathText(target));
  }
  if (existsNoThrow(backup) && !isDirectoryNoThrow(backup)) {
    return setError(error, "The backup target is not a folder: " + pathText(backup));
  }

  const fs::path parent = target.has_parent_path() ? target.parent_path() : fs::path(".");
  if (!parent.empty()) {
    fs::create_directories(parent, ec);
    if (ec) return setError(error, joinError("Could not create " + pathText(parent), ec));
  }

  const bool hadTarget = existsNoThrow(target);
  if (hadTarget) {
    if (!removePathRecursive(backup, error)) return false;
    fs::rename(target, backup, ec);
    if (ec) return setError(error, joinError("Could not back up the current version", ec));
  }

  std::string moveError;
  if (!moveDirectoryIntoPlace(staging, target, &moveError)) {
    if (hadTarget) {
      std::error_code rollbackError;
      fs::rename(backup, target, rollbackError);
      if (rollbackError) {
        return setError(error, moveError + "; the previous version is still available at the backup path");
      }
    }
    return setError(error, moveError);
  }
  return true;
}

}  // namespace rancha
