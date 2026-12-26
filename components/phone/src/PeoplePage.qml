pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Chooses people from the contacts, and those who are not in them.
Item {
    id: page
    objectName: "peoplePage"

    required property real unit
    readonly property bool typing: search.activeFocus
    signal back()
    Component.onCompleted: backend.filterContacts("")

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: recordings.automatic === "except" ? qsTr("Never record") : qsTr("Always record")
            showBack: true
            onBack: page.back()
        }
        FlatField {
            id: search
            objectName: "peopleSearch"
            Layout.fillWidth: true
            Layout.leftMargin: 12 * page.unit
            Layout.rightMargin: 12 * page.unit
            Layout.bottomMargin: 8 * page.unit
            unit: page.unit
            hint: qsTr("Search by name or number")
            Accessible.name: hint
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            onTextChanged: backend.filterContacts(text)
        }

        component Person: SettingsRow {
            id: person
            property bool chosen
            unit: page.unit
            implicitHeight: 60 * page.unit
            Accessible.role: Accessible.CheckBox
            Accessible.checked: chosen
            GlyphLabel {
                Layout.rightMargin: 20 * page.unit
                text: person.chosen ? "\u{F0132}" : "\u{F0131}" // md-checkbox_marked, md-checkbox_blank_outline
                color: person.chosen ? theme.accent : Qt.alpha(theme.foreground, 0.5)
                font.pixelSize: Math.round(24 * page.unit)
            }
        }
        Person {
            objectName: "unknownPeople"
            Layout.fillWidth: true
            visible: search.text === ""
            glyph: "\u{F0625}" // md-help_circle_outline
            title: qsTr("Numbers not in contacts")
            chosen: recordings.unknownChosen
            onClicked: recordings.setUnknownChosen(!chosen)
        }
        ListView {
            id: list
            objectName: "people"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: backend.contacts
            onMovementStarted: search.focus = false
            delegate: Person {
                required property string key
                required property string name
                required property var numbers
                objectName: "person-" + name
                width: ListView.view.width
                // Someone without a number never calls.
                enabled: numbers.length > 0
                glyph: "\u{F0004}" // md-account
                title: name
                detail: numbers.length ? numbers.join(", ") : qsTr("No phone number")
                chosen: recordings.chosen.includes(key)
                onClicked: recordings.setChosen(key, !chosen)
            }
            Label {
                anchors.centerIn: parent
                visible: list.count === 0
                text: search.text.trim().length ? qsTr("No matches") : qsTr("No contacts yet")
                font.pixelSize: Math.round(16 * page.unit)
                color: Qt.alpha(theme.foreground, 0.65)
            }
        }
    }
}
