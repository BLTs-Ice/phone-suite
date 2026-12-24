pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The sound files on this phone. A list of its own, because Omarchy A has no
// file chooser for apps to open.
Item {
    id: page
    objectName: "soundPage"

    required property real unit
    signal back()
    signal chosen(string path)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: qsTr("Choose a sound")
            showBack: true
            onBack: page.back()
        }
        ListView {
            id: list
            objectName: "soundList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ringtones.sounds
            delegate: SettingsRow {
                required property var modelData
                required property int index
                objectName: "sound-" + index
                width: ListView.view.width
                unit: page.unit
                glyph: "\u{F0223}" // md-file_music
                title: modelData.name
                detail: modelData.folder === "." ? "" : modelData.folder
                onClicked: page.chosen(modelData.path)
            }
            Label {
                objectName: "noSounds"
                anchors.centerIn: parent
                width: parent.width - 40 * page.unit
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("No sound files found. Save an MP3 in Downloads or Music, then come back.")
                color: Qt.alpha(theme.foreground, 0.65)
                font.pixelSize: Math.round(16 * page.unit)
            }
        }
    }
}
