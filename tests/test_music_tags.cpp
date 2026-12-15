// Tests for music tags with TagLib (core/src/music_tags.cpp). Uses a small WAV made here, so no fixture is needed.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/music_tags.h"

namespace {

namespace fs = std::filesystem;

void put32(std::string& s, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) s += static_cast<char>((v >> (8 * i)) & 0xFF);
}
void put16(std::string& s, std::uint16_t v) {
  s += static_cast<char>(v & 0xFF);
  s += static_cast<char>((v >> 8) & 0xFF);
}

// One second of 8 kHz mono 16-bit silence.
void writeWav(const fs::path& p) {
  const std::uint32_t rate = 8000;
  const std::uint32_t dataSize = rate * 2;
  std::string s = "RIFF";
  put32(s, 36 + dataSize);
  s += "WAVEfmt ";
  put32(s, 16);
  put16(s, 1);
  put16(s, 1);
  put32(s, rate);
  put32(s, rate * 2);
  put16(s, 2);
  put16(s, 16);
  s += "data";
  put32(s, dataSize);
  s.append(dataSize, '\0');
  std::ofstream(p, std::ios::binary) << s;
}

}  // namespace

void testMusicTags() {
  using namespace rancha;

  CHECK(parseNumberPair("3/12") == std::make_pair(3, 12));
  CHECK(parseNumberPair(" 7 ") == std::make_pair(7, 0));
  CHECK(parseNumberPair("4/") == std::make_pair(4, 0));
  CHECK(parseNumberPair("x/3") == std::make_pair(0, 0));
  CHECK(parseNumberPair("") == std::make_pair(0, 0));
  CHECK(imageMimeType({0xFF, 0xD8, 0xFF, 0xE0}) == "image/jpeg");
  CHECK(imageMimeType({0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A}) == "image/png");
  CHECK(imageMimeType({'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'}) == "image/webp");
  CHECK(imageMimeType({1, 2, 3}).empty());

  const fs::path dir = fs::temp_directory_path() / "rancha_test_music_tags";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);

  CHECK(!readMusicInfo((dir / "missing.wav").string()).ok);
  CHECK(!writeMusicTags((dir / "missing.wav").string(), MusicTags{}));
  {
    std::ofstream(dir / "not_audio.mp3") << "hello";
    CHECK(!readMusicInfo((dir / "not_audio.mp3").string()).ok);
  }

  const std::string wav = (dir / "Song.WAV").string();
  writeWav(wav);
  MusicInfo info = readMusicInfo(wav);
  CHECK(info.ok);
  CHECK(info.format == "wav");
  CHECK(info.durationMs >= 990 && info.durationMs <= 1010);
  CHECK(info.sampleRate == 8000);
  CHECK(info.channels == 1);
  CHECK(!info.hasCover);
  CHECK(info.tags.title.empty());

  MusicTags t;
  t.title = "Título";
  t.artist = "One; Two";
  t.album = "Album";
  t.albumArtist = "One";
  t.genre = "Rock";
  t.comment = "a; b";
  t.lyrics = "[00:01.00]Hi\n[00:02.00]There";
  t.year = 2019;
  t.track = 3;
  t.trackTotal = 12;
  t.disc = 1;
  t.discTotal = 2;
  CHECK(writeMusicTags(wav, t));
  info = readMusicInfo(wav);
  CHECK(info.ok);
  CHECK(info.tags.title == "Título");
  CHECK(info.tags.artist == "One; Two");
  CHECK(info.tags.album == "Album");
  CHECK(info.tags.albumArtist == "One");
  CHECK(info.tags.genre == "Rock");
  CHECK(info.tags.comment == "a; b");
  CHECK(info.tags.lyrics == "[00:01.00]Hi\n[00:02.00]There");
  CHECK(info.tags.year == 2019);
  CHECK(info.tags.track == 3 && info.tags.trackTotal == 12);
  CHECK(info.tags.disc == 1 && info.tags.discTotal == 2);
  CHECK(info.durationMs >= 990 && info.durationMs <= 1010);  // the audio is untouched

  // Clearing fields.
  t.album.clear();
  t.lyrics.clear();
  t.year = 0;
  t.trackTotal = 0;
  CHECK(writeMusicTags(wav, t));
  info = readMusicInfo(wav);
  CHECK(info.tags.album.empty());
  CHECK(info.tags.lyrics.empty());
  CHECK(info.tags.year == 0);
  CHECK(info.tags.track == 3 && info.tags.trackTotal == 0);
  CHECK(info.tags.title == "Título");

  // Cover: write, read back, replace, remove.
  const std::vector<unsigned char> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3, 4};
  CHECK(writeMusicCover(wav, MusicCover{png, ""}));
  info = readMusicInfo(wav);
  CHECK(info.hasCover);
  MusicCover c = readMusicCover(wav);
  CHECK(c.data == png);
  CHECK(c.mimeType == "image/png");
  const std::vector<unsigned char> jpg = {0xFF, 0xD8, 0xFF, 0xE0, 9, 9};
  CHECK(writeMusicCover(wav, MusicCover{jpg, "image/jpeg"}));
  c = readMusicCover(wav);
  CHECK(c.data == jpg && c.mimeType == "image/jpeg");
  CHECK(!writeMusicCover(wav, MusicCover{{1, 2, 3}, ""}));  // not an image: refused, old cover kept
  CHECK(readMusicCover(wav).data == jpg);
  CHECK(writeMusicCover(wav, MusicCover{}));
  CHECK(!readMusicInfo(wav).hasCover);
  CHECK(readMusicCover(wav).data.empty());
  CHECK(readMusicInfo(wav).tags.title == "Título");  // tags survive cover changes

  fs::remove_all(dir, ec);
}
