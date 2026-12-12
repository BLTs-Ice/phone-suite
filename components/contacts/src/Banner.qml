import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A message across the top of the window, with a button to dismiss it.
Rectangle {
    id: banner

    required property real unit
    property string text
    property color fill

    signal dismissed()

    visible: text !== ""
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.margins: 8 * unit
    implicitHeight: row.implicitHeight + 16 * unit
    radius: Math.min(4, theme.radius)
    color: fill
    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 8 * banner.unit
        Label {
            Layout.fillWidth: true
            text: banner.text
            wrapMode: Text.Wrap
            color: theme.background
            font.pixelSize: Math.round(14 * banner.unit)
        }
        GlyphButton {
            unit: banner.unit * 0.8
            glyph: "\u{F0156}" // md-close
            glyphColor: theme.background
            onClicked: banner.dismissed()
        }
    }
}
