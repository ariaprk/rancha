// Epic manifest/chunk parsing and AES helpers (R10): binary manifest fields, zlib, AES-256 ECB/GCM, chunk decode.
#include <zlib.h>

#include <fstream>
#include <iterator>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/epic_manifest.h"
#include "rancha/sha1.h"

namespace {

std::array<uint8_t, 20> sha1Bytes(const std::vector<uint8_t>& data) {
  std::array<uint8_t, 20> out{};
  const std::string hex = rancha::sha1Hex(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
  for (int i = 0; i < 20; ++i) {
    auto hexVal = [](char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; };
    out[static_cast<std::size_t>(i)] = static_cast<uint8_t>((hexVal(hex[static_cast<std::size_t>(i * 2)]) << 4) |
                                                             hexVal(hex[static_cast<std::size_t>(i * 2 + 1)]));
  }
  return out;
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xff));
}
void putU64(std::vector<uint8_t>& out, uint64_t v) {
  for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xff));
}
void putU8(std::vector<uint8_t>& out, uint8_t v) { out.push_back(v); }
void putBytes(std::vector<uint8_t>& out, const uint8_t* data, std::size_t n) { out.insert(out.end(), data, data + n); }
void putString(std::vector<uint8_t>& out, const std::string& text) {
  if (text.empty()) {
    putU32(out, 0);
    return;
  }
  putU32(out, static_cast<uint32_t>(text.size() + 1));
  out.insert(out.end(), text.begin(), text.end());
  putU8(out, 0);
}

std::vector<uint8_t> compressed(const std::vector<uint8_t>& input) {
  uLongf size = compressBound(static_cast<uLong>(input.size()));
  std::vector<uint8_t> out(size);
  CHECK(compress2(out.data(), &size, input.data(), static_cast<uLong>(input.size()), Z_BEST_SPEED) == Z_OK);
  out.resize(size);
  return out;
}

}  // namespace

void testEpicManifest() {
  using namespace rancha::epic;

  // AES-256-ECB (FIPS-197 appendix C.3 vector).
  {
    std::array<uint8_t, 32> key{};
    for (int i = 0; i < 32; ++i) key[static_cast<std::size_t>(i)] = static_cast<uint8_t>(i);
    const uint8_t cipher[16] = {0x8e, 0xa2, 0xb7, 0xca, 0x51, 0x67, 0x45, 0xbf,
                                0xea, 0xfc, 0x49, 0x90, 0x4b, 0x49, 0x60, 0x89};
    uint8_t plain[16] = {};
    aes256EcbDecrypt(key, cipher, 16, plain);
    const uint8_t expected[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                  0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    CHECK(std::memcmp(plain, expected, 16) == 0);
  }

  // AES-256-GCM decrypt and tag check (vector generated with Python cryptography).
  {
    std::array<uint8_t, 32> key{};
    for (int i = 0; i < 32; ++i) key[static_cast<std::size_t>(i)] = static_cast<uint8_t>(i);
    uint8_t nonce[12];
    for (int i = 0; i < 12; ++i) nonce[i] = static_cast<uint8_t>(i);
    auto hex = [](const char* text) {
      std::vector<uint8_t> out;
      for (std::size_t i = 0; text[i] && text[i + 1]; i += 2) {
        auto val = [](char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; };
        out.push_back(static_cast<uint8_t>((val(text[i]) << 4) | val(text[i + 1])));
      }
      return out;
    };
    const std::vector<uint8_t> cipher = hex("0272bf78e588a375e427f2f8c5c90c08f0a2a7449c1a36124c029df13c");
    const std::vector<uint8_t> tag = hex("5349b67c1246817fa57f6a8ccde8fad8");
    std::vector<uint8_t> plain;
    CHECK(aes256GcmDecrypt(key, nonce, 12, cipher.data(), cipher.size(), tag.data(), plain));
    CHECK(std::string(plain.begin(), plain.end()) == "Epic manifest test plaintext!");
    std::vector<uint8_t> badTag = tag;
    badTag[0] ^= 1;
    CHECK(!aes256GcmDecrypt(key, nonce, 12, cipher.data(), cipher.size(), badTag.data(), plain));
  }

  // Chunk decoding: a version 4 uncompressed chunk and a compressed one.
  auto buildChunk = [](const std::vector<uint8_t>& payload, bool compress, const std::vector<uint8_t>& falseSha) {
    std::vector<uint8_t> data = payload;
    uint8_t storedAs = 0;
    if (compress) {
      data = compressed(payload);
      storedAs |= 1;
    }
    const auto sha = sha1Bytes(payload);
    std::vector<uint8_t> out;
    putU32(out, 0xB1FE3AA2u);
    putU32(out, 4);
    putU32(out, 98);
    putU32(out, static_cast<uint32_t>(data.size()));
    putU32(out, 0x11111111);
    putU32(out, 0x22222222);
    putU32(out, 0x33333333);
    putU32(out, 0x44444444);
    putU64(out, 0);
    putU8(out, storedAs);
    if (!falseSha.empty())
      putBytes(out, falseSha.data(), 20);
    else
      putBytes(out, sha.data(), 20);
    putU8(out, 3);
    putU32(out, static_cast<uint32_t>(payload.size()));
    putU32(out, 0);
    putU32(out, 0);
    putU32(out, 0);
    putU32(out, 0);
    putBytes(out, std::array<uint8_t, 16>{}.data(), 16);
    putBytes(out, data.data(), data.size());
    return out;
  };
  {
    const std::vector<uint8_t> payload = {'h', 'e', 'l', 'l', 'o'};
    const auto raw = buildChunk(payload, false, {});
    std::vector<uint8_t> out;
    std::string error;
    CHECK(decodeChunk(raw.data(), raw.size(), {}, nullptr, out, error));
    CHECK(out == payload);
    const auto zipped = buildChunk(payload, true, {});
    CHECK(decodeChunk(zipped.data(), zipped.size(), {}, nullptr, out, error));
    CHECK(out == payload);
    const auto bad = buildChunk(payload, false, std::vector<uint8_t>(20, 0));
    CHECK(!decodeChunk(bad.data(), bad.size(), {}, nullptr, out, error));
  }

  // Manifest parsing (uncompressed and zlib-compressed bodies).
  auto buildManifest = [](bool compressBody) {
    std::vector<uint8_t> body;
    // meta (dataVersion 0, featureLevel 18)
    const std::size_t metaStart = body.size();
    putU32(body, 0);
    putU8(body, 0);
    putU32(body, 18);
    putU8(body, 1);
    putU32(body, 7);
    putString(body, "Sugar");
    putString(body, "1.2.3");
    putString(body, "Sugar.exe");
    putString(body, "-epicportal");
    putU32(body, 0);
    putString(body, "");
    putString(body, "");
    putString(body, "");
    const uint32_t metaSize = static_cast<uint32_t>(body.size() - metaStart);
    for (int i = 0; i < 4; ++i) body[metaStart + static_cast<std::size_t>(i)] = static_cast<uint8_t>(metaSize >> (i * 8));

    // chunks
    const std::size_t cdlStart = body.size();
    putU32(body, 0);
    putU8(body, 0);
    putU32(body, 1);
    putU32(body, 0xAAAAAAAA);
    putU32(body, 0xBBBBBBBB);
    putU32(body, 0xCCCCCCCC);
    putU32(body, 0xDDDDDDDD);
    putU64(body, 0x0102030405060708ULL);
    putBytes(body, std::array<uint8_t, 20>{1, 2, 3}.data(), 20);
    putU8(body, 5);
    putU32(body, 5);
    putU64(body, 5);
    const uint32_t cdlSize = static_cast<uint32_t>(body.size() - cdlStart);
    for (int i = 0; i < 4; ++i) body[cdlStart + static_cast<std::size_t>(i)] = static_cast<uint8_t>(cdlSize >> (i * 8));

    // files
    const std::size_t fmlStart = body.size();
    putU32(body, 0);
    putU8(body, 0);
    putU32(body, 1);
    putString(body, "Game.exe");
    putString(body, "");
    putBytes(body, std::array<uint8_t, 20>{9, 9}.data(), 20);
    putU8(body, 4);
    putU32(body, 0);
    putU32(body, 1);
    putU32(body, 28);
    putU32(body, 0xAAAAAAAA);
    putU32(body, 0xBBBBBBBB);
    putU32(body, 0xCCCCCCCC);
    putU32(body, 0xDDDDDDDD);
    putU32(body, 1);
    putU32(body, 4);
    const uint32_t fmlSize = static_cast<uint32_t>(body.size() - fmlStart);
    for (int i = 0; i < 4; ++i) body[fmlStart + static_cast<std::size_t>(i)] = static_cast<uint8_t>(fmlSize >> (i * 8));

    // custom fields
    const std::size_t cfStart = body.size();
    putU32(body, 0);
    putU8(body, 0);
    putU32(body, 1);
    putString(body, "key");
    putString(body, "value");
    const uint32_t cfSize = static_cast<uint32_t>(body.size() - cfStart);
    for (int i = 0; i < 4; ++i) body[cfStart + static_cast<std::size_t>(i)] = static_cast<uint8_t>(cfSize >> (i * 8));

    const auto bodySha = sha1Bytes(body);
    std::vector<uint8_t> stored = body;
    uint8_t storedAs = 0;
    if (compressBody) {
      stored = compressed(body);
      storedAs = 1;
    }
    std::vector<uint8_t> out;
    putU32(out, 0x44BEC00Cu);
    putU32(out, 41);
    putU32(out, static_cast<uint32_t>(body.size()));
    putU32(out, static_cast<uint32_t>(stored.size()));
    putBytes(out, bodySha.data(), 20);
    putU8(out, storedAs);
    putU32(out, 18);
    putBytes(out, stored.data(), stored.size());
    return out;
  };
  for (bool compressBody : {false, true}) {
    const auto bytes = buildManifest(compressBody);
    Manifest manifest;
    std::string error;
    CHECK(manifest.parse(bytes.data(), bytes.size(), error));
    CHECK(manifest.meta.appName == "Sugar");
    CHECK(manifest.meta.buildVersion == "1.2.3");
    CHECK(manifest.meta.launchExe == "Sugar.exe");
    CHECK(manifest.meta.launchCommand == "-epicportal");
    CHECK(manifest.chunks.size() == 1);
    CHECK(manifest.files.size() == 1);
    CHECK(manifest.files[0].filename == "Game.exe");
    CHECK(manifest.files[0].chunkParts.size() == 1);
    CHECK(manifest.files[0].fileSize == 4);
    CHECK(manifest.customFields["key"] == "value");
    if (!manifest.chunks.empty()) {
      const ChunkInfo& chunk = manifest.chunks[0];
      CHECK(chunk.secretKey().empty());
      CHECK(chunk.path(18) == "ChunksV4/05/0102030405060708_AAAAAAAABBBBBBBBCCCCCCCCDDDDDDDD.chunk");
      CHECK(chunk.path(22).find("ChunksV5/plain/05/") == 0);
    }
  }

  // A damaged manifest is refused.
  {
    auto bytes = buildManifest(false);
    bytes[45] ^= 0xff;
    Manifest manifest;
    std::string error;
    CHECK(!manifest.parse(bytes.data(), bytes.size(), error));
  }

  // Real-format version 24 fixture (generated independently): compressed body, encrypted metadata/filenames
  // and a version 4 encrypted+compressed chunk.
  {
    auto readFixture = [](const char* name) {
      std::ifstream in(std::string(RANCHA_TEST_FIXTURES_DIR) + "/" + name, std::ios::binary);
      return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    const std::vector<uint8_t> manifestRaw = readFixture("epic_manifest_v24.bin");
    const std::vector<uint8_t> chunkRaw = readFixture("epic_chunk_v4.bin");
    CHECK(!manifestRaw.empty());
    CHECK(!chunkRaw.empty());
    const std::map<std::string, std::string> secrets = {
        {"112233445566778899AABBCCDDEEFF00", "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"},
        {"0102030405060708090A0B0C0D0E0F10", "202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f"},
    };
    Manifest manifest;
    std::string error;
    CHECK(manifest.parse(reinterpret_cast<const uint8_t*>(manifestRaw.data()),
                         manifestRaw.size(), error));
    CHECK(manifest.encrypted);
    CHECK(manifest.version == 24);
    CHECK(manifest.meta.featureLevel == 24);
    CHECK(manifest.meta.appName == "Sugar");
    CHECK(manifest.decrypt(secrets, error));
    CHECK(manifest.meta.launchExe == "Sugar.exe");
    CHECK(manifest.meta.launchCommand == "-epicportal");
    CHECK(manifest.files.size() == 1);
    if (!manifest.files.empty()) CHECK(manifest.files[0].filename == "Sugar.exe");
    CHECK(manifest.chunks.size() == 1);
    if (!manifest.chunks.empty()) {
      const ChunkInfo& chunk = manifest.chunks[0];
      const std::array<uint8_t, 20> expectedSha = sha1Bytes({'H', 'e', 'l', 'l', 'o', ' ', 'f', 'r', 'o', 'm', ' ',
                                                             'E', 'p', 'i', 'c', ' ', 'c', 'h', 'u', 'n', 'k', '!'});
      CHECK(chunk.shaHash == expectedSha);
      CHECK(chunk.secretKey() == "0102030405060708090A0B0C0D0E0F10");
      std::vector<uint8_t> decoded;
      std::string chunkError;
      CHECK(decodeChunk(reinterpret_cast<const uint8_t*>(chunkRaw.data()),
                        chunkRaw.size(), secrets, &chunk.shaHash, decoded, chunkError));
      CHECK(std::string(decoded.begin(), decoded.end()) == "Hello from Epic chunk!");
    }
  }
}
