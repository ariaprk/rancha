#include "rancha/page_source.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <unordered_map>

#include "rancha/file_kinds.h"
#include "rancha/launch.h"
#include "rancha/natural_compare.h"
#include "rancha/rar_archive.h"
#include "rancha/zip_archive.h"

namespace rancha {
namespace {

constexpr int kMaxDepth = 6;

bool isSeparatorChar(char c) { return c == '/' || c == '\\'; }

/// Splits on '/' or '\', like the Electron code's name.split(/[\\/]/).
std::vector<std::string> splitPath(std::string_view name) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= name.size(); ++i) {
    if (i == name.size() || isSeparatorChar(name[i])) {
      parts.emplace_back(name.substr(start, i - start));
      start = i + 1;
    }
  }
  return parts;
}

std::string lowerOf(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::string folderOf(std::string_view name) {
  const auto slash = name.find_last_of("/\\");
  return slash == std::string_view::npos ? std::string() : std::string(name.substr(0, slash));
}

/// A picture file, not a hidden/junk entry (dotfiles, Thumbs.db, __MACOSX, hidden folders).
bool isPageName(std::string_view name) {
  const std::vector<std::string> parts = splitPath(name);
  const std::string& file = parts.back();
  if (file.empty() || file.front() == '.') return false;
  if (lowerOf(file) == "thumbs.db") return false;
  for (std::size_t i = 0; i + 1 < parts.size(); ++i) {  // the folders leading to it
    const std::string& part = parts[i];
    if (part == "__MACOSX") return false;
    if (!part.empty() && part.front() == '.' && part != ".") return false;
  }
  return isPageImage(file);
}

// ---- folder of pictures ----

void listFolder(const std::filesystem::path& root, const std::string& relative, int depth, std::vector<std::string>& into) {
  const std::filesystem::path dir = relative.empty() ? root : root / pathFromUtf8(relative);
  std::error_code ec;
  std::filesystem::directory_iterator it(dir, ec);
  if (ec) return;  // unreadable folder: nothing from it, not a hard failure
  for (; it != std::filesystem::directory_iterator(); it.increment(ec)) {
    if (ec) break;
    const std::string name = utf8Of(it->path().filename());
    const std::string path = relative.empty() ? name : relative + "/" + name;
    std::error_code typeEc;
    if (it->is_directory(typeEc)) {
      if (depth < kMaxDepth) listFolder(root, path, depth + 1, into);
    } else if (it->is_regular_file(typeEc)) {
      into.push_back(path);
    }
  }
}

std::vector<std::uint8_t> readWholeFile(const std::filesystem::path& path, std::size_t maxBytes = 200u * 1024 * 1024) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("A page could not be read.");
  file.seekg(0, std::ios::end);
  const auto size = file.tellg();
  if (size > static_cast<std::streamoff>(maxBytes) && maxBytes >= 200u * 1024 * 1024) {
    throw std::runtime_error("A page is unreasonably large.");
  }
  const std::size_t wanted = size > 0 ? std::min(static_cast<std::size_t>(size), maxBytes) : 0;
  file.seekg(0, std::ios::beg);
  std::vector<std::uint8_t> data(wanted);
  if (!data.empty()) file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  data.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, file.gcount())));
  return data;
}

class FolderPageSource final : public PageSource {
 public:
  explicit FolderPageSource(std::filesystem::path root) : root_(std::move(root)) {
    std::vector<std::string> all;
    listFolder(root_, "", 0, all);
    pageNames_ = sortPages(all);
    chapters_ = findChapters(pageNames_);
  }
  const std::vector<std::string>& pageNames() const override { return pageNames_; }
  const std::vector<PageChapter>& chapters() const override { return chapters_; }
  std::vector<std::uint8_t> readPage(std::size_t index) override {
    if (index >= pageNames_.size()) throw std::runtime_error("A page could not be found.");
    return readWholeFile(root_ / pathFromUtf8(pageNames_[index]));
  }
  std::vector<std::uint8_t> readHeader(std::size_t index, std::size_t maxBytes) override {
    if (index >= pageNames_.size()) throw std::runtime_error("A page could not be found.");
    return readWholeFile(root_ / pathFromUtf8(pageNames_[index]), maxBytes);
  }

 private:
  std::filesystem::path root_;
  std::vector<std::string> pageNames_;
  std::vector<PageChapter> chapters_;
};

// ---- ZIP / CBZ ----

class ZipPageSource final : public PageSource {
 public:
  explicit ZipPageSource(const std::filesystem::path& path) : archive_(ZipArchive::open(path)) {
    std::vector<std::string> names;
    for (const auto& entry : archive_.entries()) {
      if (!entry.name.empty() && entry.name.back() != '/') names.push_back(entry.name);
    }
    pageNames_ = sortPages(names);
    chapters_ = findChapters(pageNames_);
    for (const auto& entry : archive_.entries()) byName_.emplace(entry.name, &entry);
  }
  const std::vector<std::string>& pageNames() const override { return pageNames_; }
  const std::vector<PageChapter>& chapters() const override { return chapters_; }
  std::vector<std::uint8_t> readPage(std::size_t index) override {
    if (index >= pageNames_.size()) throw std::runtime_error("A page could not be found.");
    const auto it = byName_.find(pageNames_[index]);
    if (it == byName_.end()) throw std::runtime_error("A page could not be found in this archive.");
    return archive_.read(*it->second);
  }
  std::vector<std::uint8_t> readHeader(std::size_t index, std::size_t maxBytes) override {
    if (index >= pageNames_.size()) throw std::runtime_error("A page could not be found.");
    const auto it = byName_.find(pageNames_[index]);
    if (it == byName_.end()) throw std::runtime_error("A page could not be found in this archive.");
    return archive_.readPrefix(*it->second, maxBytes);
  }

 private:
  ZipArchive archive_;
  std::unordered_map<std::string, const ZipEntry*> byName_;
  std::vector<std::string> pageNames_;
  std::vector<PageChapter> chapters_;
};

// ---- RAR / CBR ----

class RarPageSource final : public PageSource {
 public:
  explicit RarPageSource(const std::filesystem::path& path) : archive_(RarArchive::open(path)) {
    std::vector<std::string> names;
    for (const auto& entry : archive_.entries()) names.push_back(entry.name);
    pageNames_ = sortPages(names);
    chapters_ = findChapters(pageNames_);
    for (std::size_t i = 0; i < archive_.entries().size(); ++i) indexByName_[archive_.entries()[i].name] = i;
  }
  const std::vector<std::string>& pageNames() const override { return pageNames_; }
  const std::vector<PageChapter>& chapters() const override { return chapters_; }
  std::vector<std::uint8_t> readPage(std::size_t index) override {
    if (index >= pageNames_.size()) throw std::runtime_error("A page could not be found.");
    const auto it = indexByName_.find(pageNames_[index]);
    if (it == indexByName_.end()) throw std::runtime_error("A page could not be found in this archive.");
    return archive_.read(it->second);
  }

 private:
  RarArchive archive_;
  std::unordered_map<std::string, std::size_t> indexByName_;
  std::vector<std::string> pageNames_;
  std::vector<PageChapter> chapters_;
};

// ---- keeps only one chapter (a folder inside the book) ----

class ChapterPageSource final : public PageSource {
 public:
  ChapterPageSource(std::unique_ptr<PageSource> inner, const std::string& folder) : inner_(std::move(inner)) {
    const auto& names = inner_->pageNames();
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (folderOf(names[i]) == folder) {
        indices_.push_back(i);
        pageNames_.push_back(names[i]);
      }
    }
  }
  const std::vector<std::string>& pageNames() const override { return pageNames_; }
  const std::vector<PageChapter>& chapters() const override { return chapters_; }  // always empty, like onlyChapter()
  std::vector<std::uint8_t> readPage(std::size_t index) override {
    if (index >= indices_.size()) throw std::runtime_error("A page could not be found.");
    return inner_->readPage(indices_[index]);
  }

 private:
  std::unique_ptr<PageSource> inner_;
  std::vector<std::size_t> indices_;
  std::vector<std::string> pageNames_;
  std::vector<PageChapter> chapters_;
};

enum class SniffKind { Zip, Rar, Other };

/// Looks at the first bytes to tell a ZIP from a RAR, regardless of the file's name/extension.
SniffKind sniff(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("This file could not be opened.");
  unsigned char head[8] = {};
  file.read(reinterpret_cast<char*>(head), sizeof(head));
  if (head[0] == 0x50 && head[1] == 0x4B) return SniffKind::Zip;  // "PK"
  if (head[0] == 'R' && head[1] == 'a' && head[2] == 'r' && head[3] == '!') return SniffKind::Rar;
  return SniffKind::Other;
}

}  // namespace

std::vector<std::string> sortPages(const std::vector<std::string>& names) {
  std::vector<std::string> kept;
  for (const auto& name : names) {
    if (isPageName(name)) kept.push_back(name);
  }
  std::sort(kept.begin(), kept.end(), [](const std::string& a, const std::string& b) {
    const int byFolder = naturalCompare(folderOf(a), folderOf(b));
    if (byFolder != 0) return byFolder < 0;
    return naturalCompare(a, b) < 0;
  });
  return kept;
}

std::vector<PageChapter> findChapters(const std::vector<std::string>& names) {
  struct Group {
    std::string folder;
    int start = 0;
    int count = 0;
  };
  std::vector<Group> groups;
  for (std::size_t index = 0; index < names.size(); ++index) {
    const std::string folder = folderOf(names[index]);
    if (!groups.empty() && groups.back().folder == folder) {
      ++groups.back().count;
    } else {
      groups.push_back(Group{folder, static_cast<int>(index), 1});
    }
  }
  if (groups.size() < 2) return {};

  // Names: the part of the folder path that differs between chapters.
  std::vector<std::vector<std::string>> parts;
  parts.reserve(groups.size());
  for (const auto& group : groups) {
    parts.push_back(group.folder.empty() ? std::vector<std::string>{} : splitPath(group.folder));
  }
  std::size_t shortest = parts.front().size();
  for (const auto& p : parts) shortest = std::min(shortest, p.size());
  std::size_t common = 0;
  while (shortest > 0 && common < shortest - 1) {
    bool same = true;
    for (const auto& p : parts) {
      if (p[common] != parts[0][common]) {
        same = false;
        break;
      }
    }
    if (!same) break;
    ++common;
  }

  std::vector<PageChapter> out;
  out.reserve(groups.size());
  for (std::size_t i = 0; i < groups.size(); ++i) {
    PageChapter chapter;
    chapter.folder = groups[i].folder;
    if (groups[i].folder.empty()) {
      chapter.name = "Loose pages";
    } else {
      std::string joined;
      for (std::size_t k = common; k < parts[i].size(); ++k) {
        if (k > common) joined += " / ";
        joined += parts[i][k];
      }
      chapter.name = joined;
    }
    chapter.start = groups[i].start;
    chapter.count = groups[i].count;
    out.push_back(std::move(chapter));
  }
  return out;
}

std::vector<std::uint8_t> PageSource::readHeader(std::size_t index, std::size_t maxBytes) {
  std::vector<std::uint8_t> bytes = readPage(index);
  if (bytes.size() > maxBytes) bytes.resize(maxBytes);
  return bytes;
}

std::unique_ptr<PageSource> openPageSource(const std::string& target) {
  const ChapterTarget split = splitChapterTarget(target);
  const std::filesystem::path path = pathFromUtf8(split.path);

  std::error_code ec;
  const bool isDir = std::filesystem::is_directory(path, ec);

  std::unique_ptr<PageSource> source;
  if (isDir) {
    source = std::make_unique<FolderPageSource>(path);
  } else {
    switch (sniff(path)) {
      case SniffKind::Zip:
        source = std::make_unique<ZipPageSource>(path);
        break;
      case SniffKind::Rar:
        source = std::make_unique<RarPageSource>(path);
        break;
      case SniffKind::Other:
        throw std::runtime_error("This file is not a comic archive (.cbz / .cbr) and not a folder of pictures.");
    }
  }

  if (split.chapter.has_value()) {
    source = std::make_unique<ChapterPageSource>(std::move(source), *split.chapter);
  }
  if (source->pageNames().empty()) {
    throw std::runtime_error("No pictures (JPG, PNG, WebP, GIF, BMP or AVIF) were found in this comic.");
  }
  return source;
}

}  // namespace rancha
