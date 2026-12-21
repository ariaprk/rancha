#pragma once

// Sound packs: a folder with a pack.json and the sound files it names.
//
//   {
//     "format": 1,
//     "name": "Soft Marimba",
//     "author": "Rancha",
//     "description": "…",
//     "preview": "preview.wav",
//     "sounds": { "tap": "tap.wav", "bp_move": "move.wav", … }
//   }
//
// A pack does not have to have every sound: the ones it leaves out come from the pack Rancha ships
// (kDefaultSoundPack). Only plain file names in the pack's own folder are taken, only .wav. "preview" is an
// optional sample .wav (same folder) that the Store and sound settings play to show what the pack sounds like.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rancha {

inline constexpr const char* kDefaultSoundPack = "marimba";
inline constexpr int kSoundPackFormat = 1;
inline constexpr unsigned long long kSoundFileLimit = 4ULL * 1024 * 1024;  // a UI sound is never this big

// Every sound the app plays, in the order Settings shows them.
const std::vector<std::string>& soundIds();
bool isSoundId(std::string_view id);

// A pack's folder name: 1-64 of a-z 0-9 - _ (so it is the same on every system and safe in a path).
bool validSoundPackId(std::string_view id);

// A file name a pack may use: no folders, not hidden, ends in .wav (any case).
bool validSoundFileName(std::string_view name);

struct SoundPack {
  std::string id;  // the folder name
  std::string name;
  std::string author;
  std::string description;
  std::string preview;  // optional sample .wav shown as "Play sample" in the Store; empty when absent
  std::map<std::string, std::string> files;  // sound id -> file name in the pack's folder
};

// Reads a pack.json. Unknown sounds and bad file names are left out (not an error); a pack with no
// name, a newer format, or no usable sound at all is. `error` (if given) says why.
std::optional<SoundPack> parseSoundPack(std::string_view id, std::string_view json, std::string* error = nullptr);

// The samples of a .wav file, ready for the sound card. Rancha plays them itself (QSoundEffect played
// nothing on Linux with PipeWire, Qt 6.12).
struct WavSound {
  enum class Format { UInt8, Int16, Int32, Float };
  int sampleRate = 0;
  int channels = 0;
  Format format = Format::Int16;
  std::string samples;  // interleaved, in `format`, little-endian; 24-bit files come out as Int32
};

// Reads a RIFF/WAVE file: PCM 8, 16, 24 or 32 bit, or 32-bit float; 1 or 2 channels; 8000-192000 Hz.
// Anything else (compressed, cut short, no sound in it) is an error; `error` (if given) says why.
std::optional<WavSound> parseWav(std::string_view bytes, std::string* error = nullptr);

}  // namespace rancha
