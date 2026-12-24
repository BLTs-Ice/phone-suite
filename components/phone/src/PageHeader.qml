import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The top of a page: its title, and the way back on a page inside another.
RowLayout {
    id: header

    required property real unit
    required property string title
    property bool showBack: false
    default property alias actions: tail.data

    signal back()

    Layout.fillWidth: true
    Layout.fillHeight: false
    Layout.preferredHeight: 72 * unit
    Layout.leftMargin: (showBack ? 4 : 20) * unit
    Layout.rightMargin: 8 * unit
    spacing: 4 * unit

    GlyphButton {
        objectName: "settingsBack"
        Accessible.name: qsTr("Back")
        visible: header.showBack
        unit: header.unit
        glyph: Qt.application.layoutDirection === Qt.RightToLeft ? "\u{F0054}" : "\u{F004D}" // md-arrow_right / md-arrow_left
        onClicked: header.back()
    }
    Label {
        Layout.fillWidth: true
        text: header.title
        elide: Text.ElideRight
        font.pixelSize: Math.round((header.showBack ? 22 : 26) * header.unit)
        font.bold: true
    }
    RowLayout {
        id: tail
        Layout.fillWidth: false
        Layout.fillHeight: false
        spacing: 0
    }
}
