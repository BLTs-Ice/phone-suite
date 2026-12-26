import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A question before something is done: what it means, Cancel and the action.
Popup {
    id: popup

    required property real unit
    required property string title
    required property string text
    required property string action
    property bool dangerous: false
    signal accepted()

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    // Material's own is white in a dark theme.
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    width: Overlay.overlay ? Math.min(Overlay.overlay.width - 32 * unit, 380 * unit) : 0
    padding: 20 * unit
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.2)
        radius: theme.radius
    }

    component Choice: AbstractButton {
        id: choice
        property color tint: theme.foreground
        implicitWidth: label.implicitWidth + 32 * popup.unit
        implicitHeight: 48 * popup.unit
        focusPolicy: Qt.NoFocus
        background: Rectangle {
            radius: Math.min(height / 2, theme.radius * 2)
            color: Qt.alpha(choice.tint, choice.down ? 0.24 : 0.12)
        }
        contentItem: Label {
            id: label
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: choice.text
            color: choice.tint
            font.pixelSize: Math.round(16 * popup.unit)
            font.bold: true
        }
    }

    contentItem: ColumnLayout {
        spacing: 12 * popup.unit
        Label {
            Layout.fillWidth: true
            text: popup.title
            wrapMode: Text.Wrap
            font.pixelSize: Math.round(20 * popup.unit)
            font.bold: true
        }
        Label {
            Layout.fillWidth: true
            text: popup.text
            wrapMode: Text.Wrap
            color: Qt.alpha(theme.foreground, 0.8)
            font.pixelSize: Math.round(15 * popup.unit)
        }
        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 8 * popup.unit
            spacing: 12 * popup.unit
            layoutDirection: Qt.application.layoutDirection === Qt.RightToLeft ? Qt.LeftToRight : Qt.RightToLeft
            Choice {
                objectName: "askAccept"
                text: popup.action
                tint: popup.dangerous ? theme.colors.red || "#e06c75" : theme.accent
                onClicked: {
                    popup.close()
                    popup.accepted()
                }
            }
            Choice {
                objectName: "askCancel"
                text: qsTr("Cancel")
                onClicked: popup.close()
            }
        }
    }
}
