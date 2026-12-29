import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One conversation in the list: who, the newest message, when, and how many
// are unread.
ItemDelegate {
    id: row

    required property int index
    required property string peer
    required property string name
    required property string body
    required property double time
    required property string direction
    required property string status
    required property int unread
    required property real unit
    required property bool current
    property string when: ""

    signal opened()

    width: ListView.view ? ListView.view.width : implicitWidth
    implicitHeight: 76 * unit
    padding: 0
    focusPolicy: Qt.NoFocus
    onClicked: row.opened()

    background: Rectangle {
        color: row.current ? theme.colors.selection
             : row.down ? Qt.alpha(theme.foreground, 0.08) : "transparent"
        radius: Math.min(4, theme.radius)
        Rectangle {
            visible: row.current
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 3 * row.unit
            height: parent.height * 0.64
            color: theme.accent
        }
    }

    contentItem: RowLayout {
        spacing: 12 * row.unit

        Avatar {
            Layout.leftMargin: 12 * row.unit
            unit: row.unit
            name: row.name
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.rightMargin: 12 * row.unit
            spacing: 2 * row.unit

            RowLayout {
                Layout.fillWidth: true
                spacing: 8 * row.unit
                Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: row.name
                    elide: Text.ElideRight
                    font.pixelSize: Math.round(17 * row.unit)
                    font.bold: row.unread > 0
                }
                Label {
                    text: row.when
                    font.pixelSize: Math.round(13 * row.unit)
                    color: row.unread > 0 ? theme.accent : (Qt.alpha(theme.foreground, 0.84))
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8 * row.unit
                Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: (row.direction === "out" ? qsTr("You: ") : "") + row.body.replace(/\s+/g, " ")
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    font.pixelSize: Math.round(15 * row.unit)
                    color: row.unread > 0 ? theme.foreground : (Qt.alpha(theme.foreground, 0.84))
                }
                GlyphLabel {
                    visible: row.direction === "out" && row.status === "failed"
                    text: "\u{F05D6}" // md-alert_circle_outline
                    color: theme.colors.red || "#e06c75"
                    font.pixelSize: Math.round(16 * row.unit)
                }
                Rectangle {
                    visible: row.unread > 0
                    implicitWidth: Math.max(implicitHeight, unreadCount.implicitWidth + 12 * row.unit)
                    implicitHeight: 22 * row.unit
                    radius: height / 2
                    color: theme.accent
                    Label {
                        id: unreadCount
                        anchors.centerIn: parent
                        text: row.unread.toLocaleString(Qt.locale(), 'f', 0)
                        color: theme.accentForeground
                        font.pixelSize: Math.round(12 * row.unit)
                        font.bold: true
                    }
                }
            }
        }
    }
}
