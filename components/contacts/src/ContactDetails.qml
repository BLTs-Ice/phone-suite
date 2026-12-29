import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One contact: the mark and name, Call and Message for the first number, and
// every number, address and date with its own actions.
Item {
    id: details

    required property real unit
    required property var contact
    required property var phoneKinds
    required property var emailKinds
    property bool showBack: true
    readonly property bool compact: height < 460

    readonly property var phones: contact.phones || []
    readonly property var emails: contact.emails || []
    readonly property string firstNumber: phones.length > 0 ? phones[0].value : ""

    signal back()
    signal edit()
    // How many calls with this person are recorded. Phone plays them.
    property int recordingCount: 0
    signal showRecordings()
    onVisibleChanged: if (visible) scroller.contentY = 0

    function kindLabel(kinds, type) {
        for (const kind of kinds)
            if (kind.type === type)
                return kind.label
        return kinds[kinds.length - 1].label
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: (details.compact ? 52 : 72) * details.unit
            Layout.leftMargin: 4 * details.unit
            Layout.rightMargin: 8 * details.unit
            GlyphButton {
                objectName: "backButton"
                Accessible.name: qsTr("Back")
                visible: details.showBack
                unit: details.unit
                glyph: Qt.application.layoutDirection === Qt.RightToLeft ? "\u{F0054}" : "\u{F004D}" // md-arrow_right / md-arrow_left
                onClicked: details.back()
            }
            Item { Layout.fillWidth: true }
            GlyphButton {
                objectName: "editButton"
                Accessible.name: qsTr("Edit contact")
                unit: details.unit
                glyph: "\u{F03EB}" // md-pencil
                onClicked: details.edit()
            }
        }

        Flickable {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: body.implicitHeight + 32 * details.unit
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: body
                width: parent.width
                spacing: 0

                Avatar {
                    objectName: "detailsAvatar"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 8 * details.unit
                    unit: details.unit * (details.compact ? 1.25 : 2)
                    name: details.contact.name || ""
                    photo: details.contact.photo || ""
                }
                Label {
                    objectName: "contactName"
                    Layout.fillWidth: true
                    Layout.topMargin: (details.compact ? 6 : 16) * details.unit
                    Layout.leftMargin: 24 * details.unit
                    Layout.rightMargin: 24 * details.unit
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: details.contact.name || ""
                    textFormat: Text.PlainText
                    font.pixelSize: Math.round(26 * details.unit)
                    font.bold: true
                }
                Label {
                    Layout.fillWidth: true
                    visible: text !== ""
                    Layout.leftMargin: 16 * details.unit
                    Layout.rightMargin: 16 * details.unit
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    text: details.contact.organization || ""
                    font.pixelSize: Math.round(16 * details.unit)
                    color: Qt.alpha(theme.foreground, 0.72)
                }

                // Call and Message, for the first number.
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: false
                    Layout.fillHeight: false
                    Layout.topMargin: (details.compact ? 10 : 20) * details.unit
                    Layout.bottomMargin: (details.compact ? 4 : 12) * details.unit
                    visible: details.firstNumber !== ""
                    spacing: 32 * details.unit
                    Repeater {
                        model: [
                            { name: "callButton", glyph: "\u{F03F2}", text: qsTr("Call") },       // md-phone
                            { name: "messageButton", glyph: "\u{F0361}", text: qsTr("Message") }  // md-message
                        ]
                        delegate: ColumnLayout {
                            required property var modelData
                            required property int index
                            visible: index !== 0 || backend.calling
                            Layout.fillHeight: false
                            spacing: 6 * details.unit
                            GlyphButton {
                                objectName: modelData.name
                                Accessible.name: modelData.text
                                Layout.alignment: Qt.AlignHCenter
                                unit: details.unit * 1.2
                                filled: true
                                glyph: modelData.glyph
                                onClicked: index === 0 ? backend.call(details.firstNumber)
                                                       : backend.message(details.firstNumber)
                            }
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: modelData.text
                                font.pixelSize: Math.round(14 * details.unit)
                                color: theme.accent
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 8 * details.unit
                    color: Qt.alpha(theme.foreground, 0.12)
                }
                AbstractButton {
                    id: recorded
                    objectName: "contactRecordings"
                    Layout.fillWidth: true
                    implicitHeight: 60 * details.unit
                    visible: details.recordingCount > 0
                    focusPolicy: Qt.NoFocus
                    Accessible.name: qsTr("Recordings")
                    onClicked: details.showRecordings()
                    background: Rectangle { color: recorded.down ? Qt.alpha(theme.foreground, 0.08) : "transparent" }
                    contentItem: RowLayout {
                        spacing: 12 * details.unit
                        GlyphLabel {
                            Layout.leftMargin: 20 * details.unit
                            text: "\u{F040D}" // md-play_circle_outline
                            color: theme.accent
                            font.pixelSize: Math.round(24 * details.unit)
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Recordings")
                            elide: Text.ElideRight
                            font.pixelSize: Math.round(17 * details.unit)
                        }
                        Label {
                            Layout.rightMargin: 20 * details.unit
                            text: details.recordingCount
                            color: Qt.alpha(theme.foreground, 0.65)
                            font.pixelSize: Math.round(15 * details.unit)
                        }
                    }
                }
                Rectangle {
                    visible: recorded.visible
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Qt.alpha(theme.foreground, 0.12)
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 20 * details.unit
                    spacing: 16 * details.unit

                    Repeater {
                        model: details.phones
                        delegate: InfoRow {
                            required property var modelData
                            Layout.fillWidth: true
                            unit: details.unit
                            label: details.kindLabel(details.phoneKinds, modelData.type)
                            value: modelData.display || modelData.value
                            GlyphButton {
                                unit: details.unit
                                glyph: "\u{F0361}" // md-message
                                onClicked: backend.message(modelData.value)
                            }
                            GlyphButton {
                                unit: details.unit
                                glyph: "\u{F03F2}" // md-phone
                                visible: backend.calling
                                onClicked: backend.call(modelData.value)
                            }
                        }
                    }
                    Repeater {
                        model: details.emails
                        delegate: InfoRow {
                            required property var modelData
                            Layout.fillWidth: true
                            unit: details.unit
                            label: qsTr("Email") + " · " + details.kindLabel(details.emailKinds, modelData.type)
                            value: modelData.value
                        }
                    }
                    InfoRow {
                        Layout.fillWidth: true
                        visible: (details.contact.birthday || "") !== ""
                        unit: details.unit
                        label: qsTr("Birthday")
                        value: details.contact.birthday || ""
                    }
                    InfoRow {
                        Layout.fillWidth: true
                        visible: (details.contact.note || "") !== ""
                        unit: details.unit
                        label: qsTr("Note")
                        value: details.contact.note || ""
                    }
                }
            }
        }
    }
}
