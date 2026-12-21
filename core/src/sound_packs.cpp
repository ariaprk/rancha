#include "rancha/sound_packs.h"

#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

namespace rancha {

namespace {

using json = nlohmann::json;

// At most `max` bytes, never cutting a UTF-8 character in half.
std::string clip(std::string text, std::size_t max) {
  if (text.size() <= max) return text;
  std::size_t n = max;
  while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
  text.resize(n);
  return text;
}

std::string textOf(const json& object, const char* key, std::size_t max) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_string()) return {};
  return clip(it->get<std::string>(), max);
}

}  // namespace

const std::vector<std::string>& soundIds() {
  static const std::vector<std::string> ids = {
      // the app
      "tap", "toggle_on", "toggle_off", "open", "close", "pop", "lift", "drop", "whoosh", "delete", "success",
      "notify", "error", "queue_add", "queue_move",
      // the reader
      "page",
      // Big Picture
      "bp_move", "bp_row", "bp_edge", "bp_select", "bp_back", "bp_launch", "bp_enter", "bp_exit"};
  return ids;
}

bool isSoundId(std::string_view id) {
  const auto& ids = soundIds();
  return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool validSoundPackId(std::string_view id) {
  if (id.empty() || id.size() > 64) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

bool validSoundFileName(std::string_view name) {
  if (name.size() < 5 || name.size() > 128 || name.front() == '.') return false;
  for (const char c : name) {
    // No folders, no drive letters, nothing that is not printable.
    if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20) return false;
  }
  std::string end(name.substr(name.size() - 4));
  std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return end == ".wav";
}

std::optional<SoundPack> parseSoundPack(std::string_view id, std::string_view text, std::string* error) {
  const auto fail = [error](const char* why) -> std::optional<SoundPack> {
    if (error) *error = why;
    return std::nullopt;
  };
  if (!validSoundPackId(id)) return fail("The folder name can only have a-z, 0-9, - and _.");
  const json doc = json::parse(text.begin(), text.end(), nullptr, false);
  if (!doc.is_object()) return fail("pack.json is not a JSON object.");

  const auto format = doc.find("format");
  if (format != doc.end() && (!format->is_number_integer() || format->get<long long>() < 1))
    return fail("\"format\" must be a whole number.");
  if (format != doc.end() && format->get<long long>() > kSoundPackFormat)
    return fail("This pack is for a newer Rancha.");

  SoundPack pack;
  pack.id = std::string(id);
  pack.name = textOf(doc, "name", 100);
  pack.author = textOf(doc, "author", 100);
  pack.description = textOf(doc, "description", 400);
  if (pack.name.empty()) return fail("pack.json has no \"name\".");
  const auto preview = doc.find("preview");
  if (preview != doc.end() && preview->is_string() && validSoundFileName(preview->get<std::string>()))
    pack.preview = preview->get<std::string>();

  const auto sounds = doc.find("sounds");
  if (sounds == doc.end() || !sounds->is_object()) return fail("pack.json has no \"sounds\".");
  for (const auto& [sound, file] : sounds->items()) {
    if (!isSoundId(sound) || !file.is_string()) continue;
    const std::string name = file.get<std::string>();
    if (validSoundFileName(name)) pack.files[sound] = name;
  }
  if (pack.files.empty()) return fail("pack.json names no sound Rancha knows.");
  if (error) error->clear();
  return pack;
}

namespace {

unsigned readLe(std::string_view bytes, size_t at, int size) {
  unsigned value = 0;
  for (int i = size - 1; i >= 0; --i) value = (value << 8) | static_cast<unsigned char>(bytes[at + size_t(i)]);
  return value;
}

std::optional<WavSound> wavError(std::string* error, const char* why) {
  if (error) *error = why;
  return std::nullopt;
}

}  // namespace

std::optional<WavSound> parseWav(std::string_view bytes, std::string* error) {
  if (bytes.size() < 12 || bytes.substr(0, 4) != "RIFF" || bytes.substr(8, 4) != "WAVE")
    return wavError(error, "not a .wav file");
  bool haveFormat = false;
  unsigned kind = 0, channels = 0, rate = 0, block = 0, bits = 0;
  std::string_view data;
  bool haveData = false;
  size_t at = 12;
  while (at + 8 <= bytes.size()) {
    const std::string_view id = bytes.substr(at, 4);
    const size_t size = readLe(bytes, at + 4, 4);
    const size_t start = at + 8;
    const size_t have = std::min(size, bytes.size() - start);  // a cut-short last chunk keeps what is there
    if (id == "fmt ") {
      if (have < 16) return wavError(error, "the .wav file's format part is too short");
      kind = readLe(bytes, start, 2);
      channels = readLe(bytes, start + 2, 2);
      rate = readLe(bytes, start + 4, 4);
      block = readLe(bytes, start + 12, 2);
      bits = readLe(bytes, start + 14, 2);
      if (kind == 0xFFFE) {  // WAVE_FORMAT_EXTENSIBLE: the real kind starts the sub-format
        if (have < 26) return wavError(error, "the .wav file's format part is too short");
        kind = readLe(bytes, start + 24, 2);
      }
      haveFormat = true;
    } else if (id == "data" && !haveData) {
      data = bytes.substr(start, have);
      haveData = true;
    }
    if (size > bytes.size() - start) break;
    at = start + size + (size & 1);  // chunks are padded to an even size
  }
  if (!haveFormat) return wavError(error, "the .wav file has no format part");
  if (!haveData) return wavError(error, "the .wav file has no sound in it");
  if (kind != 1 && kind != 3) return wavError(error, "the .wav file is compressed (only plain PCM is played)");
  if (channels < 1 || channels > 2) return wavError(error, "the .wav file has more than 2 channels");
  if (rate < 8000 || rate > 192000) return wavError(error, "the .wav file's sample rate is not 8000-192000 Hz");
  const bool pcm = kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
  const bool floats = kind == 3 && bits == 32;
  if (!pcm && !floats) return wavError(error, "the .wav file's sample size is not 8, 16, 24 or 32 bit");
  if (block != channels * bits / 8) return wavError(error, "the .wav file's format part does not add up");
  const size_t frames = data.size() / block;
  if (frames == 0) return wavError(error, "the .wav file has no sound in it");

  WavSound sound;
  sound.sampleRate = int(rate);
  sound.channels = int(channels);
  const size_t count = frames * channels;
  if (bits == 24) {
    sound.format = WavSound::Format::Int32;
    sound.samples.reserve(count * 4);
    for (size_t i = 0; i < count; ++i) {
      sound.samples.push_back('\0');
      sound.samples.append(data.substr(i * 3, 3));
    }
  } else {
    sound.format = floats ? WavSound::Format::Float
                   : bits == 8 ? WavSound::Format::UInt8
                   : bits == 16 ? WavSound::Format::Int16
                                : WavSound::Format::Int32;
    sound.samples.assign(data.substr(0, frames * block));
  }
  return sound;
}

}  // namespace rancha
