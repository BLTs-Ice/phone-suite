import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The field a message is written in, its send button, and what it will cost:
// characters used of a part, how many SMS it makes, and when a character
// outside the GSM alphabet shrinks every part to 70.
Rectangle {
    id: composer

    required property real unit
    property bool canSend: true
    readonly property alias field: messageField
    readonly property var cost: backend.count(messageField.text)

    signal sent(string text)

    implicitHeight: column.implicitHeight + 16 * unit
    color: theme.colors.lighter_background || Qt.alpha(theme.foreground, 0.04)

    // language is an argument so the cost line is written again when the
    // Omarchy language changes.
    function describe(cost, language) {
        const used = cost.used.toLocaleString(Qt.locale(), 'f', 0)
        const size = cost.size.toLocaleString(Qt.locale(), 'f', 0)
        let line = used + "/" + size + " · " + qsTr("%Ln SMS", "", cost.parts)
        if (cost.unicode)
            line += " · " + qsTr("special characters: %1 per SMS").arg(size)
        return line
    }

    function send() {
        if (messageField.text.trim() === "" || !composer.canSend)
            return
        composer.sent(messageField.text)
        messageField.clear()
    }

    Rectangle {
        anchors.top: parent.top
        width: parent.width
        height: 1
        color: Qt.alpha(theme.foreground, 0.12)
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 12 * composer.unit
        anchors.rightMargin: 8 * composer.unit
        spacing: 2 * composer.unit

        RowLayout {
            Layout.fillWidth: true
            spacing: 8 * composer.unit

            // The frame belongs to the scroll view: a TextArea inside one
            // gives up its own background, and with it the height its padding needs.
            ScrollView {
                id: scroller
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(messageField.contentHeight + messageField.topPadding
                                                 + messageField.bottomPadding, Math.max(48, Math.min(160 * composer.unit, composer.Window.height * 0.22)))
                background: Rectangle {
                    radius: Math.min(22 * composer.unit, theme.radius * 2)
                    color: theme.background
                    border.width: (messageField.activeFocus ? 2 : 1) * Math.max(1, Math.round(composer.unit))
                    border.color: messageField.activeFocus ? theme.accent : Qt.alpha(theme.foreground, 0.18)

                    Label {
                        x: messageField.leftPadding
                        y: messageField.topPadding
                        visible: messageField.text === "" && messageField.preeditText === ""
                        text: qsTr("Message")
                        font: messageField.font
                        color: Qt.alpha(theme.foreground, 0.84)
                    }
                }

                TextArea {
                    id: messageField
                    objectName: "composerField"
                    placeholderText: ""
                    wrapMode: TextArea.Wrap
                    font.pixelSize: Math.round(17 * composer.unit)
                    leftPadding: 14 * composer.unit
                    rightPadding: 14 * composer.unit
                    topPadding: 12 * composer.unit
                    bottomPadding: 12 * composer.unit
                    background: null
                    // Enter sends; Shift+Enter starts a new line.
                    Keys.onReturnPressed: (event) => {
                        if (event.modifiers & Qt.ShiftModifier) {
                            event.accepted = false
                        } else {
                            composer.send()
                            event.accepted = true
                        }
                    }
                    Keys.onEnterPressed: (event) => { composer.send(); event.accepted = true }
                }
            }

            GlyphButton {
                objectName: "sendButton"
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 4 * composer.unit
                unit: composer.unit
                filled: true
                glyph: "\u{F048A}" // md-send
                enabled: composer.canSend && messageField.text.trim() !== ""
                onClicked: composer.send()
            }
        }

        Label {
            objectName: "cost"
            visible: messageField.text !== ""
            Layout.fillWidth: true
            Layout.bottomMargin: 4 * composer.unit
            text: composer.describe(composer.cost, translator.language)
            elide: Text.ElideRight
            font.pixelSize: Math.round(12 * composer.unit)
            color: composer.cost.parts > 1 ? theme.accent : (Qt.alpha(theme.foreground, 0.84))
        }
    }
}
