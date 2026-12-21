#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "rancha/settings.h"
#include "rancha/sound_packs.h"

void testSoundPacks() {
  using namespace rancha;

  // The sounds
  CHECK(soundIds().size() == 24);
  CHECK(isSoundId("tap") && isSoundId("page") && isSoundId("bp_move") && isSoundId("bp_exit"));
  CHECK(isSoundId("queue_add") && isSoundId("queue_move"));
  CHECK(!isSoundId("") && !isSoundId("Tap") && !isSoundId("hover"));

  // Pack folder names
  CHECK(validSoundPackId("marimba") && validSoundPackId("aria-8bit_2"));
  CHECK(!validSoundPackId("") && !validSoundPackId("..") && !validSoundPackId("a/b") && !validSoundPackId("Big"));
  CHECK(!validSoundPackId(std::string(65, 'a')) && validSoundPackId(std::string(64, 'a')));
  CHECK(validSoundPackId(kDefaultSoundPack));

  // File names
  CHECK(validSoundFileName("tap.wav") && validSoundFileName("Move 2.WAV"));
  CHECK(!validSoundFileName(".wav") && !validSoundFileName(".hidden.wav"));
  CHECK(!validSoundFileName("../tap.wav") && !validSoundFileName("sub/tap.wav") && !validSoundFileName("sub\\tap.wav"));
  CHECK(!validSoundFileName("C:tap.wav") && !validSoundFileName("tap.mp3") && !validSoundFileName("tap.wav.exe"));

  // A good pack: unknown sounds and bad names are left out
  std::string error;
  auto pack = parseSoundPack("aria", R"({"format": 1, "name": "Aria's pack", "author": "Aria",
      "sounds": {"tap": "t.wav", "bp_move": "m.WAV", "hover": "h.wav", "open": "../o.wav", "close": 5}})", &error);
  CHECK(pack.has_value() && error.empty());
  if (pack) {
    CHECK(pack->id == "aria" && pack->name == "Aria's pack" && pack->author == "Aria" && pack->description.empty());
    CHECK(pack->files.size() == 2 && pack->files.at("tap") == "t.wav" && pack->files.at("bp_move") == "m.WAV");
  }
  // No format is taken as format 1
  CHECK(parseSoundPack("p", R"({"name": "P", "sounds": {"tap": "t.wav"}})").has_value());
  // The optional Store preview sample: a plain .wav file name; a bad one is left out, not an error
  auto withPreview = parseSoundPack("p", R"({"name": "P", "preview": "sample.WAV", "sounds": {"tap": "t.wav"}})");
  CHECK(withPreview && withPreview->preview == "sample.WAV");
  auto badPreview = parseSoundPack("p", R"({"name": "P", "preview": "../sample.wav", "sounds": {"tap": "t.wav"}})");
  CHECK(badPreview && badPreview->preview.empty());
  CHECK(parseSoundPack("p", R"({"name": "P", "sounds": {"tap": "t.wav"}})"));  // preview is optional

  // Bad packs
  CHECK(!parseSoundPack("Bad Id", R"({"name": "P", "sounds": {"tap": "t.wav"}})").has_value());
  CHECK(!parseSoundPack("p", "not json", &error) && !error.empty());
  CHECK(!parseSoundPack("p", "[1, 2]").has_value());
  CHECK(!parseSoundPack("p", R"({"sounds": {"tap": "t.wav"}})").has_value());                    // no name
  CHECK(!parseSoundPack("p", R"({"name": "P"})").has_value());                                       // no sounds
  CHECK(!parseSoundPack("p", R"({"name": "P", "sounds": {"hover": "h.wav"}})").has_value());     // none known
  CHECK(!parseSoundPack("p", R"({"format": 2, "name": "P", "sounds": {"tap": "t.wav"}})").has_value());
  CHECK(!parseSoundPack("p", R"({"format": "1", "name": "P", "sounds": {"tap": "t.wav"}})").has_value());

  // Long text is cut without breaking a character ("ب" is two bytes)
  std::string longName;
  for (int i = 0; i < 80; ++i) longName += "ب";
  auto cut = parseSoundPack("p", R"({"name": ")" + longName + R"(", "sounds": {"tap": "t.wav"}})");
  CHECK(cut.has_value() && cut->name.size() == 100);

#ifdef RANCHA_PROJECT_SOURCE_DIR
  // Rancha's own sound pack (compiled into the app's resources): all 24 sounds and its Store sample.
  {
    std::ifstream in(std::string(RANCHA_PROJECT_SOURCE_DIR) + "/app/sounds/marimba/pack.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto builtin = parseSoundPack(kDefaultSoundPack, text, &error);
    CHECK(builtin.has_value() && error.empty());
    if (builtin) {
      CHECK(builtin->name == "Soft Marimba" && builtin->preview == "preview.wav" && builtin->files.size() == 24);
    }
  }
#endif

  // The setting
  Settings base;
  CHECK(base.soundPack == kDefaultSoundPack);
  CHECK(sanitizeSettings(nlohmann::json{{"soundPack", "aria"}}, base).soundPack == "aria");
  CHECK(sanitizeSettings(nlohmann::json{{"soundPack", "../x"}}, base).soundPack == kDefaultSoundPack);
  CHECK(sanitizeSettings(nlohmann::json{{"soundPack", 3}}, base).soundPack == kDefaultSoundPack);
  CHECK(toJson(sanitizeSettings(nlohmann::json{{"soundPack", "aria"}}, base)).value("soundPack", "") == "aria");

  // .wav files
  auto le = [](unsigned v, int n) {
    std::string s;
    for (int i = 0; i < n; ++i) s.push_back(char((v >> (8 * i)) & 0xFF));
    return s;
  };
  auto wav = [&](unsigned kind, unsigned ch, unsigned rate, unsigned bits, const std::string& data,
                 const std::string& extra = "") {
    const unsigned block = ch * bits / 8;
    std::string fmt = le(kind, 2) + le(ch, 2) + le(rate, 4) + le(rate * block, 4) + le(block, 2) + le(bits, 2);
    std::string body = "WAVE" + extra + "fmt " + le(unsigned(fmt.size()), 4) + fmt + "data" +
                       le(unsigned(data.size()), 4) + data;
    return "RIFF" + le(unsigned(body.size()), 4) + body;
  };
  const std::string four("\x01\x02\x03\x04", 4);
  auto w16 = parseWav(wav(1, 1, 48000, 16, four));
  CHECK(w16 && w16->sampleRate == 48000 && w16->channels == 1 && w16->format == WavSound::Format::Int16);
  CHECK(w16 && w16->samples == four);
  // An odd-sized chunk before fmt is skipped with its pad byte.
  CHECK(parseWav(wav(1, 2, 44100, 16, four, "LIST" + le(3, 4) + std::string("abc\0", 4))).has_value());
  auto w24 = parseWav(wav(1, 1, 48000, 24, std::string("\x11\x22\x33\x44\x55\x66", 6)));
  CHECK(w24 && w24->format == WavSound::Format::Int32 &&
        w24->samples == std::string("\0\x11\x22\x33\0\x44\x55\x66", 8));
  CHECK(parseWav(wav(3, 1, 48000, 32, four)) && parseWav(wav(3, 1, 48000, 32, four))->format == WavSound::Format::Float);
  CHECK(parseWav(wav(1, 1, 8000, 8, "ab"))->format == WavSound::Format::UInt8);
  // A frame cut in half is dropped; a cut-short data chunk keeps what is there.
  CHECK(parseWav(wav(1, 1, 48000, 16, std::string("\x01\x02\x03", 3)))->samples.size() == 2);
  std::string cutShort = wav(1, 1, 48000, 16, four);
  cutShort.resize(cutShort.size() - 2);
  CHECK(parseWav(cutShort) && parseWav(cutShort)->samples.size() == 2);
  std::string why;
  CHECK(!parseWav("hello", &why) && !why.empty());
  CHECK(!parseWav(wav(2, 1, 48000, 16, four)));        // ADPCM
  CHECK(!parseWav(wav(1, 6, 48000, 16, four + four + four + four + four + four)));  // 6 channels
  CHECK(!parseWav(wav(1, 1, 1000, 16, four)));         // 1000 Hz
  CHECK(!parseWav(wav(1, 1, 48000, 12, four)));        // 12 bit
  CHECK(!parseWav(wav(3, 1, 48000, 16, four)));        // 16-bit float
  CHECK(!parseWav(wav(1, 1, 48000, 16, "")));          // no sound
  CHECK(!parseWav(wav(1, 1, 48000, 16, "").substr(0, 36)));  // no data part
}
