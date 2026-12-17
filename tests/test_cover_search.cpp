// Song cover search for the tag editor: the MusicBrainz query, reading its replies, the allowed picture hosts.
#include <string>

#include "check.h"
#include "rancha/cover_search.h"

void testCoverSearch() {
  // Lucene phrases: backslashes and quotes get a backslash.
  CHECK(rancha::luceneQuote("plain") == "plain");
  CHECK(rancha::luceneQuote("a \"b\"") == "a \\\"b\\\"");
  CHECK(rancha::luceneQuote("c\\d") == "c\\\\d");

  // The search URL: nothing without an album or title, the title stands in for a missing album.
  CHECK(rancha::coverSearchUrl("Artist", "", "").empty());
  CHECK(rancha::coverSearchUrl("Artist", "  ", " ").empty());
  // With a title: the song's own search (recordings), so a wrong or empty album tag does not matter.
  const std::string rec = "https://musicbrainz.org/ws/2/recording/?fmt=json&limit=25&query=";
  const std::string rel = "https://musicbrainz.org/ws/2/release/?fmt=json&limit=12&query=";
  const std::string withTitle = rancha::coverSearchUrl("The Band", "Abbey Road", "Something");
  CHECK(withTitle.rfind(rec, 0) == 0);
  CHECK(withTitle.find("Something") != std::string::npos);
  CHECK(withTitle.find("Abbey") == std::string::npos);
  CHECK(withTitle.find("artist") != std::string::npos);
  CHECK(withTitle.find(' ') == std::string::npos);  // encoded
  // Only an album: the album search.
  const std::string albumOnly = rancha::coverSearchUrl("The Band", "Abbey Road", "");
  CHECK(albumOnly.rfind(rel, 0) == 0);
  CHECK(albumOnly.find("Abbey") != std::string::npos);
  const std::string single = rancha::coverSearchUrl("", "", "Lonely");
  CHECK(single.rfind(rec, 0) == 0);
  CHECK(single.find("Lonely") != std::string::npos);
  CHECK(single.find("artist") == std::string::npos);
  // A recording answer: its releases, one picture per album (release group), the recording's artist as a fallback.
  {
    const std::string g = "11111111-2222-3333-4444-555555555555";
    const std::string body = std::string(R"({"recordings":[{"artist-credit":[{"name":"Rec Artist"}],"releases":[)") +
        R"({"id":"aaaaaaaa-0000-0000-0000-000000000001","title":"First","release-group":{"id":")" + g + R"("}},)" +
        R"({"id":"aaaaaaaa-0000-0000-0000-000000000002","title":"Same album","release-group":{"id":")" + g + R"("}},)" +
        R"({"id":"aaaaaaaa-0000-0000-0000-000000000003","title":"Other"}]}]})";
    const auto found = rancha::parseCoverSearch(body);
    CHECK(found.size() == 2);
    if (found.size() == 2) {
      CHECK(found[0].title == "First");
      CHECK(found[0].imageUrl == "https://coverartarchive.org/release-group/" + g + "/front-500");
      CHECK(found[1].imageUrl == "https://coverartarchive.org/release/aaaaaaaa-0000-0000-0000-000000000003/front-500");
      CHECK(found[0].artist == "Rec Artist");
    }
  }

  // Replies.
  CHECK(rancha::parseCoverSearch("").empty());
  CHECK(rancha::parseCoverSearch("not json").empty());
  CHECK(rancha::parseCoverSearch("[]").empty());
  CHECK(rancha::parseCoverSearch("{\"releases\":5}").empty());
  const std::string body = R"({"releases":[
    {"id":"B84EE12A-09EF-421B-82DE-0441A926375B","title":"Abbey Road","date":"1969-09-26","country":"GB",
     "artist-credit":[{"name":"A","joinphrase":" feat. "},{"artist":{"name":"B"}}]},
    {"title":"no id"},
    {"id":"../../evil","title":"bad id"},
    {"id":"0a1b2c3d-0000-4000-8000-000000000001","title":"Second"}
  ]})";
  const auto found = rancha::parseCoverSearch(body);
  CHECK(found.size() == 2);
  if (found.size() == 2) {
    CHECK(found[0].releaseId == "b84ee12a-09ef-421b-82de-0441a926375b");
    CHECK(found[0].title == "Abbey Road");
    CHECK(found[0].artist == "A feat. B");
    CHECK(found[0].date == "1969-09-26");
    CHECK(found[0].country == "GB");
    CHECK(found[0].thumbUrl == "https://coverartarchive.org/release/b84ee12a-09ef-421b-82de-0441a926375b/front-250");
    CHECK(found[0].imageUrl == "https://coverartarchive.org/release/b84ee12a-09ef-421b-82de-0441a926375b/front-500");
    CHECK(found[0].fullUrl == "https://coverartarchive.org/release/b84ee12a-09ef-421b-82de-0441a926375b/front");
    CHECK(found[1].title == "Second");
    CHECK(found[1].artist.empty());
    CHECK(found[1].date.empty());
  }

  // Picture hosts.
  CHECK(rancha::isCoverHost("https://coverartarchive.org/release/x/front-250"));
  CHECK(rancha::isCoverHost("https://ia800100.us.archive.org/1/items/a.jpg"));
  CHECK(rancha::isCoverHost("https://archive.org/download/a.jpg"));
  CHECK(rancha::isCoverHost("https://is1-ssl.mzstatic.com/image/thumb/a/600x600bb.jpg"));
  CHECK(!rancha::isCoverHost("https://mzstatic.com.evil.com/a.jpg"));
  CHECK(!rancha::isCoverHost("https://evilmzstatic.com/a.jpg"));
  CHECK(rancha::isCoverHost("HTTPS://CoverArtArchive.org/x"));
  CHECK(rancha::isCoverHost("https://coverartarchive.org:443/x"));
  CHECK(!rancha::isCoverHost("http://coverartarchive.org/x"));
  CHECK(!rancha::isCoverHost("https://coverartarchive.org:8080/x"));
  CHECK(!rancha::isCoverHost("https://evilarchive.org/x"));
  CHECK(!rancha::isCoverHost("https://archive.org.evil.com/x"));
  CHECK(!rancha::isCoverHost("https://user@coverartarchive.org/x"));
  CHECK(!rancha::isCoverHost("https://"));
  CHECK(!rancha::isCoverHost("file:///etc/passwd"));
}
