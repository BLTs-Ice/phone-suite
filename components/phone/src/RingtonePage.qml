pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The ringtones: the user's own files first, then the built-in ones. A tap
// chooses a tone and plays it once.
Item {
    id: page
    objectName: "ringtonePage"

    required property real unit
    signal back()
    signal add()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: qsTr("Ringtone")
            showBack: true
            onBack: page.back()
        }
        SettingsRow {
            objectName: "addRingtone"
            Layout.fillWidth: true
            unit: page.unit
            glyph: "\u{F0415}" // md-plus
            title: qsTr("Add your own sound")
            detail: qsTr("MP3, OGG, OPUS, FLAC or WAV")
            chevron: true
            onClicked: page.add()
        }
        Label {
            objectName: "ringtoneError"
            Layout.fillWidth: true
            Layout.leftMargin: 20 * page.unit
            Layout.rightMargin: 20 * page.unit
            Layout.bottomMargin: 8 * page.unit
            visible: ringtones.error !== ""
            text: ringtones.error
            wrapMode: Text.Wrap
            color: theme.colors.red || "#e06c75"
            font.pixelSize: Math.round(14 * page.unit)
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Qt.alpha(theme.foreground, 0.12)
        }
        ListView {
            id: list
            objectName: "ringtoneList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // As text it changes only with the files. So the rows, and the
            // place in the list, stay when only the choice changes.
            readonly property string rows: JSON.stringify(ringtones.tones)
            function fill() {
                model = JSON.parse(rows)
                Qt.callLater(showCurrent)
            }
            function showCurrent() {
                forceLayout()
                positionViewAtIndex(model.findIndex((tone) => tone.id === ringtones.current), ListView.Contain)
            }
            onRowsChanged: fill()
            Component.onCompleted: fill()
            delegate: SettingsRow {
                id: tone
                required property var modelData
                readonly property bool chosen: ringtones.current === modelData.id
                readonly property bool playing: ringtones.playing === modelData.id
                objectName: "tone-" + modelData.id
                width: ListView.view.width
                unit: page.unit
                glyph: playing ? "\u{F057E}" : modelData.own ? "\u{F0223}" : "\u{F0387}" // md-volume_high, md-file_music, md-music_note
                glyphColor: chosen || playing ? theme.accent : Qt.alpha(theme.foreground, 0.5)
                title: modelData.name
                Accessible.role: Accessible.RadioButton
                Accessible.checked: chosen
                onClicked: ringtones.choose(modelData.id)

                GlyphButton {
                    objectName: "removeRingtone"
                    visible: tone.modelData.own
                    Accessible.name: qsTr("Delete %1").arg(tone.modelData.name)
                    unit: page.unit
                    glyph: "\u{F01B4}" // md-delete
                    glyphColor: Qt.alpha(theme.foreground, 0.65)
                    onClicked: ringtones.remove(tone.modelData.id)
                }
                GlyphLabel {
                    Layout.preferredWidth: 48 * page.unit
                    Layout.rightMargin: 8 * page.unit
                    horizontalAlignment: Text.AlignHCenter
                    opacity: tone.chosen ? 1 : 0
                    text: "\u{F012C}" // md-check
                    color: theme.accent
                    font.pixelSize: Math.round(24 * page.unit)
                }
            }
        }
    }
}
