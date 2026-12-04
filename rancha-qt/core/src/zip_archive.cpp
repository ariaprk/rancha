#include "rancha/zip_archive.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

namespace rancha {
namespace {

constexpr std::uint32_t kEocdSignature = 0x06054b50;
constexpr std::uint32_t kCentralSignature = 0x02014b50;
constexpr std::uint32_t kLocalSignature = 0x04034b50;
constexpr std::size_t kMaxPageBytes = 200u * 1024 * 1024;  // refuse to inflate anything larger (zip bombs)

std::uint16_t readU16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t readU32(const unsigned char* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

bool looksLikeUtf8(const std::string& text) {
  // A quick, permissive check: decode as UTF-8 and see if every continuation byte fits.
  std::size_t i = 0;
  while (i < text.size()) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    std::size_t extra = 0;
    if ((c & 0x80) == 0) extra = 0;
    else if ((c & 0xE0) == 0xC0) extra = 1;
    else if ((c & 0xF0) == 0xE0) extra = 2;
    else if ((c & 0xF8) == 0xF0) extra = 3;
    else return false;
    if (i + extra >= text.size() + 1 && extra > 0 && i + extra >= text.size()) return false;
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
  // Bit 11 says "UTF-8". Without it, still prefer UTF-8 when it looks valid; otherwise this is
  // Latin-1 (old archives) and is kept as raw bytes (good enough: only used for sorting/display).
  if ((flags & 0x800) != 0 || looksLikeUtf8(text)) return text;
  return text;  // Latin-1 bytes pass through unchanged; naturalCompare works on bytes anyway.
}

void readExact(std::ifstream& file, std::uint64_t offset, void* buffer, std::size_t length) {
  file.seekg(static_cast<std::streamoff>(offset));
  file.read(static_cast<char*>(buffer), static_cast<std::streamsize>(length));
  if (!file || static_cast<std::size_t>(file.gcount()) != length) {
    throw std::runtime_error("This ZIP/CBZ archive is damaged (could not be read fully).");
  }
}

}  // namespace

ZipArchive ZipArchive::open(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("This file could not be opened.");
  file.seekg(0, std::ios::end);
  const std::uint64_t size = static_cast<std::uint64_t>(file.tellg());
  if (size < 22) throw std::runtime_error("This file is too small to be a ZIP archive.");

  // The "end of central directory" record is within the last 64 KB + 22 bytes.
  const std::uint64_t tailLength = std::min<std::uint64_t>(size, 65557);
  std::vector<unsigned char> tail(tailLength);
  readExact(file, size - tailLength, tail.data(), tail.size());

  std::int64_t eocd = -1;
  for (std::int64_t i = static_cast<std::int64_t>(tailLength) - 22; i >= 0; --i) {
    if (readU32(&tail[static_cast<std::size_t>(i)]) == kEocdSignature) {
      eocd = i;
      break;
    }
  }
  if (eocd < 0) throw std::runtime_error("This file is not a valid ZIP/CBZ archive (or it is damaged).");

  const auto* e = &tail[static_cast<std::size_t>(eocd)];
  const std::uint16_t total = readU16(e + 10);
  const std::uint32_t directorySize = readU32(e + 12);
  const std::uint32_t directoryOffset = readU32(e + 16);
  if (total == 0xffff || directorySize == 0xffffffffu || directoryOffset == 0xffffffffu) {
    throw std::runtime_error("This archive uses the ZIP64 format, which is not supported yet. Re-pack it as a normal .cbz.");
  }
  if (static_cast<std::uint64_t>(directoryOffset) + directorySize > size) {
    throw std::runtime_error("This ZIP archive is damaged (its table of contents is out of range).");
  }

  std::vector<unsigned char> directory(directorySize);
  readExact(file, directoryOffset, directory.data(), directory.size());

  ZipArchive archive(path);
  archive.entries_.reserve(total);
  std::size_t position = 0;
  for (std::uint16_t n = 0; n < total; ++n) {
    if (position + 46 > directory.size() || readU32(&directory[position]) != kCentralSignature) {
      throw std::runtime_error("This ZIP archive is damaged (unreadable table of contents).");
    }
    const unsigned char* d = &directory[position];
    ZipEntry entry;
    entry.flags = readU16(d + 8);
    entry.method = readU16(d + 10);
    entry.compressedSize = readU32(d + 20);
    entry.size = readU32(d + 24);
    const std::uint16_t nameLength = readU16(d + 28);
    const std::uint16_t extraLength = readU16(d + 30);
    const std::uint16_t commentLength = readU16(d + 32);
    entry.offset = readU32(d + 42);
    if (position + 46 + nameLength > directory.size()) {
      throw std::runtime_error("This ZIP archive is damaged (unreadable table of contents).");
    }
    std::vector<char> nameBytes(reinterpret_cast<const char*>(d + 46), reinterpret_cast<const char*>(d + 46 + nameLength));
    entry.name = decodeName(nameBytes, entry.flags);
    archive.entries_.push_back(std::move(entry));
    position += 46u + nameLength + extraLength + commentLength;
  }
  return archive;
}

std::vector<std::uint8_t> ZipArchive::read(const ZipEntry& entry) {
  if (entry.flags & 1) throw std::runtime_error("This archive is password-protected, which is not supported.");
  if (entry.size > kMaxPageBytes) throw std::runtime_error("A page in this archive is unreasonably large.");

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

  std::vector<std::uint8_t> packed(entry.compressedSize);
  if (entry.compressedSize > 0) readExact(file, start, packed.data(), packed.size());

  if (entry.method == 0) return packed;  // stored
  if (entry.method != 8) {
    throw std::runtime_error("This archive uses an unsupported compression method (" + std::to_string(entry.method) + ").");
  }

  // deflate (raw, no zlib/gzip header): zlib's inflateInit2 with a negative window size.
  std::vector<std::uint8_t> out(entry.size > 0 ? entry.size : 1);
  z_stream stream{};
  stream.next_in = packed.data();
  stream.avail_in = static_cast<uInt>(packed.size());
  stream.next_out = out.data();
  stream.avail_out = static_cast<uInt>(out.size());
  if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) throw std::runtime_error("A page could not be decompressed.");
  const int result = inflate(&stream, Z_FINISH);
  const std::size_t produced = stream.total_out;
  inflateEnd(&stream);
  if (result != Z_STREAM_END && result != Z_OK) {
    throw std::runtime_error("A page could not be decompressed (the archive may be damaged).");
  }
  out.resize(produced);
  return out;
}

}  // namespace rancha
