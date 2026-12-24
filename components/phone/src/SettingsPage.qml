pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What a person can set for calls: the ringtone and the SIM's PIN. Each opens
// on a page of its own.
Item {
    id: page

    required property real unit
    required property bool selected
    // "", "ringtone", "sounds" or "sim".
    property string view: ""
    enabled: selected

    function open(name) {
        ringtones.stop()
        if (name === "sounds")
            ringtones.search()
        view = name
        if (name === "sim")
            sim.open()
    }
    function back() { open(view === "sounds" ? "ringtone" : "") }

    // Leaving the page also ends what it was doing: a tone that plays, and a
    // code that is half typed.
    onSelectedChanged: if (!selected) {
        ringtones.stop()
        if (view === "sim" && sim.phase !== "result")
            view = ""
    }
    Binding { target: sim; property: "watching"; value: page.selected }

    ColumnLayout {
        anchors.fill: parent
        visible: page.view === ""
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
        Item { Layout.fillHeight: true }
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
        active: page.view === "sim"
        focus: active
        sourceComponent: SimPage {
            unit: page.unit
            onBack: page.back()
        }
        onLoaded: item.forceActiveFocus()
    }
}
