## Rancha v2.2.7

### Games
- Games are now grouped by source with clear section headers:
  **Epic Games**, **Steam**, and **Added manually** (collections stay first).
- Fixed store grouping/order not updating until the store filter was
  toggled; store state changes now refresh the Games page automatically.
- Added a single-select **All games / Installed / Emulated** filter above
  the Games page, independent from tags and the store filter.
  Default is **All games**.
- Grouping and filters work in covers, compact and list views.

### Startup
- Smoother startup splash animation in release builds: the rotating ring
  is now cached and animated on the GPU, and the progress capsule no
  longer repaints an expensive canvas shadow every frame.
- Splash duration and timeline remain unchanged.

### Library & Settings
- Added controller settings and button remapping improvements.
- Added playtime tracking and prefix management.
- Added new library filters and improved library view behavior.

### Reader & Video
- Fixed blank pages when reopening a previously opened book; pages now
  reload automatically when opening finishes.
- Reader and video player polish and bug fixes, including async reader
  improvements and more reliable page image URL handling.

### Other
- Filtered the noisy TagLib `TDAT` warning from application logs.
