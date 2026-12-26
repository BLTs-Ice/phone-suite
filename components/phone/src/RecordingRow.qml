import QtQuick
import QtQuick.Controls
import "clock.js" as Clock

// One recording in a list: whose call, which way it went, how long, when.
SettingsRow {
    id: row

    required property double recordingId
    required property string name
    required property string direction
    required property double seconds
    required property double started
    property string when: ""

    width: ListView.view ? ListView.view.width : implicitWidth
    implicitHeight: 72 * unit
    glyph: direction === "incoming" ? "\u{F03F7}" : "\u{F03FB}" // md-phone_incoming, md-phone_outgoing
    glyphColor: Qt.alpha(theme.foreground, 0.65)
    title: name
    detail: (direction === "incoming" ? qsTr("Incoming") : qsTr("Outgoing")) + " · " + Clock.text(seconds)

    Label {
        rightPadding: 20 * row.unit
        leftPadding: rightPadding
        text: row.when
        color: Qt.alpha(theme.foreground, 0.65)
        font.pixelSize: Math.round(14 * row.unit)
    }
}
