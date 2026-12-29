pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The same address book as Contacts. Only an explicit phone button dials,
// so scrolling through a person's different numbers never picks one for them.
Item {
    id: page
    required property real unit
    required property bool selected
    readonly property bool typing: search.activeFocus && selected
    readonly property color secondary: Qt.alpha(theme.foreground, 0.65)
    property var current: ({})
    readonly property bool showingContact: !!current.key
    enabled: selected

    function dismissKeyboard() {
        if (search.activeFocus) {
            search.focus = false
            Qt.inputMethod.hide()
        }
    }
    onSelectedChanged: {
        if (selected)
            backend.filterContacts(search.text)
        else
            dismissKeyboard()
    }

    function showContact(key) {
        dismissKeyboard()
        current = backend.contact(key)
    }
    function backToList() { current = ({}) }
    Connections {
        target: backend
        function onContactBookChanged() {
            if (page.showingContact)
                page.current = backend.contact(page.current.key)
        }
    }
    Loader {
        anchors.fill: parent
        active: page.showingContact
        sourceComponent: ContactDetails {
            objectName: "phoneContactDetails"
            unit: page.unit
            contact: page.current
            phoneKinds: [
                { type: "cell", label: qsTr("Mobile") },
                { type: "home", label: qsTr("Home") },
                { type: "work", label: qsTr("Work") },
                { type: "", label: qsTr("Other") }
            ]
            emailKinds: [
                { type: "home", label: qsTr("Personal") },
                { type: "work", label: qsTr("Work") },
                { type: "", label: qsTr("Other") }
            ]
            onBack: page.backToList()
            onEdit: backend.editContact(page.current.key)
            readonly property var numbers: page.current.phones || []
            recordingCount: recordings.all.count > 0 ? recordings.countFor(numbers) : 0
            onShowRecordings: recordings.showPerson(page.current.name, numbers)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        visible: !page.showingContact
        enabled: visible
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 72 * page.unit
            Layout.leftMargin: 20 * page.unit
            Layout.rightMargin: 8 * page.unit
            Label {
                Layout.fillWidth: true
                text: qsTr("Contacts")
                font.pixelSize: Math.round(26 * page.unit)
                font.bold: true
                elide: Text.ElideRight
            }
            GlyphButton {
                objectName: "newContact"
                unit: page.unit
                glyph: "\u{F0014}" // md-account_plus
                glyphColor: theme.accent
                Accessible.name: qsTr("New contact")
                onClicked: {
                    page.dismissKeyboard()
                    backend.addContact("")
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: search.implicitHeight
            Layout.leftMargin: 12 * page.unit
            Layout.rightMargin: 12 * page.unit
            Layout.bottomMargin: 8 * page.unit
            FlatField {
                id: search
                objectName: "contactSearch"
                anchors.fill: parent
                unit: page.unit
                hint: qsTr("Search by name or number")
                Accessible.name: hint
                rightPadding: (clearSearch.visible ? 52 : 16) * page.unit
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                onTextChanged: {
                    backend.filterContacts(text)
                    list.positionViewAtBeginning()
                }
                onAccepted: page.dismissKeyboard()
                Keys.onEscapePressed: {
                    if (text.length) search.clear()
                    else page.dismissKeyboard()
                }
            }
            GlyphButton {
                id: clearSearch
                objectName: "clearSearch"
                visible: search.text.length > 0
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                unit: page.unit
                glyph: "\u{F0156}" // md-close
                glyphColor: page.secondary
                Accessible.name: qsTr("Clear search")
                onClicked: search.clear()
            }
        }

        ListView {
            id: list
            objectName: "contacts"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            onMovementStarted: page.dismissKeyboard()
            model: backend.contacts
            currentIndex: -1
            section.property: "section"
            section.delegate: Label {
                required property string section
                width: list.width
                leftPadding: 20 * page.unit
                topPadding: 10 * page.unit
                bottomPadding: 4 * page.unit
                text: section
                color: theme.accent
                font.bold: true
                font.pixelSize: Math.round(14 * page.unit)
            }
            delegate: Column {
                id: person
                required property string key
                required property string photo
                required property string name
                required property var numbers
                width: list.width
                Repeater {
                    model: Math.max(1, person.numbers.length)
                    delegate: Item {
                        id: line
                        required property int index
                        readonly property string number: person.numbers[index] || ""
                        width: person.width
                        height: Math.max(48, (index === 0 ? 64 : 48) * page.unit)
                        // Give the handset its own hit area. The rest opens
                        // details, including a card with no phone number.
                        AbstractButton {
                            id: openCard
                            objectName: "openContact" + line.index
                            anchors.fill: parent
                            anchors.rightMargin: line.number ? 56 * page.unit : 0
                            focusPolicy: Qt.NoFocus
                            Accessible.name: qsTr("View %1").arg(person.name)
                            onClicked: page.showContact(person.key)
                            background: Rectangle {
                                color: openCard.down ? Qt.alpha(theme.foreground, 0.08) : "transparent"
                                radius: Math.min(4, theme.radius)
                            }
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16 * page.unit
                            anchors.rightMargin: 8 * page.unit
                            spacing: 12 * page.unit
                            Item {
                                implicitWidth: avatar.implicitWidth
                                implicitHeight: avatar.implicitHeight
                                Avatar {
                                    id: avatar
                                    objectName: "contactAvatar"
                                    visible: line.index === 0
                                    unit: page.unit * 0.85
                                    name: person.name
                                    photo: line.index === 0 ? person.photo : ""
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2 * page.unit
                                Label {
                                    objectName: "contactRowName"
                                    Layout.fillWidth: true
                                    visible: line.index === 0
                                    text: person.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.pixelSize: Math.round(17 * page.unit)
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: line.number || qsTr("No phone number")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: page.secondary
                                    font.pixelSize: Math.round(14 * page.unit)
                                }
                            }
                            GlyphButton {
                                objectName: "callContact" + line.index
                                unit: page.unit
                                visible: line.number !== ""
                                enabled: visible && page.selected
                                glyph: "\u{F03F2}" // md-phone
                                glyphColor: theme.accent
                                Accessible.name: qsTr("Call %1 at %2").arg(person.name).arg(line.number)
                                onClicked: {
                                    page.dismissKeyboard()
                                    backend.call(line.number)
                                }
                            }
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: list.count === 0
                text: search.text.trim().length ? qsTr("No matches") : qsTr("No contacts yet")
                font.pixelSize: Math.round(16 * page.unit)
                color: page.secondary
            }
        }
    }
}
