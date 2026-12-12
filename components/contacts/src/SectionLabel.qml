import QtQuick
import QtQuick.Controls

// A group's heading in the editor.
Label {
    required property real unit
    topPadding: 12 * unit
    leftPadding: 4 * unit
    font.pixelSize: Math.round(14 * unit)
    font.bold: true
    color: theme.accent
}
