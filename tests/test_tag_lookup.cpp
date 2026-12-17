// Online tag fix for the tag editor: the two search URLs, reading the MusicBrainz and iTunes replies, the allowed hosts.
#include <string>

#include "check.h"
#include "rancha/tag_lookup.h"

void testTagLookup() {
  // URLs: nothing without a title; encoded; the album only ranks.
  CHECK(rancha::musicBrainzTagUrl("Artist", "Album", "").empty());
  CHECK(rancha::musicBrainzTagUrl("Artist", "Album", "  ").empty());
  CHECK(rancha::itunesTagUrl("Artist", "").empty());
  const std::string mb = rancha::musicBrainzTagUrl("The Band", "Abbey Road", "Something");
  CHECK(mb.rfind("https://musicbrainz.org/ws/2/recording/?fmt=json&limit=10&query=", 0) == 0);
  CHECK(mb.find("Something") != std::string::npos);
  CHECK(mb.find("Abbey") != std::string::npos);
  CHECK(mb.find(' ') == std::string::npos);
  CHECK(rancha::musicBrainzTagUrl("", "", "Lonely").find("artist") == std::string::npos);
  CHECK(rancha::musicBrainzTagUrl("", "", "Lonely").find("release") == std::string::npos);
  const std::string it = rancha::itunesTagUrl("The Band", "Something");
  CHECK(it.rfind("https://itunes.apple.com/search?media=music&entity=song&limit=10&term=", 0) == 0);
  CHECK(it.find("Something") != std::string::npos);
  CHECK(it.find(' ') == std::string::npos);

  // A MusicBrainz reply: the album comes before the compilation; the genre is the most used tag.
  {
    const std::string body = R"({"recordings":[
      {"id":"r1","score":100,"title":"Something","artist-credit":[{"name":"The Beatles","joinphrase":""}],
       "first-release-date":"1969-09-26",
       "tags":[{"count":1,"name":"rock"},{"count":5,"name":"classic rock"}],
       "releases":[
         {"id":"aaaaaaaa-0000-0000-0000-000000000001","title":"Greatest Hits","date":"1990",
          "release-group":{"id":"g1","primary-type":"Album","secondary-types":["Compilation"]},
          "media":[{"position":1,"track":[{"number":"4"}],"track-count":10}]},
         {"id":"aaaaaaaa-0000-0000-0000-000000000002","title":"Abbey Road","date":"1969-09-26","medium-count":1,
          "artist-credit":[{"name":"The Beatles"}],"release-group":{"id":"g2","primary-type":"Album"},
          "media":[{"position":1,"track":[{"number":"2"}],"track-count":17}]}
       ]},
      {"title":"Lonely","artist-credit":[{"name":"X"}],"first-release-date":"2001-05"},
      {"title":""},
      {"title":"Vinyl","releases":[{"id":"x","title":"Disc set","medium-count":3,
          "media":[{"position":2,"track":[{"number":"A1"}],"track-count":8}]}]}
    ]})";
    const auto found = rancha::parseMusicBrainzTags(body);
    CHECK(found.size() == 4);
    if (found.size() == 4) {
      CHECK(found[0].source == "MusicBrainz");
      CHECK(found[0].title == "Something");
      CHECK(found[0].artist == "The Beatles");
      CHECK(found[0].album == "Abbey Road");
      CHECK(found[0].albumArtist == "The Beatles");
      CHECK(found[0].genre == "Classic Rock");
      CHECK(found[0].year == 1969);
      CHECK(found[0].track == 2);
      CHECK(found[0].trackTotal == 17);
      CHECK(found[0].disc == 0);
      CHECK(found[0].discTotal == 0);
      CHECK(found[0].thumbUrl == "https://coverartarchive.org/release/aaaaaaaa-0000-0000-0000-000000000002/front-250");
      CHECK(found[0].coverUrl == "https://coverartarchive.org/release/aaaaaaaa-0000-0000-0000-000000000002/front-500");
      CHECK(found[2].thumbUrl.empty());  // no release
      CHECK(found[3].coverUrl.empty());  // a release id that is not a UUID
      CHECK(found[1].album == "Greatest Hits");
      CHECK(found[1].albumArtist.empty());
      CHECK(found[1].year == 1990);
      CHECK(found[1].track == 4);
      CHECK(found[1].trackTotal == 10);
      CHECK(found[2].title == "Lonely");
      CHECK(found[2].album.empty());
      CHECK(found[2].year == 2001);
      CHECK(found[3].track == 0);
      CHECK(found[3].disc == 2);
      CHECK(found[3].discTotal == 3);
    }
  }
  CHECK(rancha::parseMusicBrainzTags("").empty());
  CHECK(rancha::parseMusicBrainzTags("not json").empty());
  CHECK(rancha::parseMusicBrainzTags("[]").empty());
  CHECK(rancha::parseMusicBrainzTags("{\"recordings\":5}").empty());

  // An iTunes reply: only songs; a single-disc album has no disc number.
  {
    const std::string body = R"json({"resultCount":3,"results":[
      {"wrapperType":"track","kind":"song","artistName":"The Beatles","collectionName":"Abbey Road (Remastered)",
       "trackName":"Something","collectionArtistName":"The Beatles",
       "artworkUrl100":"https://is1-ssl.mzstatic.com/image/thumb/Music/ab/cd/ef/100x100bb.jpg","primaryGenreName":"Rock",
       "releaseDate":"1969-09-26T07:00:00Z","trackNumber":2,"trackCount":17,"discNumber":1,"discCount":1},
      {"wrapperType":"collection","collectionName":"Album only"},
      {"wrapperType":"track","trackName":"Disc two","artistName":"A","collectionName":"Box","trackNumber":3,
       "trackCount":10,"discNumber":2,"discCount":3,"releaseDate":"2010-01-01T08:00:00Z"}
    ]})json";
    const auto found = rancha::parseItunesTags(body);
    CHECK(found.size() == 2);
    if (found.size() == 2) {
      CHECK(found[0].source == "iTunes");
      CHECK(found[0].title == "Something");
      CHECK(found[0].artist == "The Beatles");
      CHECK(found[0].album == "Abbey Road (Remastered)");
      CHECK(found[0].albumArtist == "The Beatles");
      CHECK(found[0].genre == "Rock");
      CHECK(found[0].year == 1969);
      CHECK(found[0].track == 2);
      CHECK(found[0].trackTotal == 17);
      CHECK(found[0].disc == 0);
      CHECK(found[0].discTotal == 0);
      CHECK(found[0].coverUrl == "https://is1-ssl.mzstatic.com/image/thumb/Music/ab/cd/ef/600x600bb.jpg");
      CHECK(found[1].coverUrl.empty());
      CHECK(found[0].thumbUrl == "https://is1-ssl.mzstatic.com/image/thumb/Music/ab/cd/ef/100x100bb.jpg");
      CHECK(found[1].thumbUrl.empty());
      CHECK(found[1].title == "Disc two");
      CHECK(found[1].disc == 2);
      CHECK(found[1].discTotal == 3);
      CHECK(found[1].albumArtist.empty());
      CHECK(found[1].genre.empty());
      CHECK(found[1].year == 2010);
    }
  }
  CHECK(rancha::parseItunesTags("").empty());
  CHECK(rancha::parseItunesTags("{\"results\":{}}").empty());

  // Hosts.
  CHECK(rancha::isTagHost("https://musicbrainz.org/ws/2/recording/?fmt=json"));
  CHECK(rancha::isTagHost("https://itunes.apple.com/search?term=a"));
  CHECK(rancha::isTagHost("HTTPS://MusicBrainz.org:443/x"));
  CHECK(!rancha::isTagHost("http://musicbrainz.org/x"));
  CHECK(!rancha::isTagHost("https://musicbrainz.org.evil.com/x"));
  CHECK(!rancha::isTagHost("https://evilmusicbrainz.org/x"));
  CHECK(!rancha::isTagHost("https://user@itunes.apple.com/x"));
  CHECK(!rancha::isTagHost("https://itunes.apple.com:8080/x"));
  CHECK(!rancha::isTagHost("https://"));
  CHECK(!rancha::isTagHost("file:///etc/passwd"));
}
