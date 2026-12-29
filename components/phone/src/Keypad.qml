import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The twelve keys, with the letters under the digits as phones print them.
// Holding 0 gives '+', which leads an international number.
GridLayout {
    id: keypad

    required property real unit
    property bool plus: true
    property bool compact: false

    signal key(string key)

    // A nested layout fills its parent layout by default; the keys keep their size.
    Layout.fillWidth: false
    Layout.fillHeight: false
    columns: 3
    columnSpacing: 28 * unit
    rowSpacing: 14 * unit

    Repeater {
        model: [
            { key: "1", letters: "" }, { key: "2", letters: "ABC" }, { key: "3", letters: "DEF" },
            { key: "4", letters: "GHI" }, { key: "5", letters: "JKL" }, { key: "6", letters: "MNO" },
            { key: "7", letters: "PQRS" }, { key: "8", letters: "TUV" }, { key: "9", letters: "WXYZ" },
            { key: "*", letters: "" }, { key: "0", letters: "+" }, { key: "#", letters: "" }
        ]
        delegate: AbstractButton {
            id: button
            required property var modelData

            objectName: "key" + modelData.key
            implicitWidth: 80 * keypad.unit
            implicitHeight: 80 * keypad.unit
            focusPolicy: Qt.NoFocus
            onClicked: keypad.key(modelData.key)
            onPressAndHold: if (modelData.key === "0" && keypad.plus) keypad.key("+")

            // Leave the touch target intact when the visible circles shrink.
            background: Item {
                Rectangle {
                    objectName: "keyFace" + button.modelData.key
                    x: (parent.width - width) / 2
                    y: (parent.height - height) / 2
                    readonly property real diameter: Math.min(parent.width, parent.height)
                    width: keypad.compact ? Math.min(diameter, Math.max(40, Math.round(0.85 * diameter))) : diameter
                    height: width
                    radius: width / 2
                    color: button.down ? Qt.alpha(theme.foreground, 0.22) : Qt.alpha(theme.foreground, 0.08)
                }
            }
            // A digit sits over its letters, at the same height in every key,
            // "1" with no letters too. "*" and "#" have none: they are drawn as
            // the icon font's marks, centred in the circle by their ink, as a
            // phone draws them. As text they sit wherever the system font puts
            // them, and DejaVu Sans' "*" measures lower than it draws.
            readonly property bool symbol: modelData.key === "*" || modelData.key === "#"
            contentItem: Item {
                Column {
                    visible: !button.symbol
                    width: parent.width
                    spacing: 0
                    topPadding: (button.height - digit.implicitHeight - letters.implicitHeight) / 2
                    Label {
                        id: digit
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: button.modelData.key
                        font.pixelSize: Math.round(32 * keypad.unit)
                    }
                    Label {
                        id: letters
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: button.modelData.key === "0" && !keypad.plus ? "" : button.modelData.letters
                        font.pixelSize: Math.max(keypad.compact ? 8 : 0, Math.round(11 * keypad.unit))
                        font.letterSpacing: 1.5 * keypad.unit
                        color: Qt.alpha(theme.foreground, 0.65)
                    }
                }
                GlyphLabel {
                    id: mark
                    visible: button.symbol
                    // md-asterisk, md-pound
                    text: button.modelData.key === "*" ? "\u{F06C4}" : "\u{F0423}"
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignTop
                    font.pixelSize: Math.round(30 * keypad.unit)
                    x: (parent.width - ink.tightBoundingRect.width) / 2 - ink.tightBoundingRect.x
                    y: (parent.height - ink.tightBoundingRect.height) / 2 - (baselineOffset + ink.tightBoundingRect.y)
                }
                TextMetrics {
                    id: ink
                    font: mark.font
                    text: mark.text
                }
            }
        }
    }
}
