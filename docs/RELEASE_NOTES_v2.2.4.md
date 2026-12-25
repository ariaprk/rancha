# Rancha v2.2.4

This release improves keyboard navigation and search in the music player, makes updates easier to keep track of, and smooths out the maximize / restore animation on Windows.

## What's new

- Music player search and keyboard control:
  - Type directly to search, use Up/Down to move between songs, and press Esc to clear the search.
  - The player's search box keeps keyboard focus while using the song list and playback controls.
- The top bar search is scoped to the current tab, and is hidden while the music player has its own search box. The Music tab placeholder now reads "Search in musics".
- Available updates are remembered between launches, so the update notice does not have to be rediscovered on every start.
- Added release notes template and release checklist documentation.

## Fixes

- Fixed keyboard focus in the music player being lost after interacting with the song list, playback buttons, volume slider, or seek bar. Typing to search and Up/Down song navigation now keep working.
- Fixed a sudden jump at the end of the Windows maximize / restore animation. The window is now resized frame by frame so the layout reflows smoothly and the final frame matches the final window size.
- Fixed search scope when a tab's top-level search is used while a nested folder is open.

## Notes

- Windows uses the new live window resize animation while the system maximize/restore transition is muted; Linux continues to use the desktop compositor's native animation.
- Update checks and downloads still require an internet connection; installing an update restarts Rancha as before.
