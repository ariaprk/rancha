import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// "Move on disk…" / "Copy on disk…": the real file or folder is moved/copied on the hard drive. Pick a
// disk-backed collection, one of the main sections, or any folder on disk. Watched folders and the library
// entries are updated together so folder sync does not undo the change.
Popup {
  id: root
  signal done()
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: busy || activeToken !== "" ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 500
  height: Math.min(620, Overlay.overlay ? Overlay.overlay.height - 40 : 620)
  padding: 20

  property var ids: []
  property var targets: []       // [{id, name, depth, current, folder?, section?}]
  property string choice: ""     // target collection or section id
  property string folderOverride: ""  // any folder chosen on disk
  property string heading: ""
  property bool busy: false
  property bool copyMode: false
  property string error: ""
  property string progressText: ""
  property real progress: 0
  property string activeToken: ""

  function start(itemIds) { begin(itemIds, false) }
  function startCopy(itemIds) { begin(itemIds, true) }

  function begin(itemIds, copy) {
    const valid = []
    for (const id of itemIds) {
      const item = LibraryModel.itemById(id)
      if (item.id && !item.isShortcut) valid.push(id)
    }
    ids = LibraryModel.deletable(valid)  // the main sections stay where they are
    if (ids.length === 0) return
    copyMode = copy
    targets = LibraryModel.moveTargets(ids)
    const verb = copy ? "Copy" : "Move"
    heading = ids.length === 1 ? verb + " “" + LibraryModel.itemById(ids[0]).name + "” on disk to…"
                               : verb + " " + ids.length + " items on disk to…"
    choice = ""
    folderOverride = ""
    error = ""
    progressText = ""
    progress = 0
    busy = false
    activeToken = ""
    open()
  }

  readonly property bool canMove: folderOverride !== ""
    || (choice !== "" && !(targets.find(t => t.id === choice) || {}).current)

  function folderLabel(path) {
    if (/^file:/i.test(path)) {
      try {
        let p = decodeURIComponent(path.replace(/^file:\/+/i, "/"))
        if (/^\/[A-Za-z]:/.test(p)) p = p.substring(1)
        return p
      } catch (e) { return path }
    }
    return path
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  FolderDialog {
    id: folderPicker
    title: root.copyMode ? "Choose where to copy on disk" : "Choose where to move on disk"
    onAccepted: {
      root.folderOverride = String(selectedFolder)
      root.choice = ""
      root.error = ""
    }
  }

  Connections {
    target: LibraryModel
    function onFileOperationProgress(token, text, fraction) {
      if (token !== root.activeToken) return
      root.progressText = text
      root.progress = fraction
    }
    function onFileOperationFinished(token, operation, ok, error, result) {
      if (token !== root.activeToken) return
      root.activeToken = ""
      root.busy = false
      root.progressText = ""
      if (!ok) {
        root.error = error
        return
      }
      LibraryModel.clearSelection()
      root.done()
      root.close()
    }
  }

  contentItem: ColumnLayout {
    spacing: 10
    Text {
      text: root.heading
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 18
      elide: Text.ElideRight
      Layout.fillWidth: true
    }
    Text {
      Layout.fillWidth: true
      text: root.copyMode
            ? "The real file or folder is copied on your hard drive. Watched folders and the library are updated so folder sync keeps the copy. To only pin an item inside a collection without copying, use “Add shortcut to collection…”."
            : "The real file or folder is moved on your hard drive. Watched folders and the library entries are updated so folder sync keeps the change. To only pin an item inside a collection without moving anything, use “Add shortcut to collection…”."
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      RButton {
        text: "Choose folder on disk…"
        icon: "folder"
        enabled: !root.busy && root.activeToken === ""
        onClicked: folderPicker.open()
      }
      Text {
        Layout.fillWidth: true
        visible: root.folderOverride !== ""
        text: root.folderOverride !== "" ? "Destination: " + root.folderLabel(root.folderOverride) : ""
        color: ThemeBridge.tint
        font.pixelSize: 12
        elide: Text.ElideMiddle
      }
    }
    ListView {
      id: list
      Layout.fillWidth: true
      Layout.fillHeight: true
      clip: true
      boundsBehavior: Flickable.StopAtBounds
      model: root.targets
      ScrollBar.vertical: RScrollBar {}
      SmoothWheel { flickable: list }
      delegate: Rectangle {
        required property var modelData
        width: list.width - 10
        height: 38
        radius: ThemeBridge.radiusSmall
        readonly property bool chosen: root.folderOverride === "" && root.choice === modelData.id
        color: chosen ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.25)
               : rowArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06) : "transparent"
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12 + modelData.depth * 20
          anchors.rightMargin: 10
          spacing: 8
          Icon { name: "folder"; size: 16; color: ThemeBridge.textDim }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Text {
              Layout.fillWidth: true
              text: modelData.name
              color: ThemeBridge.text
              font.pixelSize: 13
              elide: Text.ElideRight
            }
            Text {
              Layout.fillWidth: true
              visible: (modelData.folder || "") !== ""
              text: modelData.folder || ""
              color: ThemeBridge.textDim
              font.pixelSize: 10
              elide: Text.ElideMiddle
            }
          }
          Text { visible: modelData.current === true; text: "current location"; color: ThemeBridge.textDim; font.pixelSize: 11 }
        }
        MouseArea {
          id: rowArea
          anchors.fill: parent
          hoverEnabled: true
          enabled: !root.busy && root.activeToken === ""
          onClicked: { root.choice = modelData.id; root.folderOverride = ""; root.error = "" }
          onDoubleClicked: { root.choice = modelData.id; root.folderOverride = ""; if (root.canMove) root.move() }
        }
      }
    }
    RProgressBar {
      Layout.fillWidth: true
      visible: root.busy || root.activeToken !== ""
      from: 0; to: 1; value: root.progress
    }
    Text {
      Layout.fillWidth: true
      visible: root.progressText !== ""
      text: root.progressText
      color: ThemeBridge.textDim
      font.pixelSize: 12
      elide: Text.ElideRight
    }
    Text { visible: root.error !== ""; text: root.error; color: "#ff6b6b"; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true }
    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; enabled: !root.busy && root.activeToken === ""; onClicked: root.close() }
      RButton {
        text: (root.busy || root.activeToken !== "") ? (root.copyMode ? "Copying…" : "Moving…") : (root.copyMode ? "Copy here" : "Move here")
        enabled: root.canMove && !root.busy && root.activeToken === ""
        primary: true
        onClicked: root.move()
      }
    }
  }

  function move() {
    if (root.busy || root.activeToken !== "") return
    const token = (root.copyMode ? "copy-" : "move-") + Date.now() + "-" + Math.floor(Math.random() * 1000000)
    root.error = ""
    root.progressText = ""
    root.progress = 0
    root.busy = true
    root.activeToken = token
    const problem = LibraryModel.moveCopyAsync(root.ids,
      root.folderOverride !== "" ? "" : root.choice,
      root.folderOverride,
      root.copyMode,
      token)
    if (problem !== "") {
      root.busy = false
      root.activeToken = ""
      root.error = problem
    }
  }
}
