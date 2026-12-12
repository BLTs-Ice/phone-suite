import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One line of a contact's details: what it is (Mobile, Work, Birthday), its
// value, and the actions it offers.
RowLayout {
    id: info

    required property real unit
    property string label
    property string value
    default property alias actions: tail.data

    spacing: 8 * unit

    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: false
        spacing: 0
        Label {
            text: info.label
            font.pixelSize: Math.round(13 * info.unit)
            color: Qt.alpha(theme.foreground, 0.72)
        }
        Label {
            Layout.fillWidth: true
            text: info.value
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.pixelSize: Math.round(17 * info.unit)
        }
    }
    RowLayout {
        id: tail
        Layout.fillWidth: false
        Layout.fillHeight: false
        spacing: 0
    }
}
