import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One line of a list: a glyph, what it is, how it is set, and actions.
AbstractButton {
    id: row

    required property real unit
    property string glyph
    property color glyphColor: theme.accent
    property string title
    property string detail
    property bool chevron: false
    default property alias actions: tail.data

    implicitHeight: Math.max(64 * unit, texts.implicitHeight + 20 * unit)
    focusPolicy: Qt.NoFocus
    opacity: enabled ? 1 : 0.5
    Accessible.name: title
    Accessible.description: detail

    background: Rectangle {
        color: row.down ? Qt.alpha(theme.foreground, 0.12)
             : row.hovered ? Qt.alpha(theme.foreground, 0.05) : "transparent"
    }
    contentItem: RowLayout {
        spacing: 16 * row.unit
        GlyphLabel {
            Layout.leftMargin: 20 * row.unit
            Layout.preferredWidth: 28 * row.unit
            horizontalAlignment: Text.AlignHCenter
            text: row.glyph
            color: row.glyphColor
            font.pixelSize: Math.round(24 * row.unit)
        }
        ColumnLayout {
            id: texts
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 2 * row.unit
            Label {
                Layout.fillWidth: true
                text: row.title
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Math.round(17 * row.unit)
            }
            Label {
                objectName: "detail"
                Layout.fillWidth: true
                visible: text !== ""
                text: row.detail
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Qt.alpha(theme.foreground, 0.65)
                font.pixelSize: Math.round(14 * row.unit)
            }
        }
        RowLayout {
            id: tail
            Layout.fillWidth: false
            Layout.fillHeight: false
            spacing: 0
        }
        GlyphLabel {
            visible: row.chevron
            Layout.rightMargin: 16 * row.unit
            text: Qt.application.layoutDirection === Qt.RightToLeft ? "\u{F0141}" : "\u{F0142}" // md-chevron_left / _right
            color: Qt.alpha(theme.foreground, 0.5)
            font.pixelSize: Math.round(22 * row.unit)
        }
    }
}
