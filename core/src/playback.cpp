#include "rancha/playback.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace rancha::playback {

namespace {

bool equalsNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb))
            return false;
    }
    return true;
}

std::string_view trimmed(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    return text;
}

} // namespace

ReplayGain parseReplayGain(std::string_view text, ReplayGain fallback)
{
    text = trimmed(text);
    if (equalsNoCase(text, "off") || equalsNoCase(text, "no"))
        return ReplayGain::Off;
    if (equalsNoCase(text, "track"))
        return ReplayGain::Track;
    if (equalsNoCase(text, "album"))
        return ReplayGain::Album;
    return fallback;
}

const char* replayGainToMpv(ReplayGain mode)
{
    switch (mode) {
    case ReplayGain::Off:
        return "no";
    case ReplayGain::Track:
        return "track";
    case ReplayGain::Album:
        return "album";
    }
    return "no";
}

const char* replayGainToText(ReplayGain mode)
{
    switch (mode) {
    case ReplayGain::Off:
        return "off";
    case ReplayGain::Track:
        return "track";
    case ReplayGain::Album:
        return "album";
    }
    return "off";
}

double clampVolume(double volume)
{
    if (std::isnan(volume))
        return 0.0;
    return std::clamp(volume, 0.0, 100.0);
}

int clampCrossfadeSeconds(int seconds)
{
    return std::clamp(seconds, 0, 12);
}

CrossfadeGains crossfadeGains(double progress)
{
    if (std::isnan(progress))
        progress = 0.0;
    progress = std::clamp(progress, 0.0, 1.0);
    // Quarter of a sine wave: cos for the outgoing track, sin for the incoming one.
    constexpr double kHalfPi = 1.57079632679489661923;
    CrossfadeGains gains;
    gains.out = std::cos(progress * kHalfPi);
    gains.in = std::sin(progress * kHalfPi);
    // Exact ends, so a finished fade leaves the new track at exactly full level.
    if (progress <= 0.0) {
        gains.out = 1.0;
        gains.in = 0.0;
    } else if (progress >= 1.0) {
        gains.out = 0.0;
        gains.in = 1.0;
    }
    return gains;
}

double effectiveCrossfade(double duration, int crossfadeSeconds)
{
    const int seconds = clampCrossfadeSeconds(crossfadeSeconds);
    if (seconds <= 0 || !(duration > 0.0))
        return 0.0;
    return std::min(static_cast<double>(seconds), duration / 2.0);
}

bool shouldStartCrossfade(double position, double duration, int crossfadeSeconds)
{
    const double fade = effectiveCrossfade(duration, crossfadeSeconds);
    if (fade <= 0.0 || std::isnan(position))
        return false;
    return position >= duration - fade;
}

bool previousRestartsTrack(double position)
{
    return position > kRestartThresholdSeconds;
}

namespace {

struct EqBand {
    double hz;
    double gain;
};

// 10 bands: 31 Hz .. 16 kHz, gains in dB. Every preset keeps the midrange close to flat so voices stay clear.
struct EqPreset {
    const char* name;
    std::array<double, 10> gains;
};

constexpr std::array<double, 10> kEqualizerHz{31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};

constexpr EqPreset kEqualizerPresets[] = {
    {"bass", {6, 5, 4, 2, 0, 0, 0, 0, 0, 0}},
    {"bassCut", {-6, -5, -4, -2, 0, 0, 0, 0, 0, 0}},
    {"treble", {0, 0, 0, 0, 0, 2, 4, 5, 6, 6}},
    {"vocal", {-2, -1, 0, 2, 4, 4, 3, 1, 0, -1}},
    {"rock", {5, 4, 2, -1, -2, 0, 2, 4, 5, 5}},
    {"pop", {-1, 1, 3, 4, 2, 0, -1, 1, 2, 3}},
    {"electronic", {4, 3, 1, 0, -1, 1, 2, 3, 4, 4}},
};

} // namespace

bool isEqualizerPreset(std::string_view preset)
{
    const std::string_view p = trimmed(preset);
    if (equalsNoCase(p, "off") || equalsNoCase(p, "flat"))
        return true;
    for (const EqPreset& preset : kEqualizerPresets) {
        if (equalsNoCase(p, preset.name))
            return true;
    }
    return false;
}

std::string equalizerFilter(std::string_view preset)
{
    const std::string_view p = trimmed(preset);
    if (p.empty() || equalsNoCase(p, "off") || equalsNoCase(p, "flat"))
        return {};
    const EqPreset* found = nullptr;
    for (const EqPreset& candidate : kEqualizerPresets) {
        if (equalsNoCase(p, candidate.name)) {
            found = &candidate;
            break;
        }
    }
    if (!found)
        return {};
    std::string graph;
    for (size_t i = 0; i < kEqualizerHz.size(); ++i) {
        const double gain = std::clamp(found->gains[i], -12.0, 12.0);
        if (gain == 0.0)
            continue;
        char band[96];
        std::snprintf(band, sizeof band, "%sequalizer=f=%.0f:t=q:w=1.0:g=%.1f",
                      graph.empty() ? "" : ",", kEqualizerHz[i], gain);
        graph += band;
    }
    return graph;
}

std::string formatTime(double seconds)
{
    if (!(seconds > 0.0) || std::isinf(seconds))
        return "0:00";
    const long long total = static_cast<long long>(std::floor(seconds));
    const long long h = total / 3600;
    const long long m = (total / 60) % 60;
    const long long s = total % 60;
    char buffer[32];
    if (h > 0)
        std::snprintf(buffer, sizeof buffer, "%lld:%02lld:%02lld", h, m, s);
    else
        std::snprintf(buffer, sizeof buffer, "%lld:%02lld", m, s);
    return buffer;
}

} // namespace rancha::playback
