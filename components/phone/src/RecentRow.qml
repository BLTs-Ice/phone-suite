import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One call in the log: which way it went (missed in red), who, how long, when.
// Tapping it calls the number back; a number not in the contacts has a button
// to add it.
ItemDelegate {
    id: row

    required property double callId
    required property string peer
    required property string name
    required property string direction
    required property double started
    required property bool missed
    required property int seconds
    required property real unit
    required property bool known
    required property int recorded

    signal addContact()
    signal openRecordings()
    property string when: ""
    property string duration: ""

    width: ListView.view ? ListView.view.width : implicitWidth
    implicitHeight: 72 * unit
    padding: 0
    focusPolicy: Qt.NoFocus

    readonly property color red: theme.colors.red || "#e06c75"

    background: Rectangle {
        color: row.down ? Qt.alpha(theme.foreground, 0.08) : "transparent"
        radius: Math.min(4, theme.radius)
    }

    contentItem: RowLayout {
        spacing: 16 * row.unit

        GlyphLabel {
            Layout.leftMargin: 20 * row.unit
            Layout.preferredWidth: 28 * row.unit
            // md-phone_missed, md-phone_incoming, md-phone_outgoing
            text: row.missed ? "\u{F03FA}" : row.direction === "incoming" ? "\u{F03F7}" : "\u{F03FB}"
            color: row.missed ? row.red : Qt.alpha(theme.foreground, 0.65)
            font.pixelSize: Math.round(24 * row.unit)
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2 * row.unit
            Label {
                Layout.fillWidth: true
                text: row.name
                elide: Text.ElideRight
                color: row.missed ? row.red : theme.foreground
                font.pixelSize: Math.round(17 * row.unit)
            }
            Label {
                Layout.fillWidth: true
                text: row.missed ? qsTr("Missed") : (row.direction === "incoming" ? qsTr("Incoming") : qsTr("Outgoing"))
                      + (row.duration !== "" ? " · " + row.duration : "")
                elide: Text.ElideRight
                color: Qt.alpha(theme.foreground, 0.65)
                font.pixelSize: Math.round(14 * row.unit)
            }
        }
        Label {
            Layout.rightMargin: addButton.visible || recordingButton.visible ? 0 : 20 * row.unit
            text: row.when
            color: Qt.alpha(theme.foreground, 0.65)
            font.pixelSize: Math.round(14 * row.unit)
        }
        GlyphButton {
            id: recordingButton
            objectName: "openRecordings"
            visible: row.recorded > 0
            Layout.leftMargin: -8 * row.unit
            Layout.rightMargin: addButton.visible ? -16 * row.unit : 8 * row.unit
            Accessible.name: qsTr("Recordings")
            unit: row.unit
            glyph: "\u{F040D}" // md-play_circle_outline
            glyphColor: theme.accent
            onClicked: row.openRecordings()
        }
        GlyphButton {
            id: addButton
            objectName: "addContact"
            visible: !row.known && row.peer !== ""
            Layout.rightMargin: 8 * row.unit
            unit: row.unit
            glyph: "\u{F0014}" // md-account_plus
            onClicked: row.addContact()
        }
    }
}
