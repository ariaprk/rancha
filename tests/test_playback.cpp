// Tests for the music player's playback math (core/src/playback.cpp).
#include <cmath>
#include <string>
#include <limits>

#include "check.h"
#include "rancha/playback.h"

void testPlayback() {
  using namespace rancha::playback;

  // ReplayGain text.
  CHECK(parseReplayGain("off") == ReplayGain::Off);
  CHECK(parseReplayGain(" NO ") == ReplayGain::Off);
  CHECK(parseReplayGain("Track") == ReplayGain::Track);
  CHECK(parseReplayGain("album") == ReplayGain::Album);
  CHECK(parseReplayGain("loud") == ReplayGain::Track);
  CHECK(parseReplayGain("", ReplayGain::Album) == ReplayGain::Album);
  CHECK(std::string(replayGainToMpv(ReplayGain::Off)) == "no");
  CHECK(std::string(replayGainToMpv(ReplayGain::Track)) == "track");
  CHECK(std::string(replayGainToMpv(ReplayGain::Album)) == "album");
  CHECK(std::string(replayGainToText(ReplayGain::Off)) == "off");
  CHECK(parseReplayGain(replayGainToText(ReplayGain::Album)) == ReplayGain::Album);

  // Volume and crossfade limits.
  CHECK(clampVolume(-4) == 0.0);
  CHECK(clampVolume(55.5) == 55.5);
  CHECK(clampVolume(130) == 100.0);
  CHECK(clampVolume(std::numeric_limits<double>::quiet_NaN()) == 0.0);
  CHECK(clampCrossfadeSeconds(-1) == 0);
  CHECK(clampCrossfadeSeconds(5) == 5);
  CHECK(clampCrossfadeSeconds(40) == 12);

  // Equal-power gains: exact ends, no dip in the middle.
  {
    const CrossfadeGains start = crossfadeGains(0.0);
    CHECK(start.out == 1.0 && start.in == 0.0);
    const CrossfadeGains end = crossfadeGains(1.0);
    CHECK(end.out == 0.0 && end.in == 1.0);
    CHECK(crossfadeGains(-2).out == 1.0);
    CHECK(crossfadeGains(9).in == 1.0);
    for (double p = 0.05; p < 1.0; p += 0.1) {
      const CrossfadeGains g = crossfadeGains(p);
      CHECK(std::fabs(g.out * g.out + g.in * g.in - 1.0) < 1e-9);
    }
    const CrossfadeGains mid = crossfadeGains(0.5);
    CHECK(std::fabs(mid.out - mid.in) < 1e-9);
    CHECK(crossfadeGains(0.25).out > crossfadeGains(0.75).out);
  }

  // When the fade starts.
  CHECK(effectiveCrossfade(200, 6) == 6.0);
  CHECK(effectiveCrossfade(8, 6) == 4.0);  // never more than half the track
  CHECK(effectiveCrossfade(0, 6) == 0.0);  // unknown length
  CHECK(effectiveCrossfade(200, 0) == 0.0); // off
  CHECK(!shouldStartCrossfade(193.9, 200, 6));
  CHECK(shouldStartCrossfade(194.0, 200, 6));
  CHECK(shouldStartCrossfade(199.0, 200, 6));
  CHECK(!shouldStartCrossfade(199.0, 200, 0));
  CHECK(!shouldStartCrossfade(10, -1, 6));
  CHECK(!shouldStartCrossfade(std::numeric_limits<double>::quiet_NaN(), 200, 6));
  CHECK(shouldStartCrossfade(4.0, 8, 6));
  CHECK(!shouldStartCrossfade(3.9, 8, 6));

  // Previous button.
  CHECK(!previousRestartsTrack(0));
  CHECK(!previousRestartsTrack(3.0));
  CHECK(previousRestartsTrack(3.1));

  // Time text.
  CHECK(formatTime(0) == "0:00");
  CHECK(formatTime(-3) == "0:00");
  CHECK(formatTime(std::numeric_limits<double>::quiet_NaN()) == "0:00");
  CHECK(formatTime(std::numeric_limits<double>::infinity()) == "0:00");
  CHECK(formatTime(5.9) == "0:05");
  CHECK(formatTime(65) == "1:05");
  CHECK(formatTime(600) == "10:00");
  CHECK(formatTime(3600) == "1:00:00");
  CHECK(formatTime(3725) == "1:02:05");

  // Equalizer presets: names, filter graphs, and safe fallbacks.
  CHECK(isEqualizerPreset("off"));
  CHECK(isEqualizerPreset("flat"));
  CHECK(isEqualizerPreset("bass"));
  CHECK(isEqualizerPreset("treble"));
  CHECK(!isEqualizerPreset("custom"));
  CHECK(!isEqualizerPreset("nope"));
  CHECK(equalizerFilter("off").empty());
  CHECK(equalizerFilter("flat").empty());
  CHECK(equalizerFilter("nope").empty());
  const std::string bass = equalizerFilter("bass");
  CHECK(bass.find("equalizer=f=31:t=q:w=1.0:g=6.0") != std::string::npos);
  CHECK(bass.find("equalizer=f=1000") == std::string::npos);  // zero bands are left out
  CHECK(bass.find(",equalizer=f=62") != std::string::npos);
  const std::string treble = equalizerFilter("TREBLE");
  CHECK(treble.find("equalizer=f=16000:t=q:w=1.0:g=6.0") != std::string::npos);
  CHECK(treble.find("equalizer=f=31") == std::string::npos);
}
