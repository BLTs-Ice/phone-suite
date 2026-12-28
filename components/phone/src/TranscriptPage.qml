pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "clock.js" as Clock

Item {
    id: page
    objectName: "transcriptPage"

    required property real unit
    signal back()
    readonly property var job: recordings.transcript
    readonly property var models: recordings.models
    readonly property string other: recordings.current.contactName || qsTr("Other person")
    readonly property bool reply: job.replyFrom !== ""
    readonly property bool direct: job.agent === "opencode"
    readonly property var names: ({ claude: "Claude", codex: "Codex", grok: "Grok", opencode: "OpenCode" })
    readonly property bool saved: job.entries.length > 0
    readonly property bool waiting: job.busy && !job.running
    readonly property var languages: [{ code: "auto", name: qsTr("Automatic") }].concat(translator.languages)
    property bool choosing: false
    Component.onCompleted: job.refreshAgent()
    Component.onDestruction: if (job) job.dismiss()
    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive)
                page.job.refreshAgent()
        }
    }

    function goBack() {
        if (choosing)
            choosing = false
        else
            back()
    }

    function message(code) {
        switch (code) {
        case "empty": return qsTr("No speech detected.")
        case "audio": return qsTr("A stereo call recording is required.")
        case "model": return qsTr("Delete the model and download it again.")
        case "storage": return qsTr("Could not change the files on this phone.")
        case "call": return qsTr("There is a call. Try again after it.")
        case "agent": return qsTr("No usable reply. Check your default agent, account and model in Omarchy.")
        case "long": return qsTr("This recording is too long for the agent. Use a local model.")
        default: return qsTr("Could not transcribe this recording. Close other apps or try a smaller model.")
        }
    }

    component AgentRow: SettingsRow {
        Layout.fillWidth: true
        unit: page.unit
        glyph: "\u{F06A9}"
        title: page.reply ? qsTr("Close agent reply") : page.job.asking ? qsTr("Cancel")
               : qsTr("Default agent")
        detail: page.reply ? "" : page.job.asking ? qsTr("Working…")
                : !page.job.agent ? qsTr("Select Claude, Codex, Grok or OpenCode in Omarchy.")
                : page.direct ? qsTr("OpenCode · Audio with Gemini Flash")
                : !page.saved && !page.models.selected ? qsTr("Download a model")
                : qsTr("%1 · Review Whisper text").arg(page.names[page.job.agent])
        chevron: enabled && !page.reply && !page.job.asking
        enabled: page.reply || page.job.asking || (!page.job.busy && page.job.agent !== "")
        onClicked: {
            if (page.reply) {
                page.job.dismiss()
            } else if (page.job.asking) {
                page.job.cancel()
            } else if (!page.direct && !page.saved && !page.models.selected) {
                page.choosing = true
            } else {
                share.provider = page.job.agent
                share.recording = recordings.current.recordingId
                share.other = page.other
                share.open()
            }
        }
    }

    component Note: Label {
        Layout.fillWidth: true
        Layout.leftMargin: 20 * page.unit
        Layout.rightMargin: 20 * page.unit
        Layout.topMargin: 8 * page.unit
        Layout.bottomMargin: 8 * page.unit
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Qt.alpha(theme.foreground, 0.75)
        font.pixelSize: Math.round(15 * page.unit)
    }

    component Language: RowLayout {
        id: language
        required property string speaker
        readonly property string code: combo.currentValue?.split("-")[0] || "auto"
        Layout.fillWidth: true
        Layout.leftMargin: 20 * page.unit
        Layout.rightMargin: 20 * page.unit
        Label {
            Layout.fillWidth: true
            text: language.speaker
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Math.round(16 * page.unit)
        }
        ComboBox {
            id: combo
            objectName: language.objectName + "Choice"
            Layout.preferredWidth: Math.min(180 * page.unit, page.width * 0.5)
            Accessible.name: language.speaker
            model: page.languages
            textRole: "name"
            valueRole: "code"
        }
    }

    ColumnLayout {
        anchors.fill: parent
        visible: !page.choosing
        spacing: 0
        PageHeader {
            unit: page.unit
            title: qsTr("Transcript")
            showBack: true
            onBack: page.back()
            GlyphButton {
                visible: page.saved
                objectName: "playTranscript"
                Accessible.name: recordings.playing ? qsTr("Pause") : qsTr("Play")
                unit: page.unit
                glyph: recordings.playing ? "\u{F03E4}" : "\u{F040A}"
                onClicked: recordings.playOrPause()
            }
            GlyphButton {
                visible: page.saved
                objectName: "deleteTranscript"
                enabled: !page.reply && !page.job.busy
                Accessible.name: qsTr("Delete transcript")
                unit: page.unit
                glyph: "\u{F01B4}"
                onClicked: confirm.open()
            }
        }
        Note {
            visible: page.job.problem !== "" || (recordings.failed && page.saved)
            text: page.job.problem ? page.message(page.job.problem) : recordings.message
            color: theme.colors.red || "#e06c75"
        }
        Flickable {
            visible: !page.saved
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: setup.implicitHeight
            ColumnLayout {
                id: setup
                width: parent.width
                spacing: 4 * page.unit
                Note {
                    text: page.waiting ? qsTr("Another recording is being transcribed.")
                          : page.job.asking && !page.job.progress ? qsTr("Working…")
                          : page.job.running ? qsTr("Transcribing…") + (page.job.progress ? " " + page.job.progress + "%" : "")
                          : qsTr("Each side is transcribed separately on this phone. Select a language for short replies or let Whisper detect it.")
                }
                ProgressBar {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20 * page.unit
                    Layout.rightMargin: 20 * page.unit
                    visible: page.job.running
                    indeterminate: page.job.running && page.job.progress === 0
                    value: page.job.progress / 100
                }
                SettingsRow {
                    objectName: "chooseSpeechModel"
                    Layout.fillWidth: true
                    unit: page.unit
                    visible: !page.job.busy
                    glyph: "\u{F05CA}"
                    title: qsTr("Speech models")
                    detail: {
                        const active = page.models.selected ? "Whisper " + page.models.selected : ""
                        if (page.models.downloading)
                            return (active ? active + " · " : "") + page.models.downloading + " " + page.models.progress + "%"
                        return active || qsTr("Download a model")
                    }
                    chevron: true
                    onClicked: page.choosing = true
                }
                Language {
                    id: theirs
                    objectName: "otherLanguage"
                    visible: !page.job.busy && page.models.selected !== ""
                    speaker: page.other
                }
                Language {
                    id: mine
                    objectName: "myLanguage"
                    visible: theirs.visible
                    speaker: qsTr("You")
                }
                AbstractButton {
                    id: action
                    objectName: "transcribe"
                    Layout.fillWidth: true
                    Layout.margins: 20 * page.unit
                    visible: page.job.running || (!page.waiting && page.models.selected !== "")
                    focusPolicy: Qt.NoFocus
                    implicitHeight: 52 * page.unit
                    text: page.job.running ? qsTr("Cancel") : qsTr("Transcribe")
                    onClicked: {
                        if (page.job.running)
                            page.job.cancel()
                        else
                            page.job.start(theirs.code, mine.code)
                    }
                    background: Rectangle {
                        radius: Math.max(theme.radius, 4) * page.unit
                        color: Qt.alpha(theme.accent, action.down ? 0.8 : 1)
                    }
                    contentItem: Label {
                        text: action.text
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: Math.round(17 * page.unit)
                        font.bold: true
                        color: theme.accentForeground
                    }
                }
                AgentRow {
                    objectName: "askAgent"
                    visible: !page.job.busy
                }
            }
        }
        AgentRow {
            objectName: "reviewTranscript"
            visible: page.saved && (page.job.agent !== "" || page.reply || page.job.asking)
        }
        Note {
            visible: page.saved
            text: (page.reply ? page.names[page.job.replyFrom] : "Whisper " + page.job.model)
                  + " · " + qsTr("Tap a line to listen.")
        }
        ListView {
            id: turns
            objectName: "transcriptLines"
            visible: page.saved
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.job.entries
            delegate: AbstractButton {
                id: line
                required property int index
                required property var modelData
                readonly property bool mine: modelData.side === "me"
                readonly property bool current: recordings.position * 1000 >= modelData.start
                                             && recordings.position * 1000 < modelData.end
                objectName: "transcriptLine-" + index
                width: turns.width
                implicitHeight: contents.implicitHeight + 24 * page.unit
                focusPolicy: Qt.NoFocus
                Accessible.name: speaker.text + " " + time.text + " " + words.text
                onClicked: {
                    recordings.seek(modelData.start / 1000)
                    if (!recordings.playing)
                        recordings.playOrPause()
                }
                background: Rectangle {
                    color: line.down || line.current ? Qt.alpha(theme.accent, 0.12) : "transparent"
                }
                contentItem: ColumnLayout {
                    id: contents
                    spacing: 4 * page.unit
                    RowLayout {
                        Layout.leftMargin: 20 * page.unit
                        Layout.rightMargin: 20 * page.unit
                        Label {
                            id: speaker
                            Layout.fillWidth: true
                            text: line.mine ? qsTr("You") : page.other
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: Math.round(15 * page.unit)
                            font.bold: true
                            color: line.mine ? theme.accent : theme.foreground
                        }
                        Label {
                            id: time
                            text: line.modelData.language.toUpperCase() + "  ·  " + Clock.text(line.modelData.start / 1000)
                            textFormat: Text.PlainText
                            font.pixelSize: Math.round(13 * page.unit)
                            color: Qt.alpha(theme.foreground, 0.65)
                        }
                    }
                    Label {
                        id: words
                        Layout.leftMargin: 20 * page.unit
                        Layout.rightMargin: 20 * page.unit
                        Layout.fillWidth: true
                        text: line.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: Math.round(17 * page.unit)
                    }
                }
            }
        }
    }
    Loader {
        anchors.fill: parent
        active: page.choosing
        sourceComponent: SpeechModelsPage {
            unit: page.unit
            onBack: page.goBack()
        }
    }
    AskPopup {
        id: share
        objectName: "confirmAgent"
        property string provider: ""
        property string other: ""
        property var recording
        unit: page.unit
        title: qsTr("Send to %1?").arg(page.names[provider] || "")
        text: provider === "opencode"
              ? qsTr("Send both audio channels and the contact name to Google Gemini Flash via OpenCode? The agent and provider may retain data. Phone only displays the reply here.")
              : qsTr("Whisper runs locally. Only its text, times and the contact name will go to the agent. The provider may keep this data. Phone only displays the reply here.")
        action: qsTr("Send")
        onAccepted: {
            if (recording === recordings.current.recordingId && other === page.other)
                page.job.ask(provider, other, qsTr("You"), theirs.code, mine.code)
        }
    }
    AskPopup {
        id: confirm
        objectName: "confirmDeleteTranscript"
        unit: page.unit
        title: qsTr("Delete transcript")
        text: qsTr("The recording will be kept.")
        action: qsTr("Delete")
        dangerous: true
        onAccepted: page.job.remove()
    }
}
