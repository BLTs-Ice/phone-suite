import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Adding or editing a contact: the name, numbers, addresses and the rest; a
// contact that exists can be deleted here too.
Item {
    id: editor

    required property real unit
    required property var phoneKinds
    required property var emailKinds
    property string key: ""
    property string photo: ""
    property bool photoEdited: false
    property bool pickingPhoto: false
    readonly property bool typing: given.activeFocus || family.activeFocus || company.activeFocus
                                   || birthday.activeFocus || note.activeFocus
                                   || (Window.activeFocusItem instanceof TextInput || Window.activeFocusItem instanceof TextEdit)
                                      && editor.visible

    signal cancelled()
    signal saved()
    signal removed()

    ListModel { id: phones }
    ListModel { id: emails }

    function load(contact) {
        pickingPhoto = false
        photoEdited = false
        photo = contact.photo || ""
        key = contact.key || ""
        given.text = contact.given || (contact.family ? "" : contact.name || "")
        family.text = contact.family || ""
        company.text = contact.organization || ""
        birthday.text = contact.birthday || ""
        note.text = contact.note || ""
        phones.clear()
        for (const p of contact.phones || [])
            phones.append({ type: p.type, value: p.value })
        if (phones.count === 0)
            phones.append({ type: "cell", value: "" })
        emails.clear()
        for (const e of contact.emails || [])
            emails.append({ type: e.type, value: e.value })
        scroller.contentY = 0
    }
    function fields() {
        const list = (model) => {
            const out = []
            for (let i = 0; i < model.count; ++i)
                out.push({ type: model.get(i).type, value: model.get(i).value })
            return out
        }
        const data = { key: key, given: given.text, family: family.text, organization: company.text,
                       birthday: birthday.text, note: note.text, phones: list(phones), emails: list(emails) }
        if (photoEdited) data.photo = photo
        return data
    }
    function focusFirst() { given.forceActiveFocus() }
    function pick() {
        editor.forceActiveFocus()
        Qt.inputMethod.hide()
        pickingPhoto = true
    }
    function goUp() { picker.item?.goUp() }
    function setPhoto(value) {
        photo = value
        photoEdited = true
        pickingPhoto = false
    }

    Loader {
        id: picker
        active: editor.pickingPhoto
        anchors.fill: parent
        sourceComponent: PhotoPicker {
            unit: editor.unit
            onCancelled: editor.pickingPhoto = false
            onSelected: value => editor.setPhoto(value)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        visible: !editor.pickingPhoto
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 72 * editor.unit
            Layout.leftMargin: 4 * editor.unit
            Layout.rightMargin: 8 * editor.unit
            GlyphButton {
                objectName: "cancelButton"
                Accessible.name: qsTr("Cancel")
                unit: editor.unit
                glyph: "\u{F0156}" // md-close
                onClicked: editor.cancelled()
            }
            Label {
                Layout.fillWidth: true
                text: editor.key === "" ? qsTr("New contact") : qsTr("Edit contact")
                font.pixelSize: Math.round(19 * editor.unit)
                font.bold: true
                elide: Text.ElideRight
            }
            GlyphButton {
                objectName: "saveButton"
                Accessible.name: qsTr("Save")
                unit: editor.unit
                filled: true
                glyph: "\u{F012C}" // md-check
                onClicked: editor.saved()
            }
        }

        Flickable {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: form.implicitHeight + 32 * editor.unit
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: form
                x: 16 * editor.unit
                width: parent.width - 32 * editor.unit
                spacing: 10 * editor.unit

                ColumnLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4 * editor.unit
                    Layout.bottomMargin: 2 * editor.unit
                    spacing: 0
                    AbstractButton {
                        id: portrait
                        objectName: "photoButton"
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 92 * editor.unit
                        Layout.preferredHeight: 92 * editor.unit
                        focusPolicy: Qt.NoFocus
                        Accessible.name: choose.text
                        onClicked: editor.pick()
                        background: Item {}
                        contentItem: Avatar {
                            objectName: "editorAvatar"
                            unit: editor.unit * 1.9
                            name: (given.text + " " + family.text).trim()
                            photo: editor.photo
                            opacity: portrait.down ? 0.7 : 1
                            Rectangle {
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                width: 32 * editor.unit
                                height: width
                                radius: width / 2
                                color: theme.accent
                                border.width: 3 * editor.unit
                                border.color: theme.background
                                GlyphLabel {
                                    anchors.centerIn: parent
                                    text: "\u{F0100}" // md-camera
                                    color: theme.accentForeground
                                    font.pixelSize: Math.round(16 * editor.unit)
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 2 * editor.unit
                        Button {
                            id: choose
                            objectName: "choosePhoto"
                            flat: true
                            text: editor.photo ? qsTr("Change photo") : qsTr("Add photo")
                            font.pixelSize: Math.round(15 * editor.unit)
                            font.capitalization: Font.MixedCase
                            Material.foreground: theme.accent
                            onClicked: editor.pick()
                        }
                        Button {
                            objectName: "removePhoto"
                            visible: editor.photo !== ""
                            flat: true
                            text: qsTr("Remove")
                            Accessible.name: qsTr("Remove photo")
                            font.pixelSize: Math.round(15 * editor.unit)
                            font.capitalization: Font.MixedCase
                            Material.foreground: theme.colors.red || "#e06c75"
                            onClicked: editor.setPhoto("")
                        }
                    }
                }

                FlatField { id: given; objectName: "givenField"; Layout.fillWidth: true; unit: editor.unit; hint: qsTr("First name") }
                FlatField { id: family; objectName: "familyField"; Layout.fillWidth: true; unit: editor.unit; hint: qsTr("Last name") }
                FlatField { id: company; objectName: "companyField"; Layout.fillWidth: true; unit: editor.unit; hint: qsTr("Company") }

                SectionLabel { unit: editor.unit; text: qsTr("Phone") }
                EntryList {
                    Layout.fillWidth: true
                    unit: editor.unit
                    model: phones
                    kinds: editor.phoneKinds
                    hint: qsTr("Phone number")
                    addText: qsTr("Add a number")
                    inputHints: Qt.ImhDialableCharactersOnly
                    objectPrefix: "phone"
                }

                SectionLabel { unit: editor.unit; text: qsTr("Email") }
                EntryList {
                    Layout.fillWidth: true
                    unit: editor.unit
                    model: emails
                    kinds: editor.emailKinds
                    hint: qsTr("Email address")
                    addText: qsTr("Add an address")
                    inputHints: Qt.ImhEmailCharactersOnly
                    objectPrefix: "email"
                }

                SectionLabel { unit: editor.unit; text: qsTr("More") }
                FlatField {
                    id: birthday
                    objectName: "birthdayField"
                    Layout.fillWidth: true
                    unit: editor.unit
                    hint: qsTr("Birthday (YYYY-MM-DD)")
                    inputMethodHints: Qt.ImhDate
                }
                FlatField { id: note; objectName: "noteField"; Layout.fillWidth: true; unit: editor.unit; hint: qsTr("Note") }

                Button {
                    objectName: "deleteButton"
                    visible: editor.key !== ""
                    Layout.topMargin: 16 * editor.unit
                    Layout.alignment: Qt.AlignHCenter
                    flat: true
                    text: qsTr("Delete contact")
                    font.pixelSize: Math.round(16 * editor.unit)
                    Material.foreground: theme.colors.red || "#e06c75"
                    onClicked: confirm.open()
                }
            }
        }
    }

    Dialog {
        id: confirm
        objectName: "confirmDelete"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Delete this contact?")
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: editor.removed()
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        Label {
            text: qsTr("It is deleted from this phone. This can't be undone.")
            wrapMode: Text.Wrap
        }
    }
}
