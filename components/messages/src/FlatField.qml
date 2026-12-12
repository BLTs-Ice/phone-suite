import QtQuick
import QtQuick.Controls

// A one-line field drawn flat, its placeholder kept inside it: Material's
// outlined field floats the placeholder up into the border once it has focus.
TextField {
    id: field

    required property real unit
    property string hint: ""

    leftPadding: 16 * unit
    rightPadding: 16 * unit
    topPadding: 12 * unit
    bottomPadding: 12 * unit
    font.pixelSize: Math.round(17 * unit)
    placeholderText: ""

    background: Rectangle {
        implicitHeight: 52 * field.unit
        radius: Math.min(26 * field.unit, theme.radius * 2)
        color: Qt.alpha(theme.foreground, 0.06)
        border.width: (field.activeFocus ? 2 : 1) * Math.max(1, Math.round(field.unit))
        border.color: field.activeFocus ? theme.accent : Qt.alpha(theme.foreground, 0.14)

        Label {
            anchors.fill: parent
            anchors.leftMargin: field.leftPadding
            anchors.rightMargin: field.rightPadding
            verticalAlignment: Text.AlignVCenter
            visible: field.text === "" && field.preeditText === ""
            text: field.hint
            elide: Text.ElideRight
            font: field.font
            color: theme.colors.muted || Qt.alpha(theme.foreground, 0.5)
        }
    }
}
