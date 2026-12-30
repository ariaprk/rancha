## Rancha v2.2.8

### Music Search
- Fixed the one-keystroke lag in the player's search page: results now update
  immediately for the text that is actually typed instead of showing the
  previous query's results.
- Search results are now ranked by field: **title**, then **artist / album
  artist**, then **album**, then the remaining searchable fields. Exact,
  starting and word-start matches come before mid-string matches.
- Queries shorter than two characters no longer flash an empty list while
  letters are being deleted; the last valid results stay visible, matching
  Tauon's search behavior.
- The same query now always returns the same songs in the same order.

### Library Search
- The song library shown while the music player is hidden now uses the same
  full song search (title, artist, album, album artist, genre, file name and
  tags) with the same ranking, instead of filtering only by title, artist
  and album.
- Global top-bar search now also searches a song's own title, artist and
  album metadata, and refreshes an active search when audio metadata changes.
- Verified search across **Home, Games, Videos, Reading / Manga, Apps and
  Favorites**; added regression tests for ranking and per-section searches.
- Audited the remaining local search/filter fields (folder import, Steam
  import, emulator downloads and the subtitle picker) and confirmed they
  filter correctly.
