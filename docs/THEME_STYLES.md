# Theme styles (component looks)

Status: Phase 4 of the theme plan. The Button has looks (`buttonLook`). Cards and covers have looks too (`cardLook`). A theme pack chooses them with optional keys in a variant of `pack.json`. A pack without them uses `flat`.

## Layers

- **Tokens** (`core/include/rancha/theme.h`): colors, radii, `borderWidth`, `spacing`, `type`, `controls`, `buttonLook`, `cardLook`, `surfaceLook`, `fontFamily`.
  `makePalette` fills them from the design of the pack. Missing values keep today's defaults.
- **Pack reader** (`core/src/theme_packs.cpp`): reads the optional `buttonLook`, `cardLook`, `surfaceLook` and `style` of a variant, next to `ambientStrength`.
- **ThemeBridge** (`app/ThemeBridge.h`, `app/ThemeBridge.cpp`): gives the tokens to QML (`controlSizes`, `typeScale`, `buttonLook`, `cardLook`, `surfaceLook`, `borderWidth`, `radius`, `radiusSmall`, ...). `applyFont` sets the app font from the pack's `fontFamily`.
- **Components**: behavior stays in the component. The look only changes how it is drawn.
  - `app/qml/RButton.qml`: press, keys, focus, tooltip, sound, and the look table.
  - `app/qml/SettingsCard.qml` and `app/qml/CoverCard.qml`: the card look (a gloss over the top half, and a brighter edge on SettingsCard).

## Look contract

- Look names are listed once per kind, in `rancha::buttonLookNames()` and `rancha::cardLookNames()` (`core/src/theme.cpp`). Both currently list `flat` and `aero`.
- In `pack.json`, `buttonLook` and `cardLook` must be one of those names. Any other value, or a value that is not text, makes the pack invalid, so the Store card shows an error and a typo is noticed early.
- Without a pack value the look is `flat`. In C++ an unknown name is read as `flat` (`sanitizeButtonLook`, `sanitizeCardLook`). In QML anything other than `aero` is drawn as `flat`.
- A look row in `RButton.lookTable` has:
  - `sheen`: opacity of the glossy top half (0 = none),
  - `edge`: whether a bright border is drawn,
  - `edgeColor`: the color of that border.
- A button can set its own `look`. Otherwise it follows `ThemeBridge.buttonLook`.

## Style object (font, radii, sizes)

An optional `style` object in a variant sets the shape and size of the app. Every key is optional. A missing key keeps today's value.

```json
"style": {
  "fontFamily": "Segoe UI",
  "radius": 3,
  "radiusSmall": 2,
  "borderWidth": 1,
  "spacing": { "md": 14 },
  "text": { "small": 12, "body": 12 },
  "controls": { "buttonSmall": 19, "button": 23 }
}
```

- `fontFamily`: a font family name (letters, digits, spaces, `- _ .`, up to 64 characters). It becomes the app font, and `ThemeBridge.fontBold` and `fontMedium` use it too. Size and weight stay the ones `main.cpp` sets. The font must be installed on the device, or Qt uses a fallback.
- `radius` and `radiusSmall`: 0 to 32. They replace the corners setting for that pack (`radius` for cards and panels, `radiusSmall` for buttons and small things).
- `borderWidth`: 0 to 4. The frame line of cards, menus and inputs, and the border of a button without focus.
- `spacing`: `xs`, `sm`, `md`, `lg`, `xl`, each 0 to 64.
- `text`: `small` and `body`, each 6 to 40 (text sizes in px).
- `controls`: `buttonSmall` and `button`, each 16 to 80 (heights in px).

Values outside the range are clamped. A value of the wrong type, or an unsafe font name, makes the pack invalid, and its error is shown in the Store and in Settings.

What reads these tokens today:
- The app font (`fontFamily`), `RButton` (text size, height, border width), `RMenu` (corners and border width), and the window buttons in `WindowControls` (corner radius).
- Many components still have fixed numbers: about 160 corner radii, 73 border widths and 578 text sizes in `app/qml`. The style does not reach them yet, so a pack that wants a fully different look needs those moved to tokens first.

## Test a pack before it is published

A dev build can load a pack from a folder on disk, so a theme is tested before its pack is pushed and before its `minRancha` is released. The steps are in the README, section "Develop and test a theme pack without publishing" (and `rancha-store/README.md`). Release builds ignore this. Dev packs are marked `(dev)` in Settings → Appearance and skip the `minRancha` check. A pack can also be copied straight into the installed packs folder — see the same README section.

## Compatibility

- `buttonLook`, `cardLook` and `surfaceLook` are optional keys. They need no format bump (a colors-only pack stays at format 2), so no migration is needed. Packs that ship fonts or pictures in `assets` use format 3 (see `rancha-store/README.md`). Packs without the keys keep working unchanged, and so do saved settings.
- Older Rancha builds ignore the keys and draw `flat`. A theme that depends on `aero` or on `style` should set `minRancha` to the first release that ships these keys, so older builds refuse it with an update message. Before a release, check that `minRancha` matches that release.
- The default pack `rancha` sets neither key, so it looks the same as before.

## Adding a look

1. Add the name to `buttonLookNames()` or `cardLookNames()` in `core/src/theme.cpp`.
2. For a button, add a row with the same name to `lookTable` in `app/qml/RButton.qml`. For a card, add a branch to the gloss or the border in `app/qml/SettingsCard.qml` and `app/qml/CoverCard.qml`.
3. Add a check to `tests/test_theme_tokens.cpp`.
4. Build, then look at it on a page that uses cards and buttons.

No page needs to change for a new look.

## Surface look (menus, dialogs, panels)

- Key `surfaceLook` in a variant of `pack.json`: `flat` (default) or `aero`. Token `surfaceLook` in `theme.h`, `ThemeBridge.surfaceLook` in QML.
- Names are listed in `rancha::surfaceLookNames()`. Each name needs a branch in every QML file that draws a surface with it.
- Now: `app/qml/RMenu.qml` draws the aero border. The window buttons (`app/qml/WindowControls.qml`) draw a gloss when `buttonLook` is `aero`, and the mini player (`app/qml/MiniPlayer.qml`) uses `SurfaceGloss`. Dialog, panel and menu backgrounds add `SurfaceGloss {}` as their last child; it is invisible in the flat look.

## Known limits (not done yet)

- Looks have no per-theme colors and no real blur or layered shadows. Qt Quick draws only a gradient sheen.
- The card look covers SettingsCard and CoverCard only. Dialog, panel and menu backgrounds draw `surfaceLook` through `app/qml/SurfaceGloss.qml`. The pop-up menu also draws its own border.
- The CoverCard gloss is drawn over the cover picture and the initials. It has not been checked on pictures with light tops.
- The danger colors (`#c0392b`, `#d94b4b`) are still written in `RButton.qml`. They should become tokens later.
- No test checks that the look name lists in C++ and in the QML files match.
- The Store template (`rancha-store/themes/_template/README.md`) and the Store README describe the look keys, the `style` object and format 3 `assets`.
- The Qt QML tests cannot run in the Linux sandbox used for core tests. Visual checks are done by hand, on the user's device.
