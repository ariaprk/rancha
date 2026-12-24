#include "rancha/epic_manifest.h"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>

#include "rancha/sha1.h"

namespace rancha::epic {

namespace {

std::string hexUpper(const uint8_t* bytes, std::size_t size) {
  static const char kDigits[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(size * 2);
  for (std::size_t i = 0; i < size; ++i) {
    out.push_back(kDigits[bytes[i] >> 4]);
    out.push_back(kDigits[bytes[i] & 0x0f]);
  }
  return out;
}

std::string hexLower(const uint8_t* bytes, std::size_t size) {
  std::string out = hexUpper(bytes, size);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool decodeHex(const std::string& text, std::vector<uint8_t>& out) {
  if (text.empty() || text.size() % 2 != 0) return false;
  out.clear();
  out.reserve(text.size() / 2);
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (std::size_t i = 0; i < text.size(); i += 2) {
    const int hi = nibble(text[i]);
    const int lo = nibble(text[i + 1]);
    if (hi < 0 || lo < 0) return false;
    out.push_back(static_cast<uint8_t>((hi << 4) | lo));
  }
  return true;
}

std::string base64Url(const uint8_t* bytes, std::size_t size) {
  static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve(((size + 2) / 3) * 4);
  std::size_t i = 0;
  while (i + 2 < size) {
    const uint32_t v = (static_cast<uint32_t>(bytes[i]) << 16) | (static_cast<uint32_t>(bytes[i + 1]) << 8) |
                       bytes[i + 2];
    out.push_back(kTable[(v >> 18) & 63]);
    out.push_back(kTable[(v >> 12) & 63]);
    out.push_back(kTable[(v >> 6) & 63]);
    out.push_back(kTable[v & 63]);
    i += 3;
  }
  if (i + 1 == size) {
    const uint32_t v = static_cast<uint32_t>(bytes[i]) << 16;
    out.push_back(kTable[(v >> 18) & 63]);
    out.push_back(kTable[(v >> 12) & 63]);
  } else if (i + 2 == size) {
    const uint32_t v = (static_cast<uint32_t>(bytes[i]) << 16) | (static_cast<uint32_t>(bytes[i + 1]) << 8);
    out.push_back(kTable[(v >> 18) & 63]);
    out.push_back(kTable[(v >> 12) & 63]);
    out.push_back(kTable[(v >> 6) & 63]);
  }
  return out;
}

std::string guidWordHex(const std::array<uint32_t, 4>& guid, bool upper) {
  char part[16];
  std::string out;
  for (uint32_t word : guid) {
    std::snprintf(part, sizeof(part), upper ? "%08X" : "%08x", static_cast<unsigned>(word));
    out += part;
  }
  return out;
}

std::string packGuid(const std::array<uint32_t, 4>& guid) {
  std::string out(16, '\0');
  for (int i = 0; i < 4; ++i) {
    for (int b = 0; b < 4; ++b)
      out[static_cast<std::size_t>(i * 4 + b)] = static_cast<char>((guid[static_cast<std::size_t>(i)] >> (b * 8)) & 0xff);
  }
  return out;
}

std::string packU64(uint64_t value) {
  std::string out(8, '\0');
  for (int b = 0; b < 8; ++b) out[static_cast<std::size_t>(b)] = static_cast<char>((value >> (b * 8)) & 0xff);
  return out;
}

bool zlibDecompress(const uint8_t* data, std::size_t size, std::size_t expected, std::vector<uint8_t>& out,
                    std::string& error) {
  z_stream stream{};
  if (inflateInit(&stream) != Z_OK) {
    error = "Could not start zlib";
    return false;
  }
  stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
  stream.avail_in = static_cast<uInt>(std::min<std::size_t>(size, 0xffffffffu));
  out.clear();
  if (expected > 0 && expected < (std::size_t{1} << 31)) out.reserve(expected);
  uint8_t chunk[65536];
  int status = Z_OK;
  while (status == Z_OK) {
    stream.next_out = chunk;
    stream.avail_out = sizeof(chunk);
    status = inflate(&stream, Z_NO_FLUSH);
    const std::size_t produced = sizeof(chunk) - stream.avail_out;
    if (produced > 0) {
      if (out.size() + produced > (std::size_t{1} << 32)) {
        inflateEnd(&stream);
        error = "The compressed data is too large";
        return false;
      }
      out.insert(out.end(), chunk, chunk + produced);
    }
    if (status == Z_BUF_ERROR && stream.avail_in == 0) break;
  }
  inflateEnd(&stream);
  if (status != Z_STREAM_END) {
    error = "The compressed data is damaged";
    return false;
  }
  return true;
}

class Reader {
 public:
  Reader(const uint8_t* data, std::size_t size) : data_(data), size_(size) {}
  bool ok() const { return ok_; }
  std::size_t pos() const { return pos_; }
  std::size_t size() const { return size_; }
  bool seek(std::size_t at) {
    if (at > size_) {
      ok_ = false;
      return false;
    }
    pos_ = at;
    return true;
  }
  bool skip(std::size_t count) {
    if (!ok_ || count > size_ - pos_) {
      ok_ = false;
      return false;
    }
    pos_ += count;
    return true;
  }
  uint8_t u8() {
    if (!ok_ || pos_ + 1 > size_) {
      ok_ = false;
      return 0;
    }
    return data_[pos_++];
  }
  uint32_t u32() {
    if (!ok_ || pos_ + 4 > size_) {
      ok_ = false;
      return 0;
    }
    const uint32_t v = static_cast<uint32_t>(data_[pos_]) | (static_cast<uint32_t>(data_[pos_ + 1]) << 8) |
                       (static_cast<uint32_t>(data_[pos_ + 2]) << 16) |
                       (static_cast<uint32_t>(data_[pos_ + 3]) << 24);
    pos_ += 4;
    return v;
  }
  int32_t i32() { return static_cast<int32_t>(u32()); }
  uint64_t u64() {
    const uint64_t lo = u32();
    const uint64_t hi = u32();
    return lo | (hi << 32);
  }
  int64_t i64() { return static_cast<int64_t>(u64()); }
  bool bytes(uint8_t* out, std::size_t count) {
    if (!ok_ || pos_ + count > size_) {
      ok_ = false;
      return false;
    }
    std::memcpy(out, data_ + pos_, count);
    pos_ += count;
    return true;
  }
  std::string fstring() {
    const int32_t length = i32();
    if (!ok_) return {};
    if (length == 0) return {};
    if (length > 0) {
      const std::size_t count = static_cast<std::size_t>(length);
      if (count > 1) {
        if (!skip(0)) return {};
        if (pos_ + count > size_) {
          ok_ = false;
          return {};
        }
        std::string out(reinterpret_cast<const char*>(data_ + pos_), count - 1);
        pos_ += count;
        return out;
      }
      if (!skip(1)) return {};
      return {};
    }
    const std::size_t chars = static_cast<std::size_t>(-static_cast<int64_t>(length));
    if (chars > (std::size_t{1} << 30) || pos_ + chars * 2 > size_) {
      ok_ = false;
      return {};
    }
    std::string out;
    out.reserve(chars);
    for (std::size_t i = 0; i < chars; ++i) {
      const uint16_t u = static_cast<uint16_t>(data_[pos_] | (data_[pos_ + 1] << 8));
      pos_ += 2;
      if (u == 0) break;
      uint32_t cp = u;
      if (u >= 0xd800 && u < 0xdc00 && i + 1 < chars) {
        const uint16_t lo = static_cast<uint16_t>(data_[pos_] | (data_[pos_ + 1] << 8));
        if (lo >= 0xdc00 && lo < 0xe000) {
          pos_ += 2;
          cp = 0x10000 + ((static_cast<uint32_t>(u) - 0xd800) << 10) + (lo - 0xdc00);
          ++i;
        }
      }
      if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
      } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
      } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
      } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
      }
    }
    return out;
  }

 private:
  const uint8_t* data_ = nullptr;
  std::size_t size_ = 0;
  std::size_t pos_ = 0;
  bool ok_ = true;
};

// ---- AES-256 and GCM (original implementation from FIPS-197 / NIST SP 800-38D) ----

constexpr int kAesNk = 8;
constexpr int kAesNr = 14;

struct AesTables {
  uint8_t sbox[256]{};
  uint8_t invSbox[256]{};
  AesTables() {
    auto rotl8 = [](uint8_t v, int n) { return static_cast<uint8_t>((v << n) | (v >> (8 - n))); };
    auto mul = [](uint8_t a, uint8_t b) {
      uint8_t p = 0;
      for (int i = 0; i < 8; ++i) {
        if (b & 1) p ^= a;
        const uint8_t hi = static_cast<uint8_t>(a & 0x80);
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1b;
        b >>= 1;
      }
      return p;
    };
    auto inverse = [&mul](uint8_t a) {
      if (a == 0) return static_cast<uint8_t>(0);
      uint8_t result = 1;
      uint8_t base = a;
      int exp = 254;
      while (exp > 0) {
        if (exp & 1) result = mul(result, base);
        base = mul(base, base);
        exp >>= 1;
      }
      return result;
    };
    for (int i = 0; i < 256; ++i) {
      const uint8_t inv = inverse(static_cast<uint8_t>(i));
      const uint8_t s = static_cast<uint8_t>(inv ^ rotl8(inv, 1) ^ rotl8(inv, 2) ^ rotl8(inv, 3) ^
                                             rotl8(inv, 4) ^ 0x63);
      sbox[i] = s;
      invSbox[s] = static_cast<uint8_t>(i);
    }
  }
};

const AesTables& aesTables() {
  static const AesTables tables;
  return tables;
}

inline uint8_t gmul(uint8_t a, uint8_t b) {
  uint8_t p = 0;
  for (int i = 0; i < 8; ++i) {
    if (b & 1) p ^= a;
    const uint8_t hi = static_cast<uint8_t>(a & 0x80);
    a = static_cast<uint8_t>(a << 1);
    if (hi) a ^= 0x1b;
    b >>= 1;
  }
  return p;
}

struct AesKey {
  uint32_t words[60]{};
};

void expandKey(const std::array<uint8_t, 32>& key, AesKey& out) {
  const auto& tables = aesTables();
  for (int i = 0; i < kAesNk; ++i) {
    out.words[i] = (static_cast<uint32_t>(key[static_cast<std::size_t>(i * 4)]) << 24) |
                   (static_cast<uint32_t>(key[static_cast<std::size_t>(i * 4 + 1)]) << 16) |
                   (static_cast<uint32_t>(key[static_cast<std::size_t>(i * 4 + 2)]) << 8) |
                   key[static_cast<std::size_t>(i * 4 + 3)];
  }
  uint8_t rcon = 1;
  for (int i = kAesNk; i < 4 * (kAesNr + 1); ++i) {
    uint32_t temp = out.words[i - 1];
    if (i % kAesNk == 0) {
      temp = (temp << 8) | (temp >> 24);
      temp = (static_cast<uint32_t>(tables.sbox[(temp >> 24) & 0xff]) << 24) |
             (static_cast<uint32_t>(tables.sbox[(temp >> 16) & 0xff]) << 16) |
             (static_cast<uint32_t>(tables.sbox[(temp >> 8) & 0xff]) << 8) |
             tables.sbox[temp & 0xff];
      temp ^= static_cast<uint32_t>(rcon) << 24;
      rcon = gmul(rcon, 2);
    } else if (i % kAesNk == 4) {
      temp = (static_cast<uint32_t>(tables.sbox[(temp >> 24) & 0xff]) << 24) |
             (static_cast<uint32_t>(tables.sbox[(temp >> 16) & 0xff]) << 16) |
             (static_cast<uint32_t>(tables.sbox[(temp >> 8) & 0xff]) << 8) |
             tables.sbox[temp & 0xff];
    }
    out.words[i] = out.words[i - kAesNk] ^ temp;
  }
}

void addRoundKey(uint8_t state[16], const AesKey& key, int round) {
  for (int c = 0; c < 4; ++c) {
    const uint32_t w = key.words[round * 4 + c];
    state[4 * c] ^= static_cast<uint8_t>(w >> 24);
    state[4 * c + 1] ^= static_cast<uint8_t>(w >> 16);
    state[4 * c + 2] ^= static_cast<uint8_t>(w >> 8);
    state[4 * c + 3] ^= static_cast<uint8_t>(w);
  }
}

void aesEncryptBlock(const AesKey& key, const uint8_t in[16], uint8_t out[16]) {
  const auto& tables = aesTables();
  uint8_t state[16];
  std::memcpy(state, in, 16);
  addRoundKey(state, key, 0);
  for (int round = 1; round <= kAesNr; ++round) {
    for (int i = 0; i < 16; ++i) state[i] = tables.sbox[state[i]];
    uint8_t shifted[16];
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 4; ++c) shifted[4 * c + r] = state[4 * ((c + r) & 3) + r];
    std::memcpy(state, shifted, 16);
    if (round != kAesNr) {
      for (int c = 0; c < 4; ++c) {
        const uint8_t a0 = state[4 * c], a1 = state[4 * c + 1], a2 = state[4 * c + 2], a3 = state[4 * c + 3];
        state[4 * c] = gmul(a0, 2) ^ gmul(a1, 3) ^ a2 ^ a3;
        state[4 * c + 1] = a0 ^ gmul(a1, 2) ^ gmul(a2, 3) ^ a3;
        state[4 * c + 2] = a0 ^ a1 ^ gmul(a2, 2) ^ gmul(a3, 3);
        state[4 * c + 3] = gmul(a0, 3) ^ a1 ^ a2 ^ gmul(a3, 2);
      }
    }
    addRoundKey(state, key, round);
  }
  std::memcpy(out, state, 16);
}

void aesDecryptBlock(const AesKey& key, const uint8_t in[16], uint8_t out[16]) {
  const auto& tables = aesTables();
  uint8_t state[16];
  std::memcpy(state, in, 16);
  addRoundKey(state, key, kAesNr);
  for (int round = kAesNr - 1; round >= 0; --round) {
    uint8_t shifted[16];
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 4; ++c) shifted[4 * c + r] = state[4 * ((c - r + 4) & 3) + r];
    for (int i = 0; i < 16; ++i) state[i] = tables.invSbox[shifted[i]];
    addRoundKey(state, key, round);
    if (round != 0) {
      for (int c = 0; c < 4; ++c) {
        const uint8_t a0 = state[4 * c], a1 = state[4 * c + 1], a2 = state[4 * c + 2], a3 = state[4 * c + 3];
        state[4 * c] = gmul(a0, 14) ^ gmul(a1, 11) ^ gmul(a2, 13) ^ gmul(a3, 9);
        state[4 * c + 1] = gmul(a0, 9) ^ gmul(a1, 14) ^ gmul(a2, 11) ^ gmul(a3, 13);
        state[4 * c + 2] = gmul(a0, 13) ^ gmul(a1, 9) ^ gmul(a2, 14) ^ gmul(a3, 11);
        state[4 * c + 3] = gmul(a0, 11) ^ gmul(a1, 13) ^ gmul(a2, 9) ^ gmul(a3, 14);
      }
    }
  }
  std::memcpy(out, state, 16);
}

void ghashMultiply(const uint8_t x[16], const uint8_t h[16], uint8_t out[16]) {
  uint8_t z[16] = {};
  uint8_t v[16];
  std::memcpy(v, h, 16);
  for (int i = 0; i < 128; ++i) {
    if ((x[i / 8] >> (7 - (i % 8))) & 1) {
      for (int j = 0; j < 16; ++j) z[j] ^= v[j];
    }
    const bool lsb = (v[15] & 1) != 0;
    for (int j = 15; j > 0; --j) v[j] = static_cast<uint8_t>((v[j] >> 1) | (v[j - 1] << 7));
    v[0] >>= 1;
    if (lsb) v[0] ^= 0xe1;
  }
  std::memcpy(out, z, 16);
}

void ghash(const uint8_t* h, const uint8_t* data, std::size_t len, uint8_t out[16]) {
  uint8_t y[16] = {};
  std::size_t pos = 0;
  while (pos < len) {
    uint8_t block[16] = {};
    const std::size_t take = std::min<std::size_t>(16, len - pos);
    std::memcpy(block, data + pos, take);
    for (int i = 0; i < 16; ++i) y[i] ^= block[i];
    ghashMultiply(y, h, y);
    pos += take;
  }
  uint8_t lengths[16] = {};
  const uint64_t bits = static_cast<uint64_t>(len) * 8;
  for (int b = 0; b < 8; ++b) lengths[8 + b] = static_cast<uint8_t>(bits >> (56 - b * 8));
  for (int i = 0; i < 16; ++i) y[i] ^= lengths[i];
  ghashMultiply(y, h, out);
}

void deriveJ0(const uint8_t h[16], const uint8_t* nonce, std::size_t nonceSize, uint8_t j0[16]) {
  if (nonceSize == 12) {
    std::memcpy(j0, nonce, 12);
    j0[12] = j0[13] = j0[14] = 0;
    j0[15] = 1;
    return;
  }
  uint8_t block[16] = {};
  uint8_t y[16] = {};
  std::size_t pos = 0;
  while (pos < nonceSize) {
    const std::size_t take = std::min<std::size_t>(16, nonceSize - pos);
    std::memset(block, 0, 16);
    std::memcpy(block, nonce + pos, take);
    for (int i = 0; i < 16; ++i) y[i] ^= block[i];
    ghashMultiply(y, h, y);
    pos += take;
  }
  std::memset(block, 0, 16);
  const uint64_t bits = static_cast<uint64_t>(nonceSize) * 8;
  for (int b = 0; b < 8; ++b) block[8 + b] = static_cast<uint8_t>(bits >> (56 - b * 8));
  for (int i = 0; i < 16; ++i) y[i] ^= block[i];
  ghashMultiply(y, h, j0);
}

class ManifestSecretLookup {
 public:
  explicit ManifestSecretLookup(const std::map<std::string, std::string>& secrets) : secrets_(secrets) {}
  bool keyFor(const std::string& guidKey, std::array<uint8_t, 32>& key) const {
    for (const auto& [name, value] : secrets_) {
      if (!equalNoCase(name, guidKey)) continue;
      std::vector<uint8_t> bytes;
      if (!decodeHex(value, bytes) || bytes.size() != 32) return false;
      std::memcpy(key.data(), bytes.data(), 32);
      return true;
    }
    return false;
  }
  bool anyKey(std::array<uint8_t, 32>& key) const {
    for (const auto& [name, value] : secrets_) {
      (void)name;
      std::vector<uint8_t> bytes;
      if (!decodeHex(value, bytes) || bytes.size() != 32) continue;
      std::memcpy(key.data(), bytes.data(), 32);
      return true;
    }
    return false;
  }

 private:
  static bool equalNoCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
      if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
        return false;
    return true;
  }
  const std::map<std::string, std::string>& secrets_;
};

// ---- binary helpers ----

std::array<uint32_t, 4> readGuid(Reader& reader) {
  std::array<uint32_t, 4> guid{};
  for (int i = 0; i < 4; ++i) guid[static_cast<std::size_t>(i)] = reader.u32();
  return guid;
}

bool parseMeta(Reader& reader, ManifestMeta& meta, std::string& error) {
  const std::size_t start = reader.pos();
  const uint32_t declared = reader.u32();
  meta.dataVersion = reader.u8();
  meta.featureLevel = reader.u32();
  meta.isFileData = reader.u8() == 1;
  meta.appId = reader.u32();
  meta.appName = reader.fstring();
  meta.buildVersion = reader.fstring();
  meta.launchExe = reader.fstring();
  meta.launchCommand = reader.fstring();
  const uint32_t prereqCount = reader.u32();
  if (!reader.ok() || prereqCount > 4096) {
    error = "The manifest metadata is damaged";
    return false;
  }
  for (uint32_t i = 0; i < prereqCount; ++i) meta.prereqIds.push_back(reader.fstring());
  meta.prereqName = reader.fstring();
  meta.prereqPath = reader.fstring();
  meta.prereqArgs = reader.fstring();
  if (meta.dataVersion >= 1) meta.buildId = reader.fstring();
  if (meta.dataVersion >= 2) {
    meta.uninstallActionPath = reader.fstring();
    meta.uninstallActionArgs = reader.fstring();
  }
  if (!reader.ok()) {
    error = "The manifest metadata is damaged";
    return false;
  }
  if (declared > 0 && start + declared <= reader.size())
    reader.seek(start + declared);
  else
    reader.seek(reader.pos());
  return true;
}

bool parseChunks(Reader& reader, uint32_t manifestVersion, std::vector<ChunkInfo>& chunks, std::string& error) {
  const std::size_t start = reader.pos();
  const uint32_t declared = reader.u32();
  reader.u8();  // version
  const uint32_t count = reader.u32();
  if (!reader.ok() || count > 4000000) {
    error = "The manifest chunk list is damaged";
    return false;
  }
  chunks.assign(count, {});
  for (ChunkInfo& chunk : chunks) chunk.guid = readGuid(reader);
  for (ChunkInfo& chunk : chunks) chunk.hash = reader.u64();
  for (ChunkInfo& chunk : chunks) reader.bytes(chunk.shaHash.data(), 20);
  for (ChunkInfo& chunk : chunks) chunk.groupNum = reader.u8();
  for (ChunkInfo& chunk : chunks) chunk.windowSize = reader.u32();
  for (ChunkInfo& chunk : chunks) chunk.fileSize = reader.i64();
  if (manifestVersion >= 22) {
    for (ChunkInfo& chunk : chunks) chunk.secretGuid = readGuid(reader);
    for (ChunkInfo& chunk : chunks) chunk.windowSizeCompressed = reader.u32();
    for (ChunkInfo& chunk : chunks) reader.bytes(chunk.encryptionTag.data(), 16);
  }
  if (!reader.ok()) {
    error = "The manifest chunk list is damaged";
    return false;
  }
  if (declared > 0 && start + declared <= reader.size())
    reader.seek(start + declared);
  else
    reader.seek(reader.pos());
  return true;
}

bool parseFiles(Reader& reader, std::vector<FileEntry>& files, std::string& error) {
  const std::size_t start = reader.pos();
  const uint32_t declared = reader.u32();
  const uint8_t version = reader.u8();
  const uint32_t count = reader.u32();
  if (!reader.ok() || count > 2000000) {
    error = "The manifest file list is damaged";
    return false;
  }
  files.assign(count, {});
  for (FileEntry& file : files) file.filename = reader.fstring();
  for (FileEntry& file : files) file.symlinkTarget = reader.fstring();
  for (FileEntry& file : files) reader.bytes(file.hash.data(), 20);
  for (FileEntry& file : files) file.flags = reader.u8();
  for (FileEntry& file : files) {
    const uint32_t tagCount = reader.u32();
    if (!reader.ok() || tagCount > 4096) {
      error = "The manifest file list is damaged";
      return false;
    }
    for (uint32_t i = 0; i < tagCount; ++i) file.installTags.push_back(reader.fstring());
  }
  for (FileEntry& file : files) {
    const uint32_t partCount = reader.u32();
    if (!reader.ok() || partCount > 2000000) {
      error = "The manifest file list is damaged";
      return false;
    }
    uint32_t offset = 0;
    file.chunkParts.reserve(partCount);
    for (uint32_t i = 0; i < partCount; ++i) {
      const std::size_t partStart = reader.pos();
      const uint32_t size = reader.u32();
      ChunkPart part;
      part.guid = readGuid(reader);
      part.offset = reader.u32();
      part.size = reader.u32();
      part.fileOffset = offset;
      if (!reader.ok() || size < 28) {
        error = "The manifest chunk part is damaged";
        return false;
      }
      if (size > 28) reader.skip(size - 28);
      file.chunkParts.push_back(part);
      if (offset > UINT32_MAX - part.size) {
        error = "The manifest file size overflows";
        return false;
      }
      offset += part.size;
      if (!reader.ok()) {
        error = "The manifest file list is damaged";
        return false;
      }
      (void)partStart;
    }
    file.fileSize = offset;
  }
  if (version >= 1) {
    for (FileEntry& file : files) {
      const uint32_t hasMd5 = reader.u32();
      if (!reader.ok()) {
        error = "The manifest file list is damaged";
        return false;
      }
      if (hasMd5 != 0) {
        file.hasMd5 = true;
        reader.bytes(file.md5.data(), 16);
      }
    }
    for (FileEntry& file : files) file.mimeType = reader.fstring();
  }
  if (version >= 2) {
    for (FileEntry& file : files) reader.bytes(file.sha256.data(), 32);
  }
  if (!reader.ok()) {
    error = "The manifest file list is damaged";
    return false;
  }
  if (declared > 0 && start + declared <= reader.size())
    reader.seek(start + declared);
  else
    reader.seek(reader.pos());
  return true;
}

bool parseCustomFields(Reader& reader, std::map<std::string, std::string>& fields, std::string& error) {
  const std::size_t start = reader.pos();
  const uint32_t declared = reader.u32();
  reader.u8();  // version
  const uint32_t count = reader.u32();
  if (!reader.ok() || count > 65536) {
    error = "The manifest custom fields are damaged";
    return false;
  }
  std::vector<std::string> keys, values;
  keys.reserve(count);
  values.reserve(count);
  for (uint32_t i = 0; i < count; ++i) keys.push_back(reader.fstring());
  for (uint32_t i = 0; i < count; ++i) values.push_back(reader.fstring());
  if (!reader.ok()) {
    error = "The manifest custom fields are damaged";
    return false;
  }
  for (uint32_t i = 0; i < count; ++i) fields[keys[i]] = values[i];
  if (declared > 0 && start + declared <= reader.size())
    reader.seek(start + declared);
  else
    reader.seek(reader.pos());
  return true;
}

}  // namespace

std::string ChunkInfo::secretKey() const {
  bool any = false;
  for (uint32_t v : secretGuid) any |= v != 0;
  if (!any) return {};
  return guidWordHex(secretGuid, true);
}

std::string ChunkInfo::guidKey() const {
  const std::string packed = packGuid(guid);
  return hexLower(reinterpret_cast<const uint8_t*>(packed.data()), packed.size());
}

std::string ChunkPart::guidKey() const {
  const std::string packed = packGuid(guid);
  return hexLower(reinterpret_cast<const uint8_t*>(packed.data()), packed.size());
}

std::string ChunkInfo::path(int manifestVersion) const {
  const char* dir = "Chunks";
  if (manifestVersion >= 22)
    dir = "ChunksV5";
  else if (manifestVersion >= 15)
    dir = "ChunksV4";
  else if (manifestVersion >= 6)
    dir = "ChunksV3";
  else if (manifestVersion >= 3)
    dir = "ChunksV2";
  char prefix[128];
  if (manifestVersion >= 22) {
    const std::string secretPacked = packGuid(secretGuid);
    bool secretZero = true;
    for (char c : secretPacked) secretZero &= c == 0;
    const std::string secretPart =
        secretZero ? std::string("plain")
                   : base64Url(reinterpret_cast<const uint8_t*>(secretPacked.data()), secretPacked.size());
    const std::string hashPacked = packU64(hash);
    const std::string hashPart = base64Url(reinterpret_cast<const uint8_t*>(hashPacked.data()), hashPacked.size());
    const std::string guidPacked = packGuid(guid);
    const std::string guidPart = base64Url(reinterpret_cast<const uint8_t*>(guidPacked.data()), guidPacked.size());
    std::snprintf(prefix, sizeof(prefix), "%s/%s/%02u/%s_%s.chunk", dir, secretPart.c_str(),
                  static_cast<unsigned>(groupNum % 100), hashPart.c_str(), guidPart.c_str());
  } else {
    std::string guidText;
    char part[16];
    for (uint32_t word : guid) {
      std::snprintf(part, sizeof(part), "%08X", static_cast<unsigned>(word));
      guidText += part;
    }
    std::snprintf(prefix, sizeof(prefix), "%s/%02u/%016llX_%s.chunk", dir,
                  static_cast<unsigned>(groupNum % 100), static_cast<unsigned long long>(hash), guidText.c_str());
  }
  return prefix;
}

bool Manifest::parse(const uint8_t* data, std::size_t size, std::string& error) {
  if (!data || size < 41) {
    error = "The manifest is too small";
    return false;
  }
  Reader header(data, size);
  if (header.u32() != 0x44BEC00Cu) {
    error = "The manifest header magic does not match";
    return false;
  }
  headerSize = header.u32();
  sizeUncompressed = header.u32();
  sizeCompressed = header.u32();
  header.bytes(shaHash.data(), 20);
  storedAs = header.u8();
  version = header.u32();
  if (version >= 22) {
    secretGuid = readGuid(header);
    header.bytes(encryptionTag.data(), 16);
  }
  if (!header.ok() || headerSize < header.pos() || headerSize > size) {
    error = "The manifest header is damaged";
    return false;
  }
  compressed = (storedAs & 0x1) != 0;
  encrypted = (storedAs & 0x2) != 0;
  const uint8_t* body = data + headerSize;
  const std::size_t bodySize = size - headerSize;
  std::vector<uint8_t> decompressed;
  const uint8_t* bodyData = body;
  std::size_t bodyLen = bodySize;
  if (compressed) {
    if (!zlibDecompress(body, bodySize, sizeUncompressed, decompressed, error)) return false;
    bodyData = decompressed.data();
    bodyLen = decompressed.size();
  }
  const std::string computed = sha1Hex(std::string_view(reinterpret_cast<const char*>(bodyData), bodyLen));
  const std::string expected = hexLower(shaHash.data(), shaHash.size());
  if (!expected.empty() && computed != expected) {
    error = "The manifest body hash does not match";
    return false;
  }
  Reader reader(bodyData, bodyLen);
  if (!parseMeta(reader, meta, error)) return false;
  if (!parseChunks(reader, meta.featureLevel, chunks, error)) return false;
  if (!parseFiles(reader, files, error)) return false;
  if (!parseCustomFields(reader, customFields, error)) return false;
  if (encrypted) {
    // EncryptedData block (feature level 24+). The metadata launch fields and file names live encrypted inside it.
    if (reader.pos() + 9 <= reader.size()) {
      const std::size_t edStart = reader.pos();
      const uint32_t edSize = reader.u32();
      reader.skip(1);  // version
      const uint32_t cipherSize = reader.u32();
      const std::size_t cipherRegionStart = reader.pos();
      if (!reader.ok() || edSize < 9 || edStart + edSize > reader.size() || cipherSize < 4 ||
          cipherRegionStart + cipherSize > reader.size()) {
        error = "The manifest encrypted data is damaged";
        return false;
      }
      reader.u32();  // encrypted header size
      reader.skip(4);  // encrypted header version
      const uint8_t edhStored = reader.u8();
      reader.skip(4);  // data_uncompressed
      reader.skip(4);  // data_compressed
      const uint32_t ivLen = reader.u32();
      if (!reader.ok() || ivLen > 1024) {
        error = "The manifest encrypted header is damaged";
        return false;
      }
      std::vector<uint8_t> iv(ivLen);
      if (ivLen > 0) reader.bytes(iv.data(), ivLen);
      if (!reader.ok() || reader.pos() - cipherRegionStart + 4 > cipherSize) {
        error = "The manifest encrypted header is damaged";
        return false;
      }
      const uint32_t cipherLen = reader.u32();
      if (!reader.ok() || reader.pos() - cipherRegionStart + cipherLen > cipherSize) {
        error = "The manifest encrypted data is damaged";
        return false;
      }
      std::vector<uint8_t> cipher(cipherLen);
      reader.bytes(cipher.data(), cipherLen);
      if (!reader.ok()) {
        error = "The manifest encrypted data is damaged";
        return false;
      }
      encryptedIv_ = std::move(iv);
      encryptedPayload_ = std::move(cipher);
      encryptedPayloadCompressed_ = (edhStored & 0x1) != 0;
      reader.seek(edStart + edSize);
    }
  }
  if (!reader.ok()) {
    error = "The manifest body is damaged";
    return false;
  }
  return true;
}

bool Manifest::decrypt(const std::map<std::string, std::string>& secrets, std::string& error) {
  if (!encrypted) return true;
  if (version < 22 || encryptedPayload_.empty()) {
    error = "This encrypted manifest is not supported";
    return false;
  }
  const std::string keyText = guidWordHex(secretGuid, true);
  std::array<uint8_t, 32> key{};
  ManifestSecretLookup lookup(secrets);
  if (!lookup.keyFor(keyText, key)) {
    error = "The secret key of this manifest is missing";
    return false;
  }
  std::vector<uint8_t> plain;
  if (!aes256GcmDecrypt(key, encryptedIv_.data(), encryptedIv_.size(), encryptedPayload_.data(),
                        encryptedPayload_.size(), encryptionTag.data(), plain)) {
    error = "Could not decrypt the manifest";
    return false;
  }
  if (encryptedPayloadCompressed_) {
    std::vector<uint8_t> unzipped;
    std::string zError;
    if (!zlibDecompress(plain.data(), plain.size(), 0, unzipped, zError)) {
      error = zError;
      return false;
    }
    plain = std::move(unzipped);
  }
  Reader reader(plain.data(), plain.size());
  meta.launchExe = reader.fstring();
  meta.launchCommand = reader.fstring();
  const uint32_t prereqCount = reader.u32();
  if (!reader.ok() || prereqCount > 4096) {
    error = "The decrypted manifest metadata is damaged";
    return false;
  }
  meta.prereqIds.clear();
  for (uint32_t i = 0; i < prereqCount; ++i) meta.prereqIds.push_back(reader.fstring());
  meta.prereqName = reader.fstring();
  meta.prereqPath = reader.fstring();
  meta.prereqArgs = reader.fstring();
  meta.uninstallActionPath = reader.fstring();
  meta.uninstallActionArgs = reader.fstring();
  for (FileEntry& file : files) file.filename = reader.fstring();
  for (FileEntry& file : files) file.symlinkTarget = reader.fstring();
  if (!reader.ok()) {
    error = "The decrypted manifest is damaged";
    return false;
  }
  storedAs = static_cast<uint8_t>(storedAs & ~0x2u);
  encrypted = false;
  secretGuid = {};
  encryptionTag = {};
  encryptedIv_.clear();
  encryptedPayload_.clear();
  return true;
}

bool aes256GcmDecrypt(const std::array<uint8_t, 32>& key, const uint8_t* nonce, std::size_t nonceSize,
                      const uint8_t* ciphertext, std::size_t cipherLen, const uint8_t* tag,
                      std::vector<uint8_t>& out) {
  if (!nonce || (cipherLen > 0 && !ciphertext) || !tag) return false;
  AesKey aes;
  expandKey(key, aes);
  uint8_t h[16] = {};
  aesEncryptBlock(aes, h, h);
  uint8_t j0[16];
  deriveJ0(h, nonce, nonceSize, j0);
  out.resize(cipherLen);
  uint8_t counter[16];
  std::memcpy(counter, j0, 16);
  uint8_t keystream[16];
  for (std::size_t offset = 0; offset < cipherLen; offset += 16) {
    uint32_t last = (static_cast<uint32_t>(counter[12]) << 24) | (static_cast<uint32_t>(counter[13]) << 16) |
                    (static_cast<uint32_t>(counter[14]) << 8) | counter[15];
    ++last;
    counter[12] = static_cast<uint8_t>(last >> 24);
    counter[13] = static_cast<uint8_t>(last >> 16);
    counter[14] = static_cast<uint8_t>(last >> 8);
    counter[15] = static_cast<uint8_t>(last);
    aesEncryptBlock(aes, counter, keystream);
    const std::size_t take = std::min<std::size_t>(16, cipherLen - offset);
    for (std::size_t i = 0; i < take; ++i) out[offset + i] = ciphertext[offset + i] ^ keystream[i];
  }
  uint8_t s[16];
  ghash(h, ciphertext, cipherLen, s);
  uint8_t expectedTag[16];
  aesEncryptBlock(aes, j0, expectedTag);
  for (int i = 0; i < 16; ++i) expectedTag[i] ^= s[i];
  uint8_t diff = 0;
  for (int i = 0; i < 16; ++i) diff |= static_cast<uint8_t>(expectedTag[i] ^ tag[i]);
  if (diff != 0) {
    out.clear();
    return false;
  }
  return true;
}

void aes256EcbDecrypt(const std::array<uint8_t, 32>& key, const uint8_t* input, std::size_t size, uint8_t* out) {
  AesKey aes;
  expandKey(key, aes);
  for (std::size_t offset = 0; offset + 16 <= size; offset += 16) aesDecryptBlock(aes, input + offset, out + offset);
  const std::size_t rest = size % 16;
  if (rest > 0) std::memcpy(out + size - rest, input + size - rest, rest);
}

bool decodeChunk(const uint8_t* data, std::size_t size, const std::map<std::string, std::string>& secrets,
                 const std::array<uint8_t, 20>* expectedSha, std::vector<uint8_t>& out, std::string& error) {
  if (!data || size < 41) {
    error = "The chunk is too small";
    return false;
  }
  Reader reader(data, size);
  if (reader.u32() != 0xB1FE3AA2u) {
    error = "The chunk magic does not match";
    return false;
  }
  const uint32_t version = reader.u32();
  const uint32_t headerSize = reader.u32();
  const uint32_t compressedSize = reader.u32();
  (void)readGuid(reader);
  (void)reader.u64();  // rolling hash
  const uint8_t storedAs = reader.u8();
  std::array<uint8_t, 20> shaHash{};
  bool hasSha = false;
  if (version >= 2) {
    reader.bytes(shaHash.data(), 20);
    hasSha = true;
    reader.u8();  // hash type
  }
  uint32_t uncompressedSize = 0;
  if (version >= 3) uncompressedSize = reader.u32();
  std::array<uint32_t, 4> secretGuid{};
  std::array<uint8_t, 16> encryptionTag{};
  if (version >= 4) {
    secretGuid = readGuid(reader);
    reader.bytes(encryptionTag.data(), 16);
  }
  if (!reader.ok() || headerSize < reader.pos() || headerSize > size || compressedSize > size - headerSize) {
    error = "The chunk header is damaged";
    return false;
  }
  const uint8_t* payload = data + headerSize;
  std::vector<uint8_t> working;
  if (storedAs & 0x2) {
    std::array<uint8_t, 32> key{};
    ManifestSecretLookup lookup(secrets);
    if (version >= 4) {
      const std::string guidKey = guidWordHex(secretGuid, true);
      if (!lookup.keyFor(guidKey, key)) {
        error = "The secret key of this chunk is missing";
        return false;
      }
      // AES-GCM nonce is the first 12 bytes of the chunk's SHA-1 (per chunk header v4).
      if (!hasSha) {
        error = "The chunk has no SHA-1 to decrypt with";
        return false;
      }
      std::vector<uint8_t> plain;
      if (!aes256GcmDecrypt(key, shaHash.data(), 12, payload, compressedSize, encryptionTag.data(), plain)) {
        error = "Could not decrypt the chunk";
        return false;
      }
      working = std::move(plain);
    } else {
      if (!lookup.anyKey(key)) {
        error = "The secret key of this chunk is missing";
        return false;
      }
      working.resize(compressedSize);
      aes256EcbDecrypt(key, payload, compressedSize, working.data());
    }
  } else {
    working.assign(payload, payload + compressedSize);
  }
  if (storedAs & 0x1) {
    std::vector<uint8_t> unzipped;
    std::string zError;
    if (!zlibDecompress(working.data(), working.size(), uncompressedSize, unzipped, zError)) {
      error = zError;
      return false;
    }
    out = std::move(unzipped);
  } else {
    out = std::move(working);
  }
  if (hasSha) {
    const std::string computed = sha1Hex(std::string_view(reinterpret_cast<const char*>(out.data()), out.size()));
    const std::string expected = hexLower(shaHash.data(), shaHash.size());
    if (computed != expected) {
      error = "The chunk hash does not match";
      out.clear();
      return false;
    }
  }
  if (expectedSha) {
    const std::string computed = sha1Hex(std::string_view(reinterpret_cast<const char*>(out.data()), out.size()));
    const std::string expected = hexLower(expectedSha->data(), expectedSha->size());
    if (computed != expected) {
      error = "The chunk hash does not match the manifest";
      out.clear();
      return false;
    }
  }
  return true;
}

}  // namespace rancha::epic
