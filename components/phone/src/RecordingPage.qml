pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Which calls are recorded without being asked, and whom that is about.
Item {
    id: page
    objectName: "recordingPage"

    required property real unit
    signal back()
    signal people()

    function choose(mode) {
        if (mode !== "off" && !recordings.noticed) {
            notice.mode = mode
            notice.open()
        } else {
            recordings.setAutomatic(mode)
        }
    }

    RecordingNotice {
        id: notice
        property string mode
        unit: page.unit
        onAccepted: {
            recordings.acceptNotice()
            recordings.setAutomatic(mode)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: qsTr("Call recording")
            showBack: true
            onBack: page.back()
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: body.implicitHeight + 24 * page.unit
            boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: body
                width: parent.width
                spacing: 0
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20 * page.unit
                    Layout.rightMargin: 20 * page.unit
                    Layout.bottomMargin: 4 * page.unit
                    text: qsTr("Record automatically")
                    wrapMode: Text.Wrap
                    color: theme.accent
                    font.bold: true
                    font.pixelSize: Math.round(14 * page.unit)
                }
                Repeater {
                    model: [
                        { mode: "off", title: qsTr("Off") },
                        { mode: "all", title: qsTr("All calls") },
                        { mode: "only", title: qsTr("Only people I choose") },
                        { mode: "except", title: qsTr("Everyone except people I choose") }
                    ]
                    delegate: SettingsRow {
                        required property var modelData
                        readonly property bool chosen: recordings.automatic === modelData.mode
                        objectName: "record-" + modelData.mode
                        Layout.fillWidth: true
                        implicitHeight: 56 * page.unit
                        unit: page.unit
                        glyph: chosen ? "\u{F043E}" : "\u{F043D}" // md-radiobox_marked, md-radiobox_blank
                        glyphColor: chosen ? theme.accent : Qt.alpha(theme.foreground, 0.5)
                        title: modelData.title
                        Accessible.role: Accessible.RadioButton
                        Accessible.checked: chosen
                        onClicked: page.choose(modelData.mode)
                    }
                }
                SettingsRow {
                    objectName: "recordingPeople"
                    Layout.fillWidth: true
                    visible: recordings.automatic === "only" || recordings.automatic === "except"
                    unit: page.unit
                    glyph: "\u{F0849}" // md-account_group
                    title: qsTr("People")
                    detail: {
                        const people = qsTr("%Ln people", "", recordings.chosenCount)
                        return recordings.unknownChosen ? people + " · " + qsTr("Numbers not in contacts") : people
                    }
                    chevron: true
                    onClicked: page.people()
                }
                Label {
                    objectName: "recordingUnsaved"
                    Layout.fillWidth: true
                    Layout.margins: 20 * page.unit
                    visible: recordings.unsaved
                    text: qsTr("The setting could not be saved.")
                    wrapMode: Text.Wrap
                    color: theme.colors.red || "#e06c75"
                    font.pixelSize: Math.round(14 * page.unit)
                }
                Label {
                    Layout.fillWidth: true
                    Layout.margins: 20 * page.unit
                    text: qsTr("You can also record any call with the Record button on the call screen. Recordings are in Recents.")
                    wrapMode: Text.Wrap
                    color: Qt.alpha(theme.foreground, 0.65)
                    font.pixelSize: Math.round(14 * page.unit)
                }
            }
        }
    }
}
