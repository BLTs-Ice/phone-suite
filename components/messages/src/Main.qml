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
    title: qsTr("Messages")
    header: SimNotice { unit: win.u }
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Give the list its own pane whenever the detail view can still fit.
    readonly property bool wide: width >= 720
    readonly property real u: Math.max(0.92, Math.min(1.20, width / (wide ? 768 : 432), height / 600))
    // The page a portrait window shows: the list, a conversation, a new message.
    property int page: 0
    readonly property bool typing: search.activeFocus || composer.field.activeFocus
                                   || newComposer.field.activeFocus || toField.activeFocus

    onActiveChanged: backend.active = active
    Component.onCompleted: backend.active = active

    function openConversation(peer) {
        backend.open(peer)
        page = 1
    }
    function startNew() {
        backend.open("")
        page = 2
        toField.forceActiveFocus()
    }
    function back() {
        if (page !== 0) {
            backend.open("")
            page = 0
        }
    }

    // Times as the list and the conversation show them, in the Omarchy language.
    function dayOf(ms) {
        const d = new Date(ms)
        return new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime()
    }
    function daysAgo(ms) {
        return Math.round((dayOf(Date.now()) - dayOf(ms)) / 86400000)
    }
    // language is an argument so a binding that calls these is evaluated
    // again when the Omarchy language changes.
    function listTime(ms, language) {
        const ago = daysAgo(ms)
        if (ago === 0)
            return new Date(ms).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        if (ago === 1)
            return qsTr("Yesterday")
        if (ago < 7)
            return new Date(ms).toLocaleDateString(Qt.locale(), "ddd")
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function clockTime(ms, language) {
        return new Date(ms).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }
    function dayLabel(ms, language) {
        const ago = daysAgo(ms)
        if (ago === 0)
            return qsTr("Today")
        if (ago === 1)
            return qsTr("Yesterday")
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.LongFormat)
    }

    // Single keys only while nothing is being typed; the Ctrl forms always.
    Shortcut { sequences: ["?"]; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequences: ["F1"]; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: win.startNew() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.startNew() }
    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: { win.back(); search.forceActiveFocus() } }
    Shortcut {
        sequence: "Up"; enabled: !win.typing && (win.wide || win.page === 0)
        onActivated: list.decrementCurrentIndex()
    }
    Shortcut {
        sequence: "Down"; enabled: !win.typing && (win.wide || win.page === 0)
        onActivated: list.incrementCurrentIndex()
    }
    Shortcut {
        sequence: "Return"; enabled: !win.typing && list.currentIndex >= 0 && (win.wide || win.page === 0)
        onActivated: {
            win.openConversation(backend.conversations.get(list.currentIndex).peer)
            composer.field.forceActiveFocus()
        }
    }
    Shortcut {
        sequence: "Escape"
        onActivated: win.typing ? win.contentItem.forceActiveFocus() : win.back()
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
                        Layout.preferredHeight: (win.height < 460 ? 56 : 72) * win.u
                        Layout.leftMargin: 20 * win.u
                        Layout.rightMargin: 8 * win.u
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Messages")
                            font.pixelSize: Math.round(26 * win.u)
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        GlyphButton {
                            objectName: "newButton"
                            unit: win.u
                            glyph: "\u{F10BB}" // md-message_plus_outline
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
                        hint: qsTr("Search")
                        onTextChanged: backend.filter = text
                    }

                    ListView {
                        id: list
                        objectName: "conversations"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        leftMargin: 4 * win.u
                        rightMargin: 4 * win.u
                        clip: true
                        model: backend.conversations
                        currentIndex: -1
                        boundsBehavior: Flickable.StopAtBounds
                        delegate: ConversationRow {
                            unit: win.u
                            current: win.wide && peer === backend.peer
                            when: win.listTime(time, translator.language)
                            onOpened: {
                                list.currentIndex = index
                                win.openConversation(peer)
                            }
                        }

                        Label {
                            objectName: "emptyList"
                            anchors.centerIn: parent
                            width: parent.width - 64 * win.u
                            visible: list.count === 0
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: backend.filter !== "" ? qsTr("No conversation matches “%1”").arg(backend.filter)
                                                        : qsTr("No messages yet")
                            font.pixelSize: Math.round(16 * win.u)
                            color: Qt.alpha(theme.foreground, 0.84)
                        }
                    }

                    Rectangle {
                        objectName: "agentMissing"
                        visible: !backend.agentAvailable
                        Layout.fillWidth: true
                        Layout.preferredHeight: agentLabel.implicitHeight + 24 * win.u
                        color: Qt.alpha(theme.colors.red || "#e06c75", 0.15)
                        Label {
                            id: agentLabel
                            anchors.fill: parent
                            anchors.margins: 12 * win.u
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.Wrap
                            text: qsTr("The phone agent is not running: messages can't be sent or received.")
                            font.pixelSize: Math.round(14 * win.u)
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

            // ------------------------------------------- the conversation side
            StackLayout {
                visible: win.wide || win.page !== 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.page === 2 ? 2 : backend.peer !== "" ? 1 : 0

                // Nothing open (a wide window only).
                Item {
                    Label {
                        anchors.centerIn: parent
                        text: qsTr("Pick a conversation, or press N to write a new message")
                        width: parent.width - 64
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Qt.alpha(theme.foreground, 0.84)
                    }
                }

                // A conversation.
                Item {
                    objectName: "threadPage"
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: (win.height < 460 ? 56 : 72) * win.u
                            Layout.leftMargin: 4 * win.u
                            Layout.rightMargin: 12 * win.u
                            spacing: 8 * win.u
                            GlyphButton {
                                objectName: "backButton"
                                visible: !win.wide
                                unit: win.u
                                glyph: win.rightToLeft ? "\u{F0054}" : "\u{F004D}" // md-arrow_right / md-arrow_left
                                onClicked: win.back()
                            }
                            Avatar {
                                Layout.leftMargin: win.wide ? 12 * win.u : 0
                                unit: win.u * 0.85
                                name: backend.peerName
                            }
                            Label {
                                objectName: "threadTitle"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: backend.peerName
                                elide: Text.ElideRight
                                font.pixelSize: Math.round(19 * win.u)
                                font.bold: true
                            }
                            GlyphButton {
                                objectName: "addContactButton"
                                visible: !backend.peerKnown
                                unit: win.u
                                glyph: "\u{F0014}" // md-account_plus
                                onClicked: backend.addContact(backend.peer)
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Qt.alpha(theme.foreground, 0.12)
                        }

                        ListView {
                            id: thread
                            objectName: "thread"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: backend.thread
                            boundsBehavior: Flickable.StopAtBounds
                            // A short conversation sits at the bottom, by the field.
                            topMargin: Math.max(8 * win.u, height - contentHeight - 8 * win.u)
                            bottomMargin: 8 * win.u
                            delegate: MessageBubble {
                                unit: win.u
                                day: firstOfDay ? win.dayLabel(time, translator.language) : ""
                                clock: win.clockTime(time, translator.language)
                                onRetry: backend.retry(messageId)
                            }
                            onCountChanged: Qt.callLater(positionViewAtEnd)
                            Connections {
                                target: backend
                                function onPeerChanged() { Qt.callLater(thread.positionViewAtEnd) }
                            }
                        }

                        Composer {
                            id: composer
                            Layout.fillWidth: true
                            unit: win.u
                            canSend: backend.agentAvailable && !backend.radio.blocked
                            onSent: (text) => backend.send(text)
                        }
                    }
                }

                // A new message.
                Item {
                    objectName: "newPage"
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: (win.height < 460 ? 56 : 72) * win.u
                            Layout.leftMargin: 4 * win.u
                            Layout.rightMargin: 12 * win.u
                            spacing: 8 * win.u
                            GlyphButton {
                                visible: !win.wide
                                unit: win.u
                                glyph: win.rightToLeft ? "\u{F0054}" : "\u{F004D}"
                                onClicked: win.back()
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.leftMargin: win.wide ? 16 * win.u : 0
                                text: qsTr("New message")
                                font.pixelSize: Math.round(19 * win.u)
                                font.bold: true
                                elide: Text.ElideRight
                            }
                        }

                        FlatField {
                            id: toField
                            objectName: "toField"
                            Layout.fillWidth: true
                            Layout.leftMargin: 16 * win.u
                            Layout.rightMargin: 16 * win.u
                            unit: win.u
                            hint: qsTr("To: phone number")
                            inputMethodHints: Qt.ImhDialableCharactersOnly
                            onAccepted: newComposer.field.forceActiveFocus()
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.leftMargin: 20 * win.u
                            Layout.rightMargin: 20 * win.u
                            Layout.topMargin: 6 * win.u
                            visible: toField.text !== ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: backend.numberFrom(toField.text) !== ""
                                  ? backend.displayName(backend.numberFrom(toField.text))
                                  : qsTr("Not a phone number")
                            font.pixelSize: Math.round(14 * win.u)
                            color: backend.numberFrom(toField.text) !== "" ? theme.accent : (theme.colors.red || "#e06c75")
                        }
                        Item { Layout.fillHeight: true }

                        Composer {
                            id: newComposer
                            Layout.fillWidth: true
                            unit: win.u
                            canSend: backend.agentAvailable && !backend.radio.blocked && backend.numberFrom(toField.text) !== ""
                            onSent: (text) => {
                                if (backend.sendTo(toField.text, text)) {
                                    toField.clear()
                                    win.page = 1
                                    composer.field.forceActiveFocus()
                                }
                            }
                        }
                    }
                }
            }
        }

        // What went wrong with the last action, until dismissed.
        Rectangle {
            objectName: "error"
            visible: backend.error !== ""
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8 * win.u
            implicitHeight: errorRow.implicitHeight + 16 * win.u
            radius: Math.min(4, theme.radius)
            color: theme.colors.red || "#e06c75"
            RowLayout {
                id: errorRow
                anchors.fill: parent
                anchors.margins: 8 * win.u
                Label {
                    Layout.fillWidth: true
                    text: backend.error
                    wrapMode: Text.Wrap
                    color: theme.background
                    font.pixelSize: Math.round(14 * win.u)
                }
                GlyphButton {
                    unit: win.u * 0.8
                    glyph: "\u{F0156}" // md-close
                    glyphColor: theme.background
                    onClicked: backend.clearError()
                }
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
                // A popup is not an Item and doesn't inherit the window's
                // mirroring, so its content opts in.
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                Repeater {
                    model: [
                        { keys: "N", action: qsTr("Write a new message") },
                        { keys: "/", action: qsTr("Search the conversations") },
                        { keys: "↑ ↓", action: qsTr("Pick a conversation") },
                        { keys: "Enter", action: qsTr("Open it, or send what is written") },
                        { keys: "Shift+Enter", action: qsTr("Start a new line") },
                        { keys: "Esc", action: qsTr("Leave the field, or go back") },
                        { keys: "?", action: qsTr("Show or hide the shortcuts") },
                        { keys: "Q", action: qsTr("Quit") }
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10 * win.u

                        Label {
                            Layout.preferredWidth: 110 * win.u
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
