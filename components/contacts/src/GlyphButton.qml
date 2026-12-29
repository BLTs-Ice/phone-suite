import QtQuick
import QtQuick.Controls

// A round button holding one glyph: the header's actions and the send button.
// It stays a full touch target (48 units) whatever the glyph's size.
AbstractButton {
    id: button

    required property real unit
    property string glyph
    property bool filled: false
    property color glyphColor: filled ? theme.accentForeground : theme.foreground

    implicitWidth: Math.max(48, 48 * unit)
    implicitHeight: implicitWidth
    focusPolicy: Qt.NoFocus
    opacity: enabled ? 1 : 0.4

    background: Rectangle {
        radius: width / 2
        color: button.filled ? theme.accent
             : button.down ? Qt.alpha(theme.foreground, 0.16)
             : button.hovered ? Qt.alpha(theme.foreground, 0.08) : "transparent"
    }
    // Centred by the glyph's ink, not its advance and line height: a Nerd
    // Font's icons overhang their cell, by an amount that differs between
    // the font's builds, so a text-centred glyph sits off centre in a circle.
    contentItem: Item {
        GlyphLabel {
            id: label
            text: button.glyph
            color: button.glyphColor
            font.pixelSize: Math.round(24 * button.unit)
            horizontalAlignment: Text.AlignLeft
            verticalAlignment: Text.AlignTop
            x: (parent.width - ink.tightBoundingRect.width) / 2 - ink.tightBoundingRect.x
            y: (parent.height - ink.tightBoundingRect.height) / 2 - (baselineOffset + ink.tightBoundingRect.y)
        }
        TextMetrics {
            id: ink
            font: label.font
            text: label.text
        }
    }
}
