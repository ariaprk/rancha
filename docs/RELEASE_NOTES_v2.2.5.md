# Rancha v2.2.5

This release reworks the music player's keyboard controls and search, adds the skin engine with the Windows 7 Aero look and theme pack format 3, refreshes the startup splash and app icons, and fixes Epic library refresh and single-instance launching.

## What's new

- Music player keyboard control:
  - **Enter** plays the highlighted song, starting it from the beginning; **Space** only pauses and resumes playback.
- A new Tauon Music Box–inspired search page in the music player:
  - Typing a letter on the keyboard opens a temporary full-page search over the player, with that letter already in the field. The search button in the song list header opens the same page.
  - Songs are listed from the second character; the first character shows no results yet.
  - Up/Down move through the matches, **Enter** plays the selected song and closes the search page, and a middle click adds a song to the queue.
  - **Esc** (or Backspace on an empty field) closes the page.
  - The search does not filter the song list, so the playlist's own rows and scroll position stay exactly where they were.
- Skin engine with component looks (`buttonLook`, `cardLook`, `surfaceLook`) and theme pack format 3: a theme pack can ship its own fonts and pictures as verified assets, and the **Windows 7 Aero** theme pack is available in Rancha Store.
- New startup splash animation and refreshed Rancha app and sidebar icons.
- Linux AppImage now installs itself and adds a desktop entry on first launch, like the Windows portable build.

## Fixes

- Fixed Epic library refresh: HTTP/2 is disabled for the catalog requests and catalog lookups are retried, so the library refreshes reliably again.
- Fixed launching a second copy of Rancha: a single running instance per user session is now enforced and the existing window is brought forward.

## Notes

- Theme packs using format 3 assets require Rancha 2.2.5 or newer, as noted in the Store.
- Music search stays inside the playlist currently shown; clear and re-type to look for something else.
- Update checks and downloads still require an internet connection; installing an update restarts Rancha as before.
