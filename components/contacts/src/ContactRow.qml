import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One contact in the list: the mark, the name, and a company or number.
ItemDelegate {
    id: row

    required property int index
    required property string key
    required property string name
    required property string detail
    required property string photo
    required property real unit
    property bool current: false

    signal opened()

    width: ListView.view ? ListView.view.width : implicitWidth
    implicitHeight: 64 * unit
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
            unit: row.unit * 0.85
            name: row.name
            photo: row.photo
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.rightMargin: 12 * row.unit
            spacing: 0
            Label {
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Math.round(17 * row.unit)
            }
            Label {
                Layout.fillWidth: true
                visible: row.detail !== ""
                text: row.detail
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Math.round(14 * row.unit)
                color: Qt.alpha(theme.foreground, 0.84)
            }
        }
    }
}
