# Rancha v2.2.4

This release improves keyboard navigation and search in the music player, fixes the default working folder for Windows games, makes updates easier to keep track of, and smooths out the maximize / restore animation on Windows.

## What's new

- Music player keyboard control:
  - While the player is shown, the song list holds the keyboard: Up/Down move the highlighted song, and Space or Enter plays it.
  - Clicking the search box focuses it as usual; clicking another panel returns focus to the song list and clears the search box focus. Esc clears the search and returns to the list.
- The top bar search is scoped to the current tab, and is hidden while the music player has its own search box. The Music tab placeholder now reads "Search in musics".
- Available updates are remembered between launches, so the update notice does not have to be rediscovered on every start.
- Added release notes template and release checklist documentation.

## Fixes

- Fixed keyboard focus and navigation in the music player: playback buttons, volume slider, and seek bar no longer leave the keyboard without a working song list; Up/Down and Space/Enter control the highlighted song, while search keeps normal click-to-focus behavior.
- Fixed Windows games failing when no Working folder was set (for example a game looking for its Content folder next to the executable): the executable's own folder is now used by default, and an explicit Working folder is respected. Linux already used the program's own folder and keeps the same behavior.
- Fixed a sudden jump at the end of the Windows maximize / restore animation. The window is now resized frame by frame so the layout reflows smoothly and the final frame matches the final window size.
- Fixed search scope when a tab's top-level search is used while a nested folder is open.

## Notes

- Windows uses the new live window resize animation while the system maximize/restore transition is muted; Linux continues to use the desktop compositor's native animation.
- Update checks and downloads still require an internet connection; installing an update restarts Rancha as before.
