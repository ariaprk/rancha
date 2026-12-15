#include "rancha/playback.h"

#include <algorithm>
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
