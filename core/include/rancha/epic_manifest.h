#pragma once
// EPIC GAMES MANIFESTS AND CHUNKS (R10): parse the binary build manifest Epic's launcher service hands out and
// decode the downloaded chunks (AES-GCM / AES-ECB, zlib). Original code written for Rancha; the file formats and
// endpoints were checked against public Epic launcher protocol references (the Irori launcher and Legendary's
// manifest/chunk documentation). No GPL code was copied.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rancha::epic {

struct ChunkInfo {
  std::array<uint32_t, 4> guid{};
  uint64_t hash = 0;
  std::array<uint8_t, 20> shaHash{};
  uint8_t groupNum = 0;
  uint32_t windowSize = 0;
  int64_t fileSize = 0;
  std::array<uint32_t, 4> secretGuid{};
  uint32_t windowSizeCompressed = 0;
  std::array<uint8_t, 16> encryptionTag{};
  /// The chunk's path on Epic's CDN, e.g. ChunksV4/00/0123..._ABCD....chunk.
  std::string path(int manifestVersion) const;
  /// The secret lookup key: the secret GUID as 32 upper-case hex digits ("" for an all-zero GUID).
  std::string secretKey() const;
  /// The GUID as 32 lower-case hex digits (hyphen free), used to match parts to chunks.
  std::string guidKey() const;
};

struct ChunkPart {
  std::array<uint32_t, 4> guid{};
  uint32_t offset = 0;
  uint32_t size = 0;
  uint32_t fileOffset = 0;
  std::string guidKey() const;
};

struct FileEntry {
  std::string filename;
  std::string symlinkTarget;
  std::array<uint8_t, 20> hash{};
  uint8_t flags = 0;
  std::vector<std::string> installTags;
  std::vector<ChunkPart> chunkParts;
  uint64_t fileSize = 0;
  bool hasMd5 = false;
  std::array<uint8_t, 16> md5{};
  std::string mimeType;
  std::array<uint8_t, 32> sha256{};
};

struct ManifestMeta {
  uint32_t dataVersion = 0;
  uint32_t featureLevel = 0;
  bool isFileData = false;
  uint32_t appId = 0;
  std::string appName;
  std::string buildVersion;
  std::string launchExe;
  std::string launchCommand;
  std::vector<std::string> prereqIds;
  std::string prereqName;
  std::string prereqPath;
  std::string prereqArgs;
  std::string buildId;
  std::string uninstallActionPath;
  std::string uninstallActionArgs;
};

struct Manifest {
  uint32_t version = 0;
  uint32_t headerSize = 41;
  uint32_t sizeUncompressed = 0;
  uint32_t sizeCompressed = 0;
  std::array<uint8_t, 20> shaHash{};
  uint8_t storedAs = 0;
  std::array<uint32_t, 4> secretGuid{};
  std::array<uint8_t, 16> encryptionTag{};
  bool compressed = false;
  bool encrypted = false;
  std::vector<uint8_t> encryptedIv_;
  std::vector<uint8_t> encryptedPayload_;
  bool encryptedPayloadCompressed_ = false;
  ManifestMeta meta;
  std::vector<ChunkInfo> chunks;
  std::vector<FileEntry> files;
  std::map<std::string, std::string> customFields;

  /// Parse the manifest file (header + body, decompressing when needed). The body's SHA-1 is checked.
  bool parse(const uint8_t* data, std::size_t size, std::string& error);
  /// Decrypt the encrypted metadata/filenames of a version 22+ manifest with Epic's secret map.
  bool decrypt(const std::map<std::string, std::string>& secrets, std::string& error);
};

/// Decode one downloaded chunk: check its header, decrypt with the secret map and decompress. The chunk's SHA-1
/// (and `expectedSha` when given) is checked against the decoded bytes.
bool decodeChunk(const uint8_t* data, std::size_t size, const std::map<std::string, std::string>& secrets,
                 const std::array<uint8_t, 20>* expectedSha, std::vector<uint8_t>& out, std::string& error);

/// AES-256-GCM decryption with tag verification (used per chunk and per manifest). Exposed for tests.
bool aes256GcmDecrypt(const std::array<uint8_t, 32>& key, const uint8_t* nonce, std::size_t nonceSize,
                      const uint8_t* ciphertext, std::size_t cipherLen, const uint8_t* tag,
                      std::vector<uint8_t>& out);

/// AES-256-ECB decryption without padding (older chunks). Exposed for tests.
void aes256EcbDecrypt(const std::array<uint8_t, 32>& key, const uint8_t* input, std::size_t size, uint8_t* out);

}  // namespace rancha::epic
