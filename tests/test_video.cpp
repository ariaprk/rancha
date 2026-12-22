// The video player's pure rules: settings sanitizing and resume points.
#include "check.h"
#include "rancha/video_progress.h"
#include "rancha/video_settings.h"

#include <string>

void testVideoSettings() {
  using namespace rancha;
  VideoSettings defaults;
  CHECK(sanitizeVideoSettings(nlohmann::json()) == defaults);
  CHECK(sanitizeVideoSettings(nlohmann::json::array()) == defaults);

  // Good values survive a round trip.
  VideoSettings custom;
  custom.volume = 42;
  custom.muted = true;
  custom.repeat = "one";
  custom.shuffle = true;
  custom.autoPlayNext = false;
  custom.hwdec = "no";
  custom.autoLoadSubs = false;
  custom.resumePlayback = false;
  custom.speed = 1.5;
  custom.subScale = 1.25;
  custom.subPos = 85;
  custom.subFontSize = 46;
  custom.subBold = true;
  custom.subColor = "#FFD84D";
  custom.subBackground = 45;
  custom.subOutline = 4.5;
  custom.forceSubStyle = true;
  CHECK(sanitizeVideoSettings(videoSettingsToJson(custom)) == custom);
  CHECK(videoSettingsToJson(custom).dump() == videoSettingsToJson(custom).dump());
  CHECK(videoSettingsToJson(defaults)["repeat"] == "off");
  CHECK(videoSettingsToJson(defaults)["hwdec"] == "auto-safe");

  // Damaged or impossible values fall back or are clamped.
  const nlohmann::json bad{{"volume", 1000}, {"repeat", "sometimes"}, {"hwdec", "vulkan"},
                           {"speed", -4}, {"subScale", 99}, {"subPos", 999}, {"subFontSize", 1},
                           {"subColor", "red"}, {"subBackground", -5}, {"subOutline", 100},
                           {"muted", "yes"}, {"shuffle", 1}};
  const VideoSettings fixed = sanitizeVideoSettings(bad);
  CHECK(fixed.volume == 100);
  CHECK(fixed.repeat == "off");
  CHECK(fixed.hwdec == "auto-safe");
  CHECK(fixed.speed == 0.25);
  CHECK(fixed.subScale == 2.5);
  CHECK(fixed.subPos == 150.0);
  CHECK(fixed.subFontSize == 20.0);
  CHECK(fixed.subColor == "#FFFFFF");
  CHECK(fixed.subBackground == 0);
  CHECK(fixed.subOutline == 8.0);
  CHECK(fixed.muted == false);
  CHECK(fixed.shuffle == false);

  CHECK(sanitizeVideoSettings(nlohmann::json{{"subColor", "#a1b2c3"}}).subColor == "#A1B2C3");
  CHECK(sanitizeVideoSettings(nlohmann::json{{"subColor", "#12345"}}).subColor == "#FFFFFF");
  CHECK(sanitizeVideoSettings(nlohmann::json{{"volume", 12.6}}).volume == 13);
  CHECK(sanitizeVideoSettings(nlohmann::json{{"speed", 1.2345}}).speed == 1.23);
  // A partial object keeps the base for everything it leaves out.
  VideoSettings base;
  base.volume = 60;
  base.subColor = "#00FF00";
  const VideoSettings partly = sanitizeVideoSettings(nlohmann::json{{"speed", 2.0}}, base);
  CHECK(partly.volume == 60);
  CHECK(partly.subColor == "#00FF00");
  CHECK(partly.speed == 2.0);
}

void testVideoProgress() {
  using namespace rancha;
  VideoPositions p;
  // Too near the start: not remembered. Too near the end: treated as watched.
  rememberVideoPosition(p, "/v/a.mkv", 5, 3600, 1000);
  CHECK(p.empty());
  rememberVideoPosition(p, "/v/a.mkv", 600, 3600, 2000);
  CHECK(p.size() == 1);
  CHECK(videoResumeAt(p, "/v/a.mkv", 3600) == 600);
  CHECK(videoResumeAt(p, "/v/b.mkv", 3600) == 0.0);
  rememberVideoPosition(p, "/v/a.mkv", 3590, 3600, 3000);
  CHECK(p.empty());
  rememberVideoPosition(p, "/v/a.mkv", 600, 3600, 4000);
  finishVideoPosition(p, "/v/a.mkv");
  CHECK(p.empty());

  // A file that got shorter than the saved place starts over instead of jumping past the end.
  p["/v/x.mkv"] = VideoPosition{500, 3600, 10};
  CHECK(videoResumeAt(p, "/v/x.mkv", 400) == 0.0);
  CHECK(videoResumeAt(p, "/v/x.mkv", 0) == 500);

  // JSON round trip, and broken rows are dropped.
  p.clear();
  rememberVideoPosition(p, "/v/one.mkv", 120, 600, 10);
  rememberVideoPosition(p, "/v/two.mp4", 300, 3600, 20);
  const auto json = videoPositionsToJson(p);
  const VideoPositions back = sanitizeVideoPositions(nlohmann::json::parse(json.dump()));
  CHECK(back == p);
  const nlohmann::json damaged{
      {"/v/short", {{"seconds", 3}, {"duration", 100}, {"updated", 1}}},
      {"/v/bad", {{"seconds", "x"}, {"duration", 100}}},
      {"/v/negative", {{"seconds", -50}, {"duration", 100}}},
      {"/v/finished", {{"seconds", 90}, {"duration", 100}}},
      {"", {{"seconds", 50}, {"duration", 100}}},
      {"/v/good", {{"seconds", 250}, {"duration", 3600}, {"updated", 5}}},
  };
  const VideoPositions clean = sanitizeVideoPositions(damaged);
  CHECK(clean.size() == 1);
  CHECK(clean.count("/v/good") == 1);
  CHECK(clean.at("/v/good").seconds == 250);
  CHECK(sanitizeVideoPositions(nlohmann::json::array()).empty());

  // The oldest entries go when the list is full.
  VideoPositions many;
  for (int i = 0; i < kMaxVideoPositions + 5; ++i)
    rememberVideoPosition(many, "/v/" + std::to_string(i) + ".mkv", 100, 3600, i + 1);
  CHECK(static_cast<int>(many.size()) == kMaxVideoPositions);
  CHECK(many.count("/v/0.mkv") == 0);
  CHECK(many.count("/v/4.mkv") == 0);
  CHECK(many.count("/v/5.mkv") == 1);
  CHECK(many.count("/v/504.mkv") == 1);
}
