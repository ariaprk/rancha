// Pure playback math for the music player (R11): crossfade gains and timing, ReplayGain
// modes, volume limits. No Qt and no libmpv here, so core_tests can check all of it.
#pragma once

#include <string>
#include <string_view>

namespace rancha::playback {

// ReplayGain as mpv's "replaygain" option understands it.
enum class ReplayGain { Off, Track, Album };

// "off" / "track" / "album" (case-insensitive). Anything else gives `fallback`.
ReplayGain parseReplayGain(std::string_view text, ReplayGain fallback = ReplayGain::Track);
// The value for mpv's "replaygain" option: "no", "track" or "album".
const char* replayGainToMpv(ReplayGain mode);
// The value for the settings file and QML: "off", "track" or "album".
const char* replayGainToText(ReplayGain mode);

// Player volume is 0..100 (mpv allows more, Rancha does not, to keep ears and speakers safe).
double clampVolume(double volume);

// Crossfade length the user can pick, in whole seconds: 0 (off, gapless instead) .. 12.
int clampCrossfadeSeconds(int seconds);

// Equal-power crossfade. `progress` 0..1 (clamped): at 0 the old track is at full level and the
// new one silent; at 1 the other way round. out² + in² stays 1, so the loudness does not dip.
struct CrossfadeGains {
    double out = 1.0;
    double in = 0.0;
};
CrossfadeGains crossfadeGains(double progress);

// True when the old track has reached the point where the crossfade should begin.
// The fade is shortened for short tracks: never more than half of `duration`.
// Unknown duration (<= 0) or crossfade off (seconds <= 0) gives false.
bool shouldStartCrossfade(double position, double duration, int crossfadeSeconds);
// The fade length actually used for a track of `duration` seconds (see above).
double effectiveCrossfade(double duration, int crossfadeSeconds);

// "Previous" button: restart the current track when more than this many seconds have played,
// otherwise go to the previous track (what most players do).
inline constexpr double kRestartThresholdSeconds = 3.0;
bool previousRestartsTrack(double position);

// mm:ss, or h:mm:ss from one hour. Negative or NaN gives "0:00".
std::string formatTime(double seconds);

// Equalizer preset names the settings offer (besides "custom" which is never stored here).
// "off" and "flat" give no filter at all; the others are 10-band curves.
bool isEqualizerPreset(std::string_view preset);

// The mpv audio filter graph for a preset (a chain of ffmpeg "equalizer" filters, for mpv's
// `af=lavfi=[...]`): "equalizer=f=31:t=q:w=1:g=4.0,equalizer=...". Empty for off, flat or an
// unknown name (the player then clears its audio filters).
std::string equalizerFilter(std::string_view preset);

} // namespace rancha::playback
