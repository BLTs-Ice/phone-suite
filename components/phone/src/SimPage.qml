pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The SIM's PIN. The page shows how many digits are typed, never which: they
// stay in SimSecurity.
FocusScope {
    id: page
    objectName: "simPage"

    required property real unit
    signal back()

    // language is an argument so these are evaluated again when it changes.
    function actionText(action, language) {
        switch (action) {
        case "unlock": return qsTr("Enter SIM PIN")
        case "unblock": return qsTr("Unlock with PUK")
        case "enable": return qsTr("Enable SIM PIN")
        case "disable": return qsTr("Disable SIM PIN")
        case "change": return qsTr("Change SIM PIN")
        }
        return qsTr("SIM security")
    }
    function fieldText(field, language) {
        switch (field) {
        case "puk": return qsTr("PUK from your carrier (8 digits)")
        case "new": return qsTr("New PIN (4–8 digits)")
        case "repeat": return qsTr("Repeat the new PIN")
        }
        return qsTr("Current PIN (4–8 digits)")
    }
    function resultText(result, language) {
        switch (result) {
        case "done": return qsTr("SIM security updated")
        case "pending": return qsTr("Code accepted. Wait for the SIM to update.")
        case "uncertain": return qsTr("Could not confirm the result. Check the SIM and attempts before trying again.")
        case "mismatch": return qsTr("New PINs do not match. Nothing was sent.")
        case "stale": return qsTr("SIM state changed or request expired. Reopen SIM security.")
        }
        return qsTr("Could not verify the SIM or attempts left. No code was sent.")
    }
    readonly property bool typing: sim.phase === "entry"
    // Smaller keys in a short window, down to a finger's size.
    readonly property real keySize: Math.max(48 * unit, Math.min(72 * unit, (height - 190 * unit) / 4 - 10 * unit))

    Keys.onPressed: (event) => {
        if (!event.isAutoRepeat && typing) {
            if (event.key === Qt.Key_Backspace)
                sim.erase()
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                sim.proceed()
            else if (/^[0-9]$/.test(event.text))
                sim.press(event.text)
            else
                return
        }
        event.accepted = typing
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: page.actionText(sim.action, translator.language)
            showBack: true
            onBack: page.back()
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: body.implicitHeight
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: body
                width: parent.width
                spacing: 0

                Label {
                    objectName: "simMessage"
                    Layout.fillWidth: true
                    Layout.leftMargin: 20 * page.unit
                    Layout.rightMargin: 20 * page.unit
                    Layout.bottomMargin: 12 * page.unit
                    horizontalAlignment: page.typing ? Text.AlignHCenter : Text.AlignLeft
                    wrapMode: Text.Wrap
                    text: {
                        const language = translator.language
                        switch (sim.phase) {
                        case "menu": return sim.enabled ? qsTr("PIN required when the SIM starts") : qsTr("PIN protection is off")
                        case "entry": return qsTr("Attempts remaining %1").arg(sim.attempts)
                        case "result": return page.resultText(sim.result, language)
                        }
                        return qsTr("Checking SIM…")
                    }
                    color: page.typing && sim.attempts === 1 ? (theme.colors.red || "#e06c75") : theme.foreground
                    font.pixelSize: Math.round(16 * page.unit)
                }

                Repeater {
                    model: sim.phase !== "menu" || sim.lock !== "ready" ? [] : sim.enabled ? ["change", "disable"] : ["enable"]
                    delegate: SettingsRow {
                        required property string modelData
                        objectName: "sim-" + modelData
                        Layout.fillWidth: true
                        unit: page.unit
                        enabled: sim.available && sim.ready
                        // md-lock_reset, md-lock_open_variant, md-lock
                        glyph: modelData === "change" ? "\u{F0773}" : modelData === "disable" ? "\u{F0FC6}" : "\u{F033E}"
                        title: page.actionText(modelData, translator.language)
                        chevron: true
                        onClicked: sim.begin(modelData)
                    }
                }

                ColumnLayout {
                    visible: page.typing
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    spacing: 0
                    Label {
                        objectName: "simField"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: page.fieldText(sim.field, translator.language)
                        color: Qt.alpha(theme.foreground, 0.65)
                        font.pixelSize: Math.round(14 * page.unit)
                    }
                    Label {
                        objectName: "simDots"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 56 * page.unit
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: "●".repeat(sim.digits)
                        font.pixelSize: Math.round(24 * page.unit)
                        font.letterSpacing: 6 * page.unit
                    }
                    Grid {
                        Layout.alignment: Qt.AlignHCenter
                        columns: 3
                        columnSpacing: 28 * page.unit
                        rowSpacing: 10 * page.unit
                        Repeater {
                            model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "erase", "0", "next"]
                            delegate: AbstractButton {
                                id: key
                                required property string modelData
                                readonly property bool digit: modelData.length === 1
                                objectName: "simKey-" + modelData
                                implicitWidth: page.keySize
                                implicitHeight: page.keySize
                                focusPolicy: Qt.NoFocus
                                enabled: digit || (modelData === "erase" ? sim.digits > 0 : sim.complete)
                                opacity: enabled ? 1 : 0.35
                                Accessible.name: digit ? modelData : modelData === "erase" ? qsTr("Erase digit")
                                               : sim.last ? qsTr("Confirm") : qsTr("Next")
                                onClicked: digit ? sim.press(modelData) : modelData === "erase" ? sim.erase() : sim.proceed()
                                background: Rectangle {
                                    radius: width / 2
                                    color: key.modelData === "next" ? theme.accent
                                         : key.digit ? Qt.alpha(theme.foreground, key.down ? 0.22 : 0.08)
                                         : key.down ? Qt.alpha(theme.foreground, 0.16) : "transparent"
                                }
                                contentItem: Item {
                                    Label {
                                        visible: key.digit
                                        anchors.centerIn: parent
                                        text: key.digit ? key.modelData : ""
                                        font.pixelSize: Math.round(30 * page.unit)
                                    }
                                    GlyphLabel {
                                        visible: !key.digit
                                        anchors.centerIn: parent
                                        // md-backspace_outline, md-check, md-arrow_right
                                        text: key.modelData === "erase" ? "\u{F0B5C}" : sim.last ? "\u{F012C}" : "\u{F0054}"
                                        color: key.modelData === "next" ? theme.accentForeground : theme.foreground
                                        font.pixelSize: Math.round(26 * page.unit)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
