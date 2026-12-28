pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What a person can set for calls: the ringtone, recording, the SIM's PIN, the
// language and updates. Each opens on a page of its own.
Item {
    id: page

    required property real unit
    required property bool selected
    // "", "ringtone", "sounds", "recording", "transcripts", "people", "sim", "language" or "update".
    property string view: ""
    readonly property bool typing: people.item?.typing ?? false
    enabled: selected

    function open(name) {
        ringtones.stop()
        if (name === "sounds")
            ringtones.search()
        view = name
        if (name === "sim")
            sim.open()
        else if (name === "update")
            updates.open()
    }
    function back() { open(view === "sounds" ? "ringtone" : view === "people" ? "recording" : "") }

    // Leaving the page also ends what it was doing: a tone that plays, and a
    // code that is half typed.
    onSelectedChanged: if (!selected) {
        ringtones.stop()
        if (view === "sim" && sim.phase !== "result")
            view = ""
    }
    Binding { target: sim; property: "watching"; value: page.selected }

    Flickable {
        anchors.fill: parent
        visible: page.view === ""
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: rows.implicitHeight
        ColumnLayout {
            id: rows
            width: page.width
            spacing: 0

            PageHeader {
                unit: page.unit
                title: qsTr("Settings")
            }
            SettingsRow {
                objectName: "ringtoneRow"
                Layout.fillWidth: true
                unit: page.unit
                glyph: "\u{F009E}" // md-bell_ring
                title: qsTr("Ringtone")
                detail: ringtones.currentName
                chevron: true
                onClicked: page.open("ringtone")
            }
            SettingsRow {
                objectName: "recordingRow"
                Layout.fillWidth: true
                unit: page.unit
                glyph: "\u{F0EC3}" // md-record_circle_outline
                title: qsTr("Call recording")
                detail: !recordings.available ? qsTr("Not available on this phone")
                        : recordings.automatic === "all" ? qsTr("All calls")
                        : recordings.automatic === "only" ? qsTr("Only people I choose")
                        : recordings.automatic === "except" ? qsTr("Everyone except people I choose") : qsTr("Off")
                enabled: recordings.available
                chevron: enabled
                onClicked: page.open("recording")
            }
            SettingsRow {
                objectName: "transcriptRow"
                Layout.fillWidth: true
                visible: recordings.transcript.available
                unit: page.unit
                glyph: "\u{F09ED}" // md-text_box_outline
                title: qsTr("Transcripts")
                detail: recordings.models.downloading ? qsTr("Downloading…") + " " + recordings.models.progress + "%"
                        : recordings.models.selected ? "Whisper " + recordings.models.selected : qsTr("Speech models")
                chevron: true
                onClicked: page.open("transcripts")
            }
            SettingsRow {
                objectName: "simRow"
                Layout.fillWidth: true
                unit: page.unit
                glyph: "\u{F04A7}" // md-sim
                title: qsTr("SIM security")
                detail: {
                    const language = translator.language
                    if (sim.lock === "pin")
                        return qsTr("SIM PIN required")
                    if (sim.lock === "puk")
                        return qsTr("SIM PUK required")
                    if (sim.available && !sim.ready)
                        return qsTr("Not available during a call or while the modem is busy")
                    if (sim.available)
                        return sim.enabled ? qsTr("PIN required when the SIM starts") : qsTr("PIN protection is off")
                    return backend.radio.warning || qsTr("Not available with this SIM or modem")
                }
                enabled: sim.available && sim.ready
                chevron: enabled
                onClicked: page.open("sim")
            }
            SettingsRow {
                objectName: "languageRow"
                Layout.fillWidth: true
                unit: page.unit
                glyph: "\u{F05CA}" // md-translate
                title: qsTr("Language")
                detail: translator.choice ? translator.nameOf(translator.choice) : qsTr("Same as Omarchy A")
                chevron: true
                onClicked: page.open("language")
            }
            SettingsRow {
                objectName: "updateRow"
                Layout.fillWidth: true
                visible: updates.available
                unit: page.unit
                glyph: "\u{F06B0}" // md-update
                title: qsTr("Update")
                detail: updates.phase === "available" ? qsTr("Version %1 is available").arg(updates.newest)
                        : updates.phase === "downloading" || updates.phase === "installing" ? qsTr("Installing…")
                        : "Phone Suite " + updates.installed
                chevron: true
                onClicked: page.open("update")
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: page.view === "ringtone"
        sourceComponent: RingtonePage {
            unit: page.unit
            onBack: page.back()
            onAdd: page.open("sounds")
        }
    }
    Loader {
        anchors.fill: parent
        active: page.view === "sounds"
        sourceComponent: SoundPage {
            unit: page.unit
            onBack: page.back()
            // First the page, then the tone: changing the page stops one.
            onChosen: (path) => {
                page.open("ringtone")
                ringtones.add(path)
            }
        }
    }
    Loader {
        anchors.fill: parent
        active: page.view === "language"
        sourceComponent: LanguagePage {
            unit: page.unit
            onBack: page.back()
        }
    }
    Loader {
        anchors.fill: parent
        active: page.view === "update"
        sourceComponent: UpdatePage {
            unit: page.unit
            onBack: page.back()
        }
    }
    Loader {
        anchors.fill: parent
        active: page.view === "recording"
        sourceComponent: RecordingPage {
            unit: page.unit
            onBack: page.back()
            onPeople: page.open("people")
        }
    }
    Loader {
        anchors.fill: parent
        active: page.view === "transcripts"
        sourceComponent: SpeechModelsPage {
            unit: page.unit
            onBack: page.back()
        }
    }
    Loader {
        id: people
        anchors.fill: parent
        active: page.view === "people"
        sourceComponent: PeoplePage {
            unit: page.unit
            onBack: page.back()
        }
    }
    Loader {
        anchors.fill: parent
        active: page.view === "sim"
        focus: active
        sourceComponent: SimPage {
            unit: page.unit
            onBack: page.back()
        }
        onLoaded: item.forceActiveFocus()
    }
}
