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

    readonly property var phones: contact.phones || []
    readonly property var emails: contact.emails || []
    readonly property string firstNumber: phones.length > 0 ? phones[0].value : ""

    signal back()
    signal edit()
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
            Layout.preferredHeight: 72 * details.unit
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
                    unit: details.unit * 2
                    name: details.contact.name || ""
                    photo: details.contact.photo || ""
                }
                Label {
                    objectName: "contactName"
                    Layout.fillWidth: true
                    Layout.topMargin: 16 * details.unit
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
                    Layout.topMargin: 20 * details.unit
                    Layout.bottomMargin: 12 * details.unit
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
