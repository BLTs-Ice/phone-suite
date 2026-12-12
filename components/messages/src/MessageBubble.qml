import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One message: the day above it when it is the day's first, the bubble on its
// side, and under the last of a run its time and, for a sent one, how far it got.
Item {
    id: message

    required property int index
    required property double messageId
    required property string direction
    required property string body
    required property double time
    required property string status
    required property bool firstOfDay
    required property bool lastOfRun
    required property real unit
    property string day: ""
    property string clock: ""

    signal retry()

    readonly property bool outgoing: direction === "out"
    readonly property bool failed: outgoing && status === "failed"

    width: ListView.view ? ListView.view.width : implicitWidth
    implicitHeight: column.implicitHeight + (lastOfRun ? 10 : 3) * unit

    ColumnLayout {
        id: column
        width: parent.width
        spacing: 4 * message.unit

        Label {
            visible: message.firstOfDay
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 12 * message.unit
            Layout.bottomMargin: 6 * message.unit
            text: message.day
            font.pixelSize: Math.round(13 * message.unit)
            color: theme.colors.muted || Qt.alpha(theme.foreground, 0.6)
        }

        Rectangle {
            id: bubble
            objectName: "bubble"
            Layout.alignment: message.outgoing ? Qt.AlignRight : Qt.AlignLeft
            Layout.leftMargin: 12 * message.unit
            Layout.rightMargin: 12 * message.unit
            implicitWidth: Math.min(text.implicitWidth, message.width * 0.78) + 28 * message.unit
            implicitHeight: text.implicitHeight + 20 * message.unit
            radius: theme.radius
            color: message.outgoing ? (message.failed ? Qt.alpha(theme.accent, 0.45) : theme.accent)
                                    : theme.colors.selection
            TextEdit {
                id: text
                x: 14 * message.unit
                y: 10 * message.unit
                width: Math.min(implicitWidth, message.width * 0.78)
                text: message.body
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                color: message.outgoing ? theme.accentForeground : theme.foreground
                selectionColor: theme.colors.selection
                font.pixelSize: Math.round(17 * message.unit)
            }
        }

        RowLayout {
            visible: message.lastOfRun
            Layout.alignment: message.outgoing ? Qt.AlignRight : Qt.AlignLeft
            Layout.leftMargin: 16 * message.unit
            Layout.rightMargin: 16 * message.unit
            spacing: 4 * message.unit

            Label {
                text: message.failed ? qsTr("Not sent") : message.clock
                font.pixelSize: Math.round(12 * message.unit)
                color: message.failed ? (theme.colors.red || "#e06c75")
                                      : (theme.colors.muted || Qt.alpha(theme.foreground, 0.6))
            }
            GlyphLabel {
                visible: message.outgoing
                // md-clock_outline, md-check, md-check_all, md-alert_circle_outline
                text: message.status === "sending" ? "\u{F0150}" : message.status === "sent" ? "\u{F012C}"
                    : message.status === "delivered" ? "\u{F012D}" : "\u{F05D6}"
                color: message.failed ? (theme.colors.red || "#e06c75")
                     : message.status === "delivered" ? theme.accent
                     : (theme.colors.muted || Qt.alpha(theme.foreground, 0.6))
                font.pixelSize: Math.round(15 * message.unit)
            }
            Button {
                objectName: "retry"
                visible: message.failed
                flat: true
                text: qsTr("Retry")
                focusPolicy: Qt.NoFocus
                font.pixelSize: Math.round(13 * message.unit)
                Material.roundedScale: theme.radius
                implicitHeight: 40 * message.unit
                onClicked: message.retry()
            }
        }
    }
}
