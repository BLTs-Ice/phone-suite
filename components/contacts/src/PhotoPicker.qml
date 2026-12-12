pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt.labs.folderlistmodel

// Created only after a tap on Add/Change photo. Browse local folders in a
// phone-sized grid and release the thumbnails on returning to the editor.
ColumnLayout {
    id: picker
    objectName: "photoPicker"
    required property real unit
    readonly property var places: backend.photoFolders()
    property int place: 0
    property var path: []
    property string error: ""
    spacing: 0
    signal selected(string value)
    signal cancelled()

    function goUp() {
        if (path.length === 0) {
            cancelled()
            return
        }
        error = ""
        path = path.slice(0, -1)
    }
    function openFile(url) {
        const photo = backend.photoFromFile(url)
        if (photo) selected(photo)
        else error = qsTr("Could not read this photo")
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 68 * picker.unit
        Layout.leftMargin: 4 * picker.unit
        Layout.rightMargin: 12 * picker.unit
        GlyphButton {
            objectName: "photoBack"
            unit: picker.unit
            glyph: win.rightToLeft ? "\u{F0054}" : "\u{F004D}"
            Accessible.name: qsTr("Back")
            onClicked: picker.goUp()
        }
        Label {
            Layout.fillWidth: true
            text: picker.path.length ? picker.path[picker.path.length - 1].label : qsTr("Choose photo")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.bold: true
            font.pixelSize: Math.round(19 * picker.unit)
        }
        GlyphButton {
            visible: picker.path.length > 0
            glyph: "\u{F0156}"
            unit: picker.unit
            Accessible.name: qsTr("Cancel")
            onClicked: picker.cancelled()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 10 * picker.unit
        Layout.rightMargin: 10 * picker.unit
        Layout.bottomMargin: 10 * picker.unit
        spacing: 5 * picker.unit
        Repeater {
            model: picker.places
            delegate: AbstractButton {
                id: location
                required property var modelData
                required property int index
                objectName: "photoPlace" + index
                Layout.fillWidth: true
                Layout.preferredHeight: 44 * picker.unit
                horizontalPadding: 6 * picker.unit
                Accessible.name: modelData.label
                readonly property bool current: index === picker.place
                onClicked: {
                    picker.path = []
                    picker.place = index
                    picker.error = ""
                }
                background: Rectangle {
                    color: location.current ? Qt.alpha(theme.accent, 0.18)
                         : location.down ? Qt.alpha(theme.foreground, 0.12) : "transparent"
                    border.color: location.current ? theme.accent : Qt.alpha(theme.foreground, 0.18)
                    border.width: Math.max(1, Math.round(picker.unit))
                    radius: theme.radius
                }
                contentItem: Label {
                    text: location.modelData.label
                    color: location.current ? theme.accent : theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Math.round(14 * picker.unit)
                    minimumPixelSize: Math.round(11 * picker.unit)
                    fontSizeMode: Text.HorizontalFit
                    elide: Text.ElideRight
                }
            }
        }
    }
    Label {
        Layout.fillWidth: true
        Layout.margins: 12 * picker.unit
        visible: text !== ""
        color: theme.colors.red || "#e06c75"
        text: picker.error
        wrapMode: Text.Wrap
    }
    GridView {
        id: grid
        objectName: "photos"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: 8 * picker.unit
        Layout.rightMargin: 8 * picker.unit
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.floor(width / Math.max(3, Math.floor(width / (120 * picker.unit))))
        cellHeight: cellWidth
        model: FolderListModel {
            id: files
            folder: picker.path.length ? picker.path[picker.path.length - 1].url : picker.places[picker.place].url
            nameFilters: ["*.jpg", "*.jpeg", "*.png", "*.webp"]
            caseSensitive: false
            showDirsFirst: true
            showOnlyReadable: true
            showHidden: false
            showDotAndDotDot: false
            sortField: FolderListModel.Time
            onFolderChanged: grid.positionViewAtBeginning()
        }
        delegate: AbstractButton {
            id: tile
            required property string fileName
            required property url fileUrl
            required property bool fileIsDir
            required property int index
            objectName: "photoTile" + index
            width: grid.cellWidth
            height: grid.cellHeight
            padding: 3 * picker.unit
            Accessible.name: fileName
            opacity: down ? 0.65 : 1
            onClicked: {
                if (fileIsDir) {
                    picker.error = ""
                    picker.path = picker.path.concat([{label: fileName, url: fileUrl}])
                } else {
                    picker.openFile(fileUrl)
                }
            }
            background: Item {}
            contentItem: Rectangle {
                color: Qt.alpha(theme.foreground, 0.06)
                Image {
                    id: thumb
                    anchors.fill: parent
                    source: tile.fileIsDir ? "" : tile.fileUrl
                    fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(300, 300)
                    asynchronous: true
                    autoTransform: true
                    cache: false
                    clip: true
                }
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 8 * picker.unit
                    spacing: 6 * picker.unit
                    visible: tile.fileIsDir || thumb.status === Image.Error
                    GlyphLabel {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: tile.fileIsDir ? "\u{F024B}" : "\u{F02E9}"
                        color: theme.accent
                        font.pixelSize: Math.round(30 * picker.unit)
                    }
                    Label {
                        width: parent.width
                        text: tile.fileName
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: Math.round(13 * picker.unit)
                    }
                }
            }
        }
        Label {
            anchors.centerIn: parent
            visible: !grid.count && files.status !== FolderListModel.Loading
            width: parent.width - 32 * picker.unit
            text: qsTr("No photos in this folder")
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Qt.alpha(theme.foreground, 0.72)
        }
    }
}
