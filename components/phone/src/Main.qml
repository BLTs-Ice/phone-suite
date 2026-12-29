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
    title: qsTr("Phone")
    header: SimNotice { unit: win.u }
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property real u: Math.max(0.92, Math.min(1.4, width / 432, height / 680))
    readonly property bool shortWindow: height < 450
    readonly property int contactsTab: 1
    readonly property int keypadTab: 2
    readonly property int settingsTab: 3
    property int tab: keypadTab
    onTabChanged: recordings.close()
    // In the log: every call, or those that are recorded.
    property bool onlyRecordings: false
    readonly property color secondary: Qt.alpha(theme.foreground, 0.65)
    readonly property color green: theme.colors.green || "#98c379"

    function key(k) {
        if (backend.inCall) {
            // A tone typed on the keyboard shows the keypad, and what was sent.
            if (backend.callState === "active")
                callScreen.keypadShown = true
            backend.tone(k)
        }
        else
            backend.press(k)
    }

    // language is an argument so these are evaluated again when the Omarchy
    // language changes.
    function when(ms, language) {
        const d = new Date(ms)
        const today = new Date()
        const day = (x) => new Date(x.getFullYear(), x.getMonth(), x.getDate()).getTime()
        const ago = Math.round((day(today) - day(d)) / 86400000)
        if (ago === 0)
            return d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        if (ago === 1)
            return qsTr("Yesterday")
        if (ago < 7)
            return d.toLocaleDateString(Qt.locale(), "ddd")
        return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function duration(seconds, language) {
        if (seconds <= 0)
            return ""
        if (seconds < 60)
            return qsTr("%Ln s", "", seconds)
        return qsTr("%Ln min", "", Math.round(seconds / 60))
    }

    // The keypad's keys, typed or pressed; during a call they send tones.
    readonly property bool onKeypad: !backend.inCall && tab === keypadTab && !viewer.visible && !help.visible
    readonly property bool keysOn: onKeypad || (backend.inCall && !help.visible)
    Connections {
        target: backend
        function onKeypadRequested() { win.tab = win.keypadTab }
    }
    // The notice of a locked card, here or in another app.
    Connections {
        target: sim
        function onRequested() {
            win.tab = win.settingsTab
            settings.open("sim")
        }
    }
    DigitShortcut { key: "0"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "1"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "2"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "3"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "4"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "5"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "6"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "7"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "8"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "9"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "*"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "#"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    DigitShortcut { key: "+"; enabled: win.keysOn; onTyped: (k) => win.key(k) }
    Shortcut { sequence: "Backspace"; enabled: win.onKeypad; onActivated: backend.backspace() }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: win.onKeypad || (backend.callState === "incoming" && !help.visible)
        onActivated: {
            if (backend.callState === "incoming")
                backend.answer()
            else if (win.onKeypad)
                backend.callEntry()
        }
    }
    Shortcut { sequence: "Ctrl+Return"; enabled: backend.inCall; onActivated: backend.hangUp() }
    Shortcut { sequence: "Escape"; enabled: win.onKeypad; onActivated: backend.clearEntry() }
    Shortcut {
        sequence: "Escape"
        enabled: book.selected && book.showingContact && !viewer.visible && !help.visible
        onActivated: book.backToList()
    }
    Shortcut {
        sequence: "Escape"
        enabled: settings.selected && settings.view !== "" && !viewer.visible && !help.visible
        onActivated: settings.back()
    }
    Shortcut { sequence: "Escape"; enabled: viewer.visible && !backend.inCall && !help.visible; onActivated: recordings.back() }
    readonly property bool onPlayer: viewer.player && !backend.inCall && !help.visible
    Shortcut { sequence: "Space"; enabled: win.onPlayer; onActivated: recordings.playOrPause() }
    Shortcut { sequence: "Left"; enabled: win.onPlayer; onActivated: recordings.seek(recordings.position - 10) }
    Shortcut { sequence: "Right"; enabled: win.onPlayer; onActivated: recordings.seek(recordings.position + 10) }
    Shortcut { sequence: "R"; enabled: callScreen.recordable && !help.visible; onActivated: callScreen.record() }
    Shortcut { sequence: "Tab"; enabled: !backend.inCall && !help.visible; onActivated: win.tab = (win.tab + 1) % pages.count }
    Shortcut { sequence: "Shift+Tab"; enabled: !backend.inCall && !help.visible; onActivated: win.tab = (win.tab + pages.count - 1) % pages.count }
    Shortcut { sequence: "?"; enabled: !book.typing && !settings.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !backend.inCall && !book.typing && !settings.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            // Rectangle alone doesn't consume pointer events. Keep taps,
            // focus and key activation out of all the covered pages.
            enabled: !backend.inCall
            spacing: 0

            StackLayout {
                id: pages
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.tab

                // ---------------------------------------------------- the log
                Item {
                    objectName: "recentsPage"
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0
                        PageHeader {
                            unit: win.u
                            title: qsTr("Recents")
                            Repeater {
                                model: recordings.available || recordings.all.count > 0 ? [qsTr("All"), qsTr("Recordings")] : []
                                delegate: AbstractButton {
                                    id: filter
                                    required property string modelData
                                    required property int index
                                    readonly property bool chosen: win.onlyRecordings === (index === 1)
                                    objectName: index ? "onlyRecordings" : "allCalls"
                                    implicitWidth: filterText.implicitWidth + 28 * win.u
                                    implicitHeight: 48 * win.u
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: modelData
                                    Accessible.role: Accessible.RadioButton
                                    Accessible.checked: chosen
                                    onClicked: win.onlyRecordings = index === 1
                                    background: Item {
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: parent.width - 4 * win.u
                                            height: 34 * win.u
                                            radius: height / 2
                                            color: filter.chosen ? Qt.alpha(theme.accent, 0.2)
                                                 : filter.down ? Qt.alpha(theme.foreground, 0.12) : "transparent"
                                        }
                                    }
                                    contentItem: Label {
                                        id: filterText
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        text: filter.modelData
                                        color: filter.chosen ? theme.accent : win.secondary
                                        font.pixelSize: Math.round(14 * win.u)
                                    }
                                }
                            }
                        }
                        ListView {
                            id: recents
                            objectName: "recents"
                            visible: !win.onlyRecordings
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: backend.recents
                            delegate: RecentRow {
                                unit: win.u
                                when: win.when(started, translator.language)
                                duration: win.duration(seconds, translator.language)
                                onClicked: backend.call(peer)
                                onAddContact: backend.addContact(peer)
                                onOpenRecordings: recordings.showCall(callId)
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: recents.count === 0
                                text: qsTr("No calls yet")
                                color: win.secondary
                                font.pixelSize: Math.round(16 * win.u)
                            }
                        }
                        ListView {
                            id: recordingList
                            objectName: "recordings"
                            visible: win.onlyRecordings
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: recordings.all
                            delegate: RecordingRow {
                                unit: win.u
                                when: win.when(started, translator.language)
                                onClicked: recordings.open(recordingId)
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: recordingList.count === 0
                                text: qsTr("No recordings yet")
                                color: win.secondary
                                font.pixelSize: Math.round(16 * win.u)
                            }
                        }
                    }
                }

                ContactsPage {
                    id: book
                    objectName: "contactsPage"
                    unit: win.u
                    selected: win.tab === win.contactsTab && !backend.inCall
                }

                // ------------------------------------------------- the keypad
                Item {
                    id: dialer
                    objectName: "keypadPage"
                    readonly property bool split: width >= 420 && width > height
                    readonly property real infoWidth: split ? Math.round(width * 0.48) : width
                    readonly property real buttonSize: split
                        ? Math.min(64 * win.u, Math.max(52, height * 0.22))
                        : Math.min(78 * win.u, Math.max(52, height * 0.135))
                    readonly property real gap: Math.max(5, Math.min(22 * win.u, height * 0.026))
                    readonly property real keySpace: height - (split ? 2 * gap : number.height + buttonSize + 4 * gap)

                    Column {
                        id: number
                        width: dialer.infoWidth
                        y: dialer.split ? (parent.height - height - dialer.buttonSize - dialer.gap) / 2
                           : (parent.height - height - keys.height - dialer.buttonSize - 2 * dialer.gap) / 2
                        Label {
                            objectName: "entry"
                            width: parent.width
                            height: Math.min(62 * win.u, dialer.height * (dialer.split ? 0.26 : 0.13))
                            leftPadding: 12 * win.u
                            rightPadding: leftPadding
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: backend.entry
                            elide: Text.ElideLeft
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: Math.round(16 * win.u)
                            font.pixelSize: Math.round(38 * win.u)
                        }
                        Label {
                            width: parent.width
                            leftPadding: 8 * win.u
                            rightPadding: leftPadding
                            horizontalAlignment: Text.AlignHCenter
                            visible: backend.isEmergency(backend.entry)
                            text: qsTr("Emergency calls aren't supported yet")
                            wrapMode: Text.Wrap
                            color: theme.colors.red || "#e06c75"
                            font.pixelSize: Math.round(14 * win.u)
                        }
                    }

                    Keypad {
                        id: keys
                        objectName: "dialPad"
                        compact: dialer.split
                        unit: Math.max(0.32, Math.min(win.u, dialer.keySpace / 362,
                              ((dialer.split ? dialer.width - dialer.infoWidth : dialer.width) - 16) / 296))
                        x: (dialer.width + (dialer.split ? dialer.infoWidth : 0) - width) / 2
                        y: dialer.split ? (dialer.height - height) / 2 : number.y + number.height + dialer.gap
                        onKey: (key) => backend.press(key)
                    }

                    Item {
                        width: dialer.infoWidth
                        height: dialer.buttonSize
                        y: (dialer.split ? number.y + number.height : keys.y + keys.height) + dialer.gap
                        GlyphButton {
                            objectName: "callButton"
                            anchors.centerIn: parent
                            unit: dialer.buttonSize / 48
                            glyph: "\u{F03F2}" // md-phone
                            glyphColor: theme.background
                            enabled: backend.entry !== "" && backend.agentAvailable && !backend.radio.blocked
                            background: Rectangle { radius: width / 2; color: win.green }
                            onClicked: backend.callEntry()
                        }
                        GlyphButton {
                            objectName: "backspaceButton"
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.horizontalCenterOffset: Math.min(120 * win.u, (parent.width - width) / 2 - 8)
                            visible: backend.entry !== ""
                            unit: win.u
                            glyph: win.rightToLeft ? "\u{F006E}" : "\u{F0B5C}" // md-backspace(_outline)
                            glyphColor: win.secondary
                            onClicked: backend.backspace()
                            onPressAndHold: backend.clearEntry()
                        }
                    }
                }

                SettingsPage {
                    id: settings
                    objectName: "settingsPage"
                    unit: win.u
                    selected: win.tab === win.settingsTab && !backend.inCall
                }
            }

            // Covers the pages, not the tabs: it takes no room in the column.
            Item {
                Layout.preferredHeight: 0
                Layout.fillWidth: true
                z: 1
                RecordingView {
                    id: viewer
                    objectName: "recordingView"
                    anchors.bottom: parent.top
                    width: pages.width
                    height: pages.height
                    unit: win.u
                    when: win.when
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
                    text: qsTr("The phone agent is not running: calls can't be made or answered.")
                    font.pixelSize: Math.round(14 * win.u)
                }
            }

            // The tabs, at the bottom where a thumb reaches them.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Qt.alpha(theme.foreground, 0.12)
            }
            Item {
                id: tabStrip
                Layout.fillWidth: true
                Layout.preferredHeight: Math.round((win.shortWindow ? 54 : 68) * win.u)

                // Give each tab its share before fitting the label. A RowLayout
                // can otherwise keep measuring its own labels at 414 px.
                function edge(index) { return Math.round(width * index / tabs.model.length) }

                Repeater {
                    id: tabs
                    model: [
                        { glyph: "\u{F02DA}", label: qsTr("Recents"), name: "recentsTab" }, // md-history
                        { glyph: "\u{F06CB}", label: qsTr("Contacts"), name: "contactsTab" }, // md-contacts
                        { glyph: "\u{F061C}", label: qsTr("Keypad"), name: "keypadTab" },   // md-dialpad
                        { glyph: "\u{F0493}", label: qsTr("Settings"), name: "settingsTab" } // md-cog
                    ]
                    delegate: AbstractButton {
                        id: tabButton
                        required property var modelData
                        required property int index
                        objectName: modelData.name
                        Accessible.name: modelData.label
                        Accessible.role: Accessible.PageTab
                        Accessible.selected: win.tab === index
                        x: tabStrip.edge(index)
                        width: tabStrip.edge(index + 1) - x
                        height: tabStrip.height
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            if (index === win.contactsTab && book.selected)
                                book.backToList()
                            if (index === win.settingsTab && settings.selected)
                                settings.open("")
                            recordings.close()
                            win.tab = index
                        }
                        readonly property color tint: win.tab === index ? theme.accent : win.secondary
                        contentItem: Column {
                            topPadding: (win.shortWindow ? 2 : 8) * win.u
                            spacing: 2 * win.u
                            GlyphLabel {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: tabButton.modelData.glyph
                                color: tabButton.tint
                                font.pixelSize: Math.round(26 * win.u)
                            }
                            // A long word gets smaller on a narrow screen.
                            Label {
                                width: parent.width
                                leftPadding: 2 * win.u
                                rightPadding: leftPadding
                                horizontalAlignment: Text.AlignHCenter
                                text: tabButton.modelData.label
                                color: tabButton.tint
                                font.pixelSize: Math.round(13 * win.u)
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: Math.round(9 * win.u)
                                elide: Text.ElideRight
                            }
                        }
                        background: Item {}
                    }
                }
            }
        }

        CallScreen {
            id: callScreen
            objectName: "callScreen"
            anchors.fill: parent
            visible: backend.inCall
            unit: win.u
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

    // Held to the ear: a black cover takes every touch until the phone is
    // moved away, so a cheek can't hang up or press a key. On the speaker the
    // phone isn't at the ear, and an incoming call must stay answerable.
    readonly property bool atEar: proximity.covered
    Binding {
        target: proximity
        property: "watching"
        value: ["dialing", "alerting", "connecting", "active"].includes(backend.callState) && !backend.speaker
    }
    onAtEarChanged: if (atEar) help.close()
    Popup {
        objectName: "earCover"
        visible: win.atEar
        parent: Overlay.overlay
        width: win.width
        height: win.height
        padding: 0
        margins: 0
        modal: true
        dim: false
        closePolicy: Popup.NoAutoClose
        enter: null
        exit: null
        background: Rectangle { color: "black" }
        contentItem: MouseArea {
            hoverEnabled: true
            cursorShape: Qt.BlankCursor
            onWheel: (wheel) => wheel.accepted = true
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
                        { keys: "0-9 * #", action: qsTr("Type a number, or send a tone during a call") },
                        { keys: "Enter", action: qsTr("Call, or answer an incoming call") },
                        { keys: "Ctrl+Enter", action: qsTr("Hang up, or decline") },
                        { keys: "Backspace", action: qsTr("Delete the last digit") },
                        { keys: "Esc", action: qsTr("Clear the number") },
                        { keys: "R", action: qsTr("Record the call, or stop") },
                        { keys: "Tab", action: qsTr("Switch tabs") },
                        { keys: "?", action: qsTr("Show or hide the shortcuts") },
                        { keys: "Q", action: qsTr("Quit") }
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10 * win.u
                        Label {
                            Layout.preferredWidth: 100 * win.u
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
