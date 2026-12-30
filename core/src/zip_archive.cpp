#include "rancha/zip_archive.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

namespace rancha {
namespace {

constexpr std::uint32_t kEocdSignature = 0x06054b50;
constexpr std::uint32_t kZip64LocatorSignature = 0x07064b50;
constexpr std::uint32_t kZip64EocdSignature = 0x06064b50;
constexpr std::uint32_t kCentralSignature = 0x02014b50;
constexpr std::uint32_t kLocalSignature = 0x04034b50;
constexpr std::size_t kMaxPageBytes = 200u * 1024 * 1024;  // refuse to inflate anything larger (zip bombs)

std::uint16_t readU16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t readU32(const unsigned char* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
std::uint64_t readU64(const unsigned char* p) {
  return static_cast<std::uint64_t>(readU32(p)) | (static_cast<std::uint64_t>(readU32(p + 4)) << 32);
}

bool looksLikeUtf8(const std::string& text) {
  std::size_t i = 0;
  while (i < text.size()) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    std::size_t extra = 0;
    if ((c & 0x80) == 0) extra = 0;
    else if ((c & 0xE0) == 0xC0) extra = 1;
    else if ((c & 0xF0) == 0xE0) extra = 2;
    else if ((c & 0xF8) == 0xF0) extra = 3;
    else return false;
    if (i + extra >= text.size() && extra > 0) return false;
    for (std::size_t k = 1; k <= extra; ++k) {
      if (i + k >= text.size()) return false;
      if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
    }
    i += extra + 1;
  }
  return true;
}

std::string decodeName(const std::vector<char>& bytes, std::uint16_t flags) {
  std::string text(bytes.begin(), bytes.end());
  // Bit 11 says UTF-8. Old Windows archives often store CP437/Latin-1 instead; those bytes pass
  // through unchanged when they are not valid UTF-8 (sorting compares bytes).
  if ((flags & 0x800) != 0 || looksLikeUtf8(text)) return text;
  return text;
}

void readExact(std::ifstream& file, std::uint64_t offset, void* buffer, std::size_t length) {
  file.seekg(static_cast<std::streamoff>(offset));
  file.read(static_cast<char*>(buffer), static_cast<std::streamsize>(length));
  if (!file || static_cast<std::size_t>(file.gcount()) != length) {
    throw std::runtime_error("This ZIP/CBZ archive is damaged (could not be read fully).");
  }
}

// Parses the ZIP64 extended information extra field (id 0x0001): fields appear in a fixed order,
// each present only when the matching 32-bit field in the central entry is 0xffffffff.
void applyZip64Extra(const unsigned char* extra, std::size_t length, ZipEntry& entry) {
  std::size_t at = 0;
  while (at + 4 <= length) {
    const std::uint16_t id = readU16(extra + at);
    const std::uint16_t size = readU16(extra + at + 2);
    at += 4;
    if (at + size > length) break;
    if (id == 0x0001) {
      std::size_t pos = at;
      const std::size_t end = at + size;
      if (entry.size == 0xffffffffu && pos + 8 <= end) { entry.size = readU64(extra + pos); pos += 8; }
      if (entry.compressedSize == 0xffffffffu && pos + 8 <= end) { entry.compressedSize = readU64(extra + pos); pos += 8; }
      if (entry.offset == 0xffffffffu && pos + 8 <= end) { entry.offset = readU64(extra + pos); pos += 8; }
      return;
    }
    at += size;
  }
}

}  // namespace

ZipArchive ZipArchive::open(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("This file could not be opened.");
  file.seekg(0, std::ios::end);
  const std::int64_t fileSize = static_cast<std::int64_t>(file.tellg());
  if (fileSize < 22) throw std::runtime_error("This file is too small to be a ZIP archive.");
  const std::uint64_t size = static_cast<std::uint64_t>(fileSize);

  // The "end of central directory" record is within the last 64 KB + 22 bytes.
  const std::uint64_t tailLength = std::min<std::uint64_t>(size, 65557);
  std::vector<unsigned char> tail(tailLength);
  readExact(file, size - tailLength, tail.data(), tail.size());

  std::int64_t eocd = -1;
  for (std::int64_t i = static_cast<std::int64_t>(tailLength) - 22; i >= 0; --i) {
    if (readU32(&tail[static_cast<std::size_t>(i)]) != kEocdSignature) continue;
    // The comment length must match the bytes after the record, or this is a false signature
    // inside another field or a trailing comment.
    const std::uint16_t commentLength = readU16(&tail[static_cast<std::size_t>(i) + 20]);
    if (static_cast<std::uint64_t>(i) + 22u + commentLength != tailLength) continue;
    eocd = i;
    break;
  }
  if (eocd < 0) throw std::runtime_error("This file is not a valid ZIP/CBZ archive (or it is damaged).");

  const auto* e = &tail[static_cast<std::size_t>(eocd)];
  if (readU16(e + 4) != 0 || readU16(e + 6) != 0) {
    throw std::runtime_error("Multi-volume ZIP archives are not supported.");
  }
  std::uint64_t total = readU16(e + 10);
  std::uint64_t directorySize = readU32(e + 12);
  std::uint64_t directoryOffset = readU32(e + 16);

  if (total == 0xffff || directorySize == 0xffffffffu || directoryOffset == 0xffffffffu) {
    // ZIP64: the locator sits right before the classic EOCD record.
    const std::uint64_t eocdAbs = size - tailLength + static_cast<std::uint64_t>(eocd);
    if (eocdAbs < 20) throw std::runtime_error("This ZIP64 archive is damaged (its locator is missing).");
    unsigned char locator[20];
    readExact(file, eocdAbs - 20, locator, sizeof(locator));
    if (readU32(locator) != kZip64LocatorSignature) {
      throw std::runtime_error("This ZIP64 archive is damaged (its locator is missing).");
    }
    if (readU32(locator + 16) > 1) throw std::runtime_error("Multi-volume ZIP archives are not supported.");
    const std::uint64_t z64Offset = readU64(locator + 8);
    if (z64Offset + 56 > size) throw std::runtime_error("This ZIP64 archive is damaged (its table of contents is out of range).");
    unsigned char z64[56];
    readExact(file, z64Offset, z64, sizeof(z64));
    if (readU32(z64) != kZip64EocdSignature) {
      throw std::runtime_error("This ZIP64 archive is damaged (its end record is missing).");
    }
    total = readU64(z64 + 32);
    directorySize = readU64(z64 + 40);
    directoryOffset = readU64(z64 + 48);
  }
  if (directoryOffset + directorySize > size) {
    throw std::runtime_error("This ZIP archive is damaged (its table of contents is out of range).");
  }
  if (directorySize > kMaxPageBytes * 4) {
    throw std::runtime_error("This ZIP archive has an unreasonably large table of contents.");
  }

  std::vector<unsigned char> directory(static_cast<std::size_t>(directorySize));
  readExact(file, directoryOffset, directory.data(), directory.size());

  ZipArchive archive(path);
  archive.entries_.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(total, 1'000'000)));
  std::size_t position = 0;
  for (std::uint64_t n = 0; n < total; ++n) {
    if (position + 46 > directory.size() || readU32(&directory[position]) != kCentralSignature) {
      throw std::runtime_error("This ZIP archive is damaged (unreadable table of contents).");
    }
    const unsigned char* d = &directory[position];
    ZipEntry entry;
    entry.flags = readU16(d + 8);
    entry.method = readU16(d + 10);
    entry.crc = readU32(d + 16);
    entry.compressedSize = readU32(d + 20);
    entry.size = readU32(d + 24);
    const std::uint16_t nameLength = readU16(d + 28);
    const std::uint16_t extraLength = readU16(d + 30);
    const std::uint16_t commentLength = readU16(d + 32);
    entry.offset = readU32(d + 42);
    const std::size_t recordLength = 46u + nameLength + extraLength + commentLength;
    if (position + recordLength > directory.size()) {
      throw std::runtime_error("This ZIP archive is damaged (unreadable table of contents).");
    }
    if (extraLength > 0) applyZip64Extra(d + 46 + nameLength, extraLength, entry);
    std::vector<char> nameBytes(reinterpret_cast<const char*>(d + 46), reinterpret_cast<const char*>(d + 46 + nameLength));
    entry.name = decodeName(nameBytes, entry.flags);
    archive.entries_.push_back(std::move(entry));
    position += recordLength;
  }
  return archive;
}

std::vector<std::uint8_t> ZipArchive::read(const ZipEntry& entry) {
  if (entry.flags & 1) throw std::runtime_error("This archive is password-protected, which is not supported.");
  if (entry.size > kMaxPageBytes || entry.compressedSize > kMaxPageBytes) {
    throw std::runtime_error("A page in this archive is unreasonably large.");
  }

  std::ifstream file(path_, std::ios::binary);
  if (!file) throw std::runtime_error("This file could not be opened.");

  unsigned char header[30];
  readExact(file, entry.offset, header, sizeof(header));
  if (readU32(header) != kLocalSignature) {
    throw std::runtime_error("This ZIP archive is damaged (a page could not be located).");
  }
  const std::uint16_t nameLen = readU16(header + 26);
  const std::uint16_t extraLen = readU16(header + 28);
  const std::uint64_t start = entry.offset + 30u + nameLen + extraLen;
  if (start + entry.compressedSize > static_cast<std::uint64_t>(file.seekg(0, std::ios::end).tellg())) {
    throw std::runtime_error("This ZIP archive is damaged (a page is truncated).");
  }

  std::vector<std::uint8_t> packed(static_cast<std::size_t>(entry.compressedSize));
  if (!packed.empty()) readExact(file, start, packed.data(), packed.size());

  std::vector<std::uint8_t> out;
  if (entry.method == 0) {
    out = std::move(packed);  // stored
  } else if (entry.method == 8) {
    // deflate (raw, no zlib/gzip header): zlib's inflateInit2 with a negative window size.
    out.clear();
    if (entry.size > 0) out.reserve(static_cast<std::size_t>(entry.size));
    std::vector<std::uint8_t> chunk(64 * 1024);
    z_stream stream{};
    stream.next_in = packed.data();
    stream.avail_in = static_cast<uInt>(packed.size());
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) throw std::runtime_error("A page could not be decompressed.");
    int result = Z_OK;
    while (true) {
      stream.next_out = chunk.data();
      stream.avail_out = static_cast<uInt>(chunk.size());
      result = inflate(&stream, Z_NO_FLUSH);
      const std::size_t produced = chunk.size() - stream.avail_out;
      if (produced > 0) {
        if (out.size() + produced > kMaxPageBytes) {
          inflateEnd(&stream);
          throw std::runtime_error("A page in this archive is unreasonably large.");
        }
        out.insert(out.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(produced));
      }
      if (result == Z_STREAM_END) break;
      if (result == Z_OK) continue;  // needs more input or more output space
      inflateEnd(&stream);
      throw std::runtime_error("A page could not be decompressed (the archive may be damaged).");
    }
    inflateEnd(&stream);
    if (entry.size > 0 && out.size() != entry.size) {
      throw std::runtime_error("A page could not be decompressed fully (the archive is truncated).");
    }
  } else {
    throw std::runtime_error("This archive uses an unsupported compression method (" + std::to_string(entry.method) + ").");
  }

  // CRC-32 check: catches damaged or truncated data that happens to inflate.
  if (entry.crc != 0 || !out.empty()) {
    const uLong crc = crc32(0L, Z_NULL, 0);
    const uLong actual = crc32(crc, out.data(), static_cast<uInt>(out.size()));
    if (actual != entry.crc) {
      throw std::runtime_error("A page is damaged (checksum mismatch in this archive).");
    }
  }
  return out;
}

}  // namespace rancha

namespace rancha {

std::vector<std::uint8_t> ZipArchive::readPrefix(const ZipEntry& entry, std::size_t maxBytes) {
  if (entry.flags & 1) throw std::runtime_error("This archive is password-protected, which is not supported.");
  if (entry.size > kMaxPageBytes || entry.compressedSize > kMaxPageBytes) {
    throw std::runtime_error("A page in this archive is unreasonably large.");
  }
  if (maxBytes == 0) return {};
  std::ifstream file(path_, std::ios::binary);
  if (!file) throw std::runtime_error("This file could not be opened.");
  unsigned char header[30];
  readExact(file, entry.offset, header, sizeof(header));
  if (readU32(header) != kLocalSignature) {
    throw std::runtime_error("This ZIP archive is damaged (a page could not be located).");
  }
  const std::uint16_t nameLen = readU16(header + 26);
  const std::uint16_t extraLen = readU16(header + 28);
  const std::uint64_t start = entry.offset + 30u + nameLen + extraLen;

  if (entry.method == 0) {
    const std::size_t count = static_cast<std::size_t>(std::min<std::uint64_t>(entry.compressedSize, maxBytes));
    std::vector<std::uint8_t> out(count);
    if (count > 0) readExact(file, start, out.data(), count);
    return out;
  }
  if (entry.method != 8) {
    throw std::runtime_error("This archive uses an unsupported compression method (" + std::to_string(entry.method) + ").");
  }
  std::vector<std::uint8_t> packed(static_cast<std::size_t>(entry.compressedSize));
  if (!packed.empty()) readExact(file, start, packed.data(), packed.size());
  std::vector<std::uint8_t> out;
  out.reserve(std::min<std::size_t>(maxBytes, entry.size > 0 ? static_cast<std::size_t>(entry.size) : maxBytes));
  std::vector<std::uint8_t> chunk(16 * 1024);
  z_stream stream{};
  stream.next_in = packed.data();
  stream.avail_in = static_cast<uInt>(packed.size());
  if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) throw std::runtime_error("A page could not be decompressed.");
  while (out.size() < maxBytes) {
    stream.next_out = chunk.data();
    stream.avail_out = static_cast<uInt>(chunk.size());
    const int result = inflate(&stream, Z_NO_FLUSH);
    const std::size_t produced = chunk.size() - stream.avail_out;
    if (produced > 0) {
      const std::size_t take = std::min(produced, maxBytes - out.size());
      out.insert(out.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(take));
    }
    if (result == Z_STREAM_END) break;
    if (result != Z_OK) {
      inflateEnd(&stream);
      throw std::runtime_error("A page could not be decompressed (the archive may be damaged).");
    }
  }
  inflateEnd(&stream);
  return out;
}

}  // namespace rancha
