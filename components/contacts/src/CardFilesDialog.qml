import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The .vcf files on this device. A list of its own, because Omarchy A has no
// file chooser for apps to open.
Popup {
    id: dialog
    objectName: "cardFiles"
    required property real unit

    anchors.centerIn: Overlay.overlay
    width: Math.min(440 * unit, parent.width - 24 * unit)
    height: Math.min(parent.height - 32 * unit, (files.count ? 480 : 250) * unit)
    padding: 16 * unit
    modal: true
    focus: true
    onAboutToShow: files.model = backend.cardFiles()
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.28)
        radius: theme.radius
    }

    contentItem: ColumnLayout {
        spacing: 6 * dialog.unit
        Label {
            Layout.fillWidth: true
            text: qsTr("Import a .vcf file")
            font.bold: true
            font.pixelSize: Math.round(20 * dialog.unit)
            wrapMode: Text.Wrap
        }
        ListView {
            id: files
            objectName: "cardFileList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            delegate: ItemDelegate {
                id: row
                required property var modelData
                required property int index
                objectName: "cardFile" + index
                width: ListView.view.width
                height: 60 * dialog.unit
                padding: 0
                Accessible.name: modelData.name
                onClicked: {
                    dialog.close()
                    backend.importPath(modelData.path)
                }
                contentItem: Column {
                    topPadding: 8 * dialog.unit
                    spacing: 2 * dialog.unit
                    Repeater {
                        model: [row.modelData.name, row.modelData.folder]
                        Label {
                            required property int index
                            required property string modelData
                            width: row.width
                            text: modelData
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            font.pixelSize: Math.round((index === 0 ? 16 : 13) * dialog.unit)
                            opacity: index === 0 ? 1 : 0.7
                        }
                    }
                }
            }
            Label {
                objectName: "noCardFiles"
                anchors.centerIn: parent
                width: parent.width
                visible: files.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("No .vcf files found. Save one in Downloads or Documents, then come back.")
                color: Qt.alpha(theme.foreground, 0.72)
                font.pixelSize: Math.round(15 * dialog.unit)
            }
        }
        Button {
            objectName: "cancelCardFiles"
            Layout.fillWidth: true
            text: qsTr("Cancel")
            flat: true
            font.capitalization: Font.MixedCase
            onClicked: dialog.close()
        }
    }
}
