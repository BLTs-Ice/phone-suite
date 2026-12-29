import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 432
    height: 768
    minimumWidth: 280
    minimumHeight: 240
    visible: true
    title: qsTr("Contacts")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Give the list its own pane whenever the detail view can still fit.
    readonly property bool wide: width >= 720
    readonly property real u: Math.max(0.92, Math.min(1.20, width / (wide ? 768 : 432), height / 600))
    // 0 the list, 1 a contact, 2 the editor.
    property int page: 0
    // The contact shown or edited ("" in the editor: a new one).
    property string currentKey: ""
    property var current: ({})
    onCurrentChanged: backend.countRecordings(current.phones || [])
    readonly property bool typing: search.activeFocus || editor.typing || editor.pickingPhoto || win.importing
    readonly property bool importing: simImport.visible || cardFiles.visible
    property string editNotice: ""
    function importContacts() {
        if (backend.sim.supported())
            simImport.open()
        else
            backend.importFile()
    }
    SimImportDialog {
        id: simImport
        unit: win.u
        onFileRequested: backend.importFile()
    }
    CardFilesDialog {
        id: cardFiles
        unit: win.u
    }

    readonly property var phoneKinds: [
        { type: "cell", label: qsTr("Mobile") },
        { type: "home", label: qsTr("Home") },
        { type: "work", label: qsTr("Work") },
        { type: "", label: qsTr("Other") }
    ]
    readonly property var emailKinds: [
        { type: "home", label: qsTr("Personal") },
        { type: "work", label: qsTr("Work") },
        { type: "", label: qsTr("Other") }
    ]
    function kindLabel(kinds, type) {
        for (const kind of kinds)
            if (kind.type === type)
                return kind.label
        return kinds[kinds.length - 1].label
    }

    function show(key) {
        currentKey = key
        current = backend.contact(key)
        page = 1
    }
    // A new contact, with a number when another app asks to save one.
    function startNew(number) {
        if (page === 2) {
            editNotice = qsTr("Finish editing this contact first")
            return
        }
        editor.load(number ? { phones: [{ type: "cell", value: number }] } : {})
        page = 2
        editor.focusFirst()
    }
    function startEdit() {
        editor.load(current)
        page = 2
    }
    function editFromPhone(key) {
        if (page === 2) {
            if (editor.key !== key)
                editNotice = qsTr("Finish editing this contact first")
            return
        }
        if (!backend.contact(key).key) {
            editNotice = qsTr("This contact is no longer available")
            return
        }
        win.contentItem.forceActiveFocus()
        show(key)
        startEdit()
    }
    function save() {
        const key = backend.save(editor.fields())
        if (key !== "") {
            // Off the hidden field: the keyboard goes, and the keys work again.
            contentItem.forceActiveFocus()
            show(key)
        }
    }
    function back() {
        if (editor.pickingPhoto) {
            editor.pickingPhoto = false
            return
        }
        editNotice = ""
        contentItem.forceActiveFocus()
        if (page === 2 && currentKey !== "" && editor.key !== "")
            page = 1
        else
            page = 0
    }

    Connections {
        target: backend
        function onFilesRequested() { cardFiles.open() }
        // Another app (or an import) changed the book: the open contact follows.
        function onTotalChanged() {
            if (win.currentKey === "")
                return
            win.current = backend.contact(win.currentKey)
            if (win.current.key === undefined && win.page === 1) {
                win.currentKey = ""
                win.page = 0
            }
        }
    }

    Shortcut { sequences: ["?"]; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequences: ["F1"]; enabled: !win.importing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "N"; enabled: !win.typing && win.page !== 2; onActivated: win.startNew() }
    Shortcut { sequence: "Ctrl+N"; enabled: win.page !== 2 && !win.importing; onActivated: win.startNew() }
    Shortcut { sequence: "I"; enabled: !win.typing && win.page === 0 && !win.importing; onActivated: win.importContacts() }
    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: { win.page = 0; search.forceActiveFocus() } }
    Shortcut { sequence: "E"; enabled: !win.typing && win.page === 1; onActivated: win.startEdit() }
    Shortcut { sequence: "C"; enabled: backend.calling && !win.typing && win.page === 1 && details.firstNumber !== ""; onActivated: backend.call(details.firstNumber) }
    Shortcut { sequence: "M"; enabled: !win.typing && win.page === 1 && details.firstNumber !== ""; onActivated: backend.message(details.firstNumber) }
    Shortcut { sequence: "Ctrl+S"; enabled: win.page === 2 && !editor.pickingPhoto; onActivated: win.save() }
    Shortcut {
        sequence: "Up"; enabled: !win.typing && win.page === 0
        onActivated: list.decrementCurrentIndex()
    }
    Shortcut {
        sequence: "Down"; enabled: !win.typing && win.page === 0
        onActivated: list.incrementCurrentIndex()
    }
    Shortcut {
        sequence: "Return"; enabled: !win.typing && win.page === 0 && list.currentIndex >= 0
        onActivated: win.show(backend.contacts.get(list.currentIndex).key)
    }
    Shortcut {
        sequence: "Escape"
        enabled: !win.importing
        onActivated: editor.pickingPhoto ? editor.goUp() : win.typing ? win.contentItem.forceActiveFocus() : win.back()
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // ---------------------------------------------------------- the list
            Rectangle {
                objectName: "listPage"
                enabled: win.page !== 2
                visible: win.wide || win.page === 0
                Layout.fillHeight: true
                Layout.fillWidth: !win.wide
                Layout.preferredWidth: win.wide ? Math.max(320, Math.min(420, Math.round(win.width * 0.4))) : -1
                color: win.wide ? (theme.colors.lighter_background || Qt.alpha(theme.foreground, 0.03)) : theme.background

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        Layout.preferredHeight: (win.height < 460 ? 56 : 72) * win.u
                        Layout.leftMargin: 20 * win.u
                        Layout.rightMargin: 8 * win.u
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Contacts")
                            font.pixelSize: Math.round(26 * win.u)
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        GlyphButton {
                            objectName: "importButton"
                            unit: win.u
                            glyph: "\u{F02FA}" // md-import
                            Accessible.name: qsTr("Import")
                            onClicked: win.importContacts()
                        }
                        GlyphButton {
                            objectName: "newButton"
                            unit: win.u
                            glyph: "\u{F0014}" // md-account_plus
                            onClicked: win.startNew()
                        }
                    }

                    FlatField {
                        id: search
                        objectName: "search"
                        Layout.fillWidth: true
                        Layout.leftMargin: 12 * win.u
                        Layout.rightMargin: 12 * win.u
                        Layout.bottomMargin: 8 * win.u
                        unit: win.u
                        hint: backend.total > 0 ? qsTr("Search %Ln contacts", "", backend.total) : qsTr("Search")
                        onTextChanged: backend.filter = text
                    }

                    ListView {
                        id: list
                        objectName: "contacts"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        leftMargin: 4 * win.u
                        rightMargin: 4 * win.u
                        clip: true
                        model: backend.contacts
                        currentIndex: -1
                        boundsBehavior: Flickable.StopAtBounds
                        section.property: "section"
                        section.delegate: Label {
                            required property string section
                            width: ListView.view.width
                            leftPadding: 16 * win.u
                            topPadding: 10 * win.u
                            bottomPadding: 4 * win.u
                            text: section
                            font.pixelSize: Math.round(14 * win.u)
                            font.bold: true
                            color: theme.accent
                        }
                        delegate: ContactRow {
                            unit: win.u
                            current: (win.wide && key === win.currentKey) || (!win.wide && index === list.currentIndex)
                            onOpened: {
                                list.currentIndex = index
                                win.show(key)
                            }
                        }

                        Label {
                            objectName: "emptyList"
                            anchors.centerIn: parent
                            width: parent.width - 64 * win.u
                            visible: list.count === 0
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: backend.filter !== "" ? qsTr("No contact matches “%1”").arg(backend.filter)
                                                        : qsTr("No contacts yet. Add one, or import a .vcf file.")
                            font.pixelSize: Math.round(16 * win.u)
                            color: Qt.alpha(theme.foreground, 0.84)
                        }
                    }
                }
            }

            Rectangle {
                objectName: "paneDivider"
                visible: win.wide
                Layout.fillHeight: true
                Layout.minimumWidth: 2
                Layout.maximumWidth: 2
                // Keep one solid edge beside the selection, content and bottom controls.
                color: Qt.tint(theme.colors.lighter_background || theme.background,
                               Qt.alpha(theme.foreground, 0.30))
            }

            // ------------------------------------------------ a contact, or editing
            StackLayout {
                visible: win.wide || win.page !== 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.page === 2 ? 2 : win.page === 1 ? 1 : 0

                Item {
                    Label {
                        anchors.centerIn: parent
                        text: qsTr("Pick a contact, or press N to add one")
                        width: parent.width - 64
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Qt.alpha(theme.foreground, 0.84)
                    }
                }

                ContactDetails {
                    id: details
                    objectName: "detailsPage"
                    unit: win.u
                    contact: win.current
                    showBack: !win.wide
                    phoneKinds: win.phoneKinds
                    emailKinds: win.emailKinds
                    onBack: win.back()
                    onEdit: win.startEdit()
                    recordingCount: backend.recorded
                    onShowRecordings: backend.showRecordings()
                }

                ContactEditor {
                    id: editor
                    objectName: "editorPage"
                    unit: win.u
                    phoneKinds: win.phoneKinds
                    emailKinds: win.emailKinds
                    onCancelled: win.back()
                    onSaved: win.save()
                    onRemoved: {
                        if (backend.remove(editor.key)) {
                            win.currentKey = ""
                            win.page = 0
                        }
                    }
                }
            }
        }

        // What went wrong with the last action, until dismissed.
        Banner {
            objectName: "error"
            unit: win.u
            text: backend.error
            fill: theme.colors.red || "#e06c75"
            onDismissed: backend.clearError()
        }
        // What an import did; it goes by itself.
        Banner {
            objectName: "notice"
            unit: win.u
            text: win.editNotice || backend.notice
            fill: theme.accent
            visible: text !== "" && backend.error === ""
            onDismissed: { win.editNotice = ""; backend.clearNotice() }
            Timer {
                running: backend.notice !== "" || win.editNotice !== ""
                interval: 4000
                onTriggered: { win.editNotice = ""; backend.clearNotice() }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        width: Math.min(win.width - 16 * win.u, 480 * win.u)
        height: Math.min(win.height - 16 * win.u, shortcuts.implicitHeight + 2 * padding)
        padding: 16 * win.u
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        contentItem: Flickable {
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: shortcuts.implicitHeight
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                id: shortcuts
                width: parent.width
                spacing: 8 * win.u
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                Repeater {
                    model: [
                        { keys: "N", action: qsTr("Add a contact") },
                        { keys: "I", action: qsTr("Import") },
                        { keys: "/", action: qsTr("Search the contacts") },
                        { keys: "↑ ↓", action: qsTr("Pick a contact") },
                        { keys: "Enter", action: qsTr("Open it") },
                        backend.calling ? { keys: "C / M", action: qsTr("Call or text the open contact") }
                                        : { keys: "M", action: qsTr("Message") },
                        { keys: "E", action: qsTr("Edit the open contact") },
                        { keys: "Ctrl+S", action: qsTr("Save the contact being edited") },
                        { keys: "Esc", action: qsTr("Leave the field, or go back") },
                        { keys: "?", action: qsTr("Show or hide the shortcuts") },
                        { keys: "Q", action: qsTr("Quit") }
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10 * win.u

                        Label {
                            Layout.preferredWidth: 90 * win.u
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: Math.round(10 * win.u)
                            text: modelData.keys
                            color: theme.accent
                            font.bold: true
                            font.pixelSize: Math.round(15 * win.u)
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            wrapMode: Text.Wrap
                            text: modelData.action
                            font.pixelSize: Math.round(15 * win.u)
                        }
                    }
                }
            }
        }
    }
}
