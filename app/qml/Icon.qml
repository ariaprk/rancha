import QtQuick
import QtQuick.Shapes

// A small line icon (same drawings as the Electron app, 24x24 grid), drawn as a vector path in the given color.
Item {
  id: root
  property string name
  property color color: "white"
  property real size: 20
  property real lineWidth: 1.8
  implicitWidth: size
  implicitHeight: size
  width: size
  height: size

  readonly property var paths: ({
    "home": "M3 11l9-8 9 8 M5 10v10h5v-6h4v6h5V10",
    "list": "M4 6h16M4 12h16M4 18h16",
    "star": "M12 3l2.8 5.8 6.2.8-4.5 4.4 1.1 6.3L12 17.3 6.4 20.3l1.1-6.3L3 9.6l6.2-.8z",
    "clock": "M3 12a9 9 0 1 0 18 0a9 9 0 1 0 -18 0 M12 7v5l3 2",
    "sliders": "M4 7h10M18 7h2M4 17h2M10 17h10 M14 7a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M6 17a2 2 0 1 0 4 0a2 2 0 1 0 -4 0",
    "search": "M4 11a7 7 0 1 0 14 0a7 7 0 1 0 -14 0 M20 20l-4-4",
    "folder": "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
    "play": "M8 5l11 7-11 7z",
    "film": "M5 4h14a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z M7 4v16M17 4v16M3 9h4M3 15h4M17 9h4M17 15h4",
    "book": "M4 4.5A2.5 2.5 0 0 1 6.5 2H20v17H6.5A2.5 2.5 0 0 0 4 21.5z M4 4.5v17",
    "note": "M9 18V6l10-2v12 M4 18a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0 -5 0 M14 16a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0 -5 0",
    "chevL": "M15 6l-6 6 6 6",
    "chevR": "M9 6l6 6-6 6",
    "collapse": "M11 6l-6 6 6 6M19 6l-6 6 6 6",
    "expand": "M13 6l6 6-6 6M5 6l6 6-6 6",
    "plus": "M12 5v14M5 12h14",
    "check": "M5 12.5l4.5 4.5L19 7.5",
    "viewCovers": "M5.5 3h4a1.5 1.5 0 0 1 1.5 1.5v7a1.5 1.5 0 0 1-1.5 1.5h-4A1.5 1.5 0 0 1 4 11.5v-7A1.5 1.5 0 0 1 5.5 3z M14.5 3h4A1.5 1.5 0 0 1 20 4.5v7a1.5 1.5 0 0 1-1.5 1.5h-4a1.5 1.5 0 0 1-1.5-1.5v-7A1.5 1.5 0 0 1 14.5 3z M4 17h7M13 17h7M4 21h5M13 21h5",
    "viewCompact": "M4 3h3a1 1 0 0 1 1 1v3a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z M10.5 3h3a1 1 0 0 1 1 1v3a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z M17 3h3a1 1 0 0 1 1 1v3a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z M4 10h3a1 1 0 0 1 1 1v3a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1v-3a1 1 0 0 1 1-1z M10.5 10h3a1 1 0 0 1 1 1v3a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1v-3a1 1 0 0 1 1-1z M17 10h3a1 1 0 0 1 1 1v3a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1v-3a1 1 0 0 1 1-1z M4 17h3a1 1 0 0 1 1 1v2a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1v-2a1 1 0 0 1 1-1z M10.5 17h3a1 1 0 0 1 1 1v2a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1v-2a1 1 0 0 1 1-1z M17 17h3a1 1 0 0 1 1 1v2a1 1 0 0 1-1 1h-3a1 1 0 0 1-1-1v-2a1 1 0 0 1 1-1z",
    "viewList": "M4 6h16M4 12h16M4 18h16",
    "sort": "M4 6h10M4 12h7M4 18h4 M17 4v16 M14 7l3-3 3 3 M14 17l3 3 3-3",
    "apps": "M5 3h4a2 2 0 0 1 2 2v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z M15 3h4a2 2 0 0 1 2 2v4a2 2 0 0 1-2 2h-4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z M5 13h4a2 2 0 0 1 2 2v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4a2 2 0 0 1 2-2z M15 13h4a2 2 0 0 1 2 2v4a2 2 0 0 1-2 2h-4a2 2 0 0 1-2-2v-4a2 2 0 0 1 2-2z",
    "tag": "M3 12V4h8l10 10-8 8z M7.5 8.5a1 1 0 1 0 2 0a1 1 0 1 0 -2 0",
    "chevDown": "M6 9l6 6 6-6",
    "close": "M6 6l12 12M18 6L6 18",
    // music (R11): drawn for Rancha on the same 24x24 line grid
    "pause": "M8 5v14 M16 5v14",
    "next": "M6 5l9 7-9 7z M18 5v14",
    "prev": "M18 5l-9 7 9 7z M6 5v14",
    "shuffle": "M4 7h3l10 10h3 M4 17h3l3-3 M14 10l3-3h3 M18 5l2 2-2 2 M18 15l2 2-2 2",
    "repeat": "M4 12V9a2 2 0 0 1 2-2h12 M15 4l3 3-3 3 M20 12v3a2 2 0 0 1-2 2H6 M9 20l-3-3 3-3",
    "volume": "M4 9h4l5-4v14l-5-4H4z M16 9a4 4 0 0 1 0 6 M18.5 6.5a7.5 7.5 0 0 1 0 11",
    "mute": "M4 9h4l5-4v14l-5-4H4z M16 9l5 6 M21 9l-5 6",
    "lyrics": "M4 6h16 M4 10h12 M4 14h16 M4 18h9",
    "queue": "M4 6h11M4 12h11M4 18h7 M16 15l5 3-5 3z",
    "trash": "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
    "edit": "M4 20h4L19 9l-4-4L4 16z",
    "mini": "M4 5h16v14H4z M12 12h6v5h-6z",
    "tray": "M3 13l3-8h12l3 8v6H3z M3 13h5l2 3h4l2-3h5",
    "refresh": "M20 12a8 8 0 1 1-2.34-5.66 M20 4v5h-5",
    "palette": "M12 3a9 9 0 1 0 0 18c1.1 0 1.5-.8 1.5-1.5 0-.9-.7-1.3-.7-2.2 0-.8.6-1.3 1.4-1.3H16a5 5 0 0 0 5-5c0-4.4-4-8-9-8z M7.5 11.5h.01 M10 7.5h.01 M14.5 7.5h.01",
    "gamepad": "M6 8h12a4 4 0 0 1 4 4v2a3 3 0 0 1-5.4 1.8L15 14H9l-1.6 1.8A3 3 0 0 1 2 14v-2a4 4 0 0 1 4-4z M7 10v4M5 12h4 M16 11h.01M18 13h.01",
    "wine": "M8 3h8l-.4 5.5a3.6 3.6 0 0 1-7.2 0z M12 12v8 M8 21h8",
    "image": "M4 5h16v14H4z M4 16l5-5 4 4 2-2 5 5 M15 9a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0 -3 0",
    "save": "M12 3v12 M7 10l5 5 5-5 M5 21h14",
    "download": "M12 4v11 M7 10l5 5 5-5 M4 21h16",
    "store": "M5 8h14l1 12H4z M9 8V6a3 3 0 0 1 6 0v2",
    "eye": "M2.5 12s3.5-6.5 9.5-6.5S21.5 12 21.5 12s-3.5 6.5-9.5 6.5S2.5 12 2.5 12z M15 12a3 3 0 1 1-6 0a3 3 0 0 1 6 0z",
    "info": "M3 12a9 9 0 1 0 18 0a9 9 0 1 0 -18 0 M12 11v6 M12 7.5v.01",
    // video player: drawn for Rancha on the same 24x24 line grid
    "fullscreen": "M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5",
    "fullscreenExit": "M9 4v5H4 M15 4v5h5 M9 20v-5H4 M15 20v-5h5",
    "subtitles": "M4 5h16a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1z M6 10h4 M12 10h6 M6 14h7 M15 14h3",
    "rewind": "M11 12l7-5v10z M4 12l7-5v10z",
    "forward": "M13 12l-7-5v10z M20 12l-7-5v10z",
    "camera": "M4 8h3l2-3h6l2 3h3a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V9a1 1 0 0 1 1-1z M12 17a3.5 3.5 0 1 0 0-7a3.5 3.5 0 0 0 0 7z",
    "rotate": "M20 12a8 8 0 1 1-8-8 M20 4v5h-5",
    "gauge": "M4 16a8 8 0 1 1 16 0 M12 16l4-5 M8 19h8",
    "stats": "M4 20V10 M10 20V4 M16 20v-7 M22 20H2",
    "zoomIn": "M11 4a7 7 0 1 0 0 14a7 7 0 0 0 0-14z M20 20l-4-4 M8 11h6 M11 8v6",
    "zoomOut": "M11 4a7 7 0 1 0 0 14a7 7 0 0 0 0-14z M20 20l-4-4 M8 11h6",
    "loopAB": "M4 10V8a2 2 0 0 1 2-2h12 M15 3l3 3-3 3 M20 14v2a2 2 0 0 1-2 2H6 M9 21l-3-3 3-3",
    "chevUp": "M6 15l6-6 6 6",
    "aspect": "M4 6h16v12H4z M8 9H6v2 M16 15h2v-2",
    "monitor": "M4 5h16v11H4z M8 20h8 M12 16v4",
    "audio": "M4 9h4l5-4v14l-5-4H4z M16 9a4 4 0 0 1 0 6",
    "minimize": "M5 12h14",
    "maximize": "M5 5h14v14H5z",
    "restore": "M8 8h11v11H8z M5 16V5h11"
  })

  Shape {
    width: 24
    height: 24
    scale: root.size / 24
    transformOrigin: Item.TopLeft
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
      strokeColor: root.color
      strokeWidth: root.lineWidth
      fillColor: "transparent"
      capStyle: ShapePath.RoundCap
      joinStyle: ShapePath.RoundJoin
      PathSvg { path: root.paths[root.name] || "" }
    }
  }
}
