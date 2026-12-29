import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "clock.js" as Clock

// The call in progress, over everything else: who, how far it got or how
// long it has lasted, and the buttons for that moment. An incoming call
// offers Decline and Answer. Only answered calls expose media controls.
Rectangle {
    id: screen

    required property real unit
    property bool keypadShown: false

    readonly property string state_: backend.callState
    readonly property bool incoming: state_ === "incoming"
    readonly property bool active: state_ === "active"
    readonly property bool ended: state_ === "ended"
    readonly property color red: theme.colors.red || "#e06c75"
    readonly property color green: theme.colors.green || "#98c379"
    readonly property bool compact: height < 640 * unit
    readonly property bool landscape: width >= 420 && width > height
    readonly property bool sidePad: landscape && keypadShown
    readonly property real padWidth: sidePad ? Math.min(width * 0.44, 382 * unit) : 0
    readonly property real controlsWidth: width - padWidth
    readonly property bool tight: (height < 720 * unit && keypadShown) || (landscape && (active || recordable))
    readonly property bool shortWindow: height < 350
    property double now: Date.now()

    // A recording can be asked for before the other side answers.
    readonly property bool recordable: recordings.available && ["dialing", "alerting", "connecting", "active", "held"].includes(state_)
    function record() {
        if (recordings.callState === "" && !recordings.noticed)
            notice.open()
        else
            recordings.toggle()
    }
    RecordingNotice {
        id: notice
        unit: screen.unit
        onAccepted: {
            recordings.acceptNotice()
            if (screen.recordable && recordings.callState === "")
                recordings.toggle()
        }
    }
    onRecordableChanged: if (!recordable) notice.close()

    color: theme.background

    component CallAction: ColumnLayout {
        id: cell
        required property string title
        required property string icon
        required property string controlName
        property string description: title
        property color selectedColor: theme.foreground
        // A label with room for two lines keeps it, so nothing moves when the text changes.
        property int lines: 1
        required property bool selected
        signal tapped()

        Layout.preferredWidth: Math.min(112 * screen.unit, (screen.controlsWidth - 12) / (recordings.available ? 4 : 3))
        Layout.fillHeight: false
        Layout.alignment: Qt.AlignTop
        spacing: (screen.tight ? 3 : 7) * screen.unit
        GlyphButton {
            id: control
            objectName: cell.controlName
            Layout.alignment: Qt.AlignHCenter
            unit: screen.unit * (screen.tight ? 1.05 : 1.35)
            glyph: cell.icon
            glyphColor: cell.selected ? theme.background : theme.foreground
            Accessible.name: cell.description
            Accessible.checkable: true
            Accessible.checked: cell.selected
            onClicked: cell.tapped()
            background: Rectangle {
                radius: width / 2
                color: cell.selected ? cell.selectedColor
                        : Qt.alpha(theme.foreground, control.down ? 0.22 : 0.10)
                opacity: control.down && cell.selected ? 0.72 : 1
            }
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            Layout.preferredHeight: cell.lines > 1 ? Math.round(33 * screen.unit) : implicitHeight
            fontSizeMode: cell.lines > 1 ? Text.Fit : Text.HorizontalFit
            wrapMode: cell.lines > 1 ? Text.WordWrap : Text.NoWrap
            maximumLineCount: cell.lines
            minimumPixelSize: Math.round(9 * screen.unit)
            elide: cell.lines > 1 ? Text.ElideNone : Text.ElideRight
            text: cell.title
            opacity: cell.enabled ? 1 : 0.5
            font.pixelSize: Math.round(13 * screen.unit)
            Accessible.ignored: true
            TapHandler { onTapped: cell.tapped() }
        }
    }

    onActiveChanged: if (!active) keypadShown = false

    // The duration ticks only while a call is connected and on screen.
    Timer {
        running: screen.visible && (screen.active || recordings.callState === "recording")
        interval: 1000
        repeat: true
        triggeredOnStart: true
        onTriggered: screen.now = Date.now()
    }

    Connections {
        target: recordings
        function onCallChanged() { screen.now = Date.now() }
    }

    function status() {
        switch (state_) {
        case "dialing": return qsTr("Calling…")
        case "alerting": return qsTr("Ringing…")
        case "incoming": return qsTr("Incoming call")
        case "connecting": return qsTr("Connecting…")
        case "active": {
            const time = backend.callSince > 0 ? Clock.text((now - backend.callSince) / 1000) : ""
            const access = backend.radio.activeCall === backend.callId ? backend.radio.access : ""
            const label = access === "wificalling" ? qsTr("Wi-Fi Calling") : access === "volte" ? "VoLTE" : ""
            return label ? label + " · " + time : time
        }
        case "held": return qsTr("On hold")
        case "ending": return qsTr("Ending…")
        case "ended": return qsTr("Call ended")
        }
        return ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.rightMargin: screen.padWidth
        anchors.topMargin: (screen.shortWindow ? 4 : screen.tight ? 6 : screen.keypadShown || screen.compact ? 18 : 48) * screen.unit
        anchors.bottomMargin: (screen.shortWindow ? 4 : screen.tight ? 6 : screen.compact ? 18 : 40) * screen.unit
        spacing: 0

        Label {
            objectName: "callStatus"
            Layout.alignment: Qt.AlignHCenter
            text: screen.status()
            font.pixelSize: Math.round(18 * screen.unit)
            color: screen.ended ? screen.red : Qt.alpha(theme.foreground, 0.65)
        }
        Avatar {
            objectName: "callAvatar"
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: (screen.compact ? 12 : 28) * screen.unit
            visible: !screen.keypadShown && !screen.tight && (!screen.shortWindow || (screen.incoming && screen.height >= 290))
            unit: screen.unit * (screen.compact ? 1.65 : 2.2)
            name: backend.callName
            photo: backend.callPhoto
        }
        Label {
            objectName: "callName"
            Layout.fillWidth: true
            Layout.topMargin: (screen.tight || screen.keypadShown ? 4 : screen.shortWindow ? 10 : 20) * screen.unit
            Layout.leftMargin: 24 * screen.unit
            Layout.rightMargin: 24 * screen.unit
            horizontalAlignment: Text.AlignHCenter
            text: backend.callName
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            font.pixelSize: Math.round((screen.tight ? 18 : screen.keypadShown ? 22 : 30) * screen.unit)
        }
        // An answered call can precede the first modem audio frames.
        Label {
            id: audioStatus
            objectName: "audioStatus"
            property bool timedOut: false
            Timer {
                interval: 3500
                running: screen.active && !backend.voiceActive
                onRunningChanged: if (running) audioStatus.timedOut = false
                onTriggered: audioStatus.timedOut = true
            }
            Layout.fillWidth: true
            Layout.topMargin: (screen.tight || screen.keypadShown ? 3 : 12) * screen.unit
            Layout.leftMargin: (screen.sidePad ? 4 : 32) * screen.unit
            Layout.rightMargin: Layout.leftMargin
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: Math.round(10 * screen.unit)
            maximumLineCount: screen.shortWindow ? 1 : 2
            elide: Text.ElideRight
            visible: screen.active
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            readonly property string route: backend.speaker ? qsTr("Speaker") : qsTr("Earpiece")
            text: !backend.voiceActive ? (timedOut ? qsTr("Call audio unavailable") : qsTr("Connecting audio…"))
                  : backend.muted ? route + "  ·  " + qsTr("Microphone off") : route
            font.pixelSize: Math.round(14 * screen.unit)
            color: backend.muted ? screen.red : Qt.alpha(theme.foreground, 0.70)
        }
        Row {
            objectName: "recordingStatus"
            readonly property string text: recordingText.text
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: false
            Layout.topMargin: (screen.tight || screen.keypadShown ? 3 : 10) * screen.unit
            visible: screen.recordable && recordings.callState !== ""
            spacing: 8 * screen.unit
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: recordings.callState === "recording"
                width: 10 * screen.unit
                height: width
                radius: width / 2
                color: screen.red
            }
            Label {
                id: recordingText
                width: Math.min(implicitWidth, screen.controlsWidth - 36 * screen.unit)
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Math.round(10 * screen.unit)
                elide: Text.ElideRight
                text: {
                    switch (recordings.callState) {
                    case "armed": return qsTr("Records when the call is answered")
                    case "starting": return qsTr("Starting to record…")
                    case "paused": return qsTr("Recording paused") + " · " + Clock.text(recordings.callSeconds)
                    case "recording": return qsTr("Recording") + " · " + Clock.text((screen.now - recordings.callSince) / 1000)
                    }
                    return ""
                }
                color: recordings.callState === "recording" ? screen.red : Qt.alpha(theme.foreground, 0.70)
                font.pixelSize: Math.round(14 * screen.unit)
            }
        }

        Item { Layout.fillHeight: true }

        // The tones sent, and the keypad that sends them.
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 24 * screen.unit
            Layout.rightMargin: 24 * screen.unit
            visible: screen.keypadShown
            horizontalAlignment: Text.AlignHCenter
            objectName: "sentTones"
            text: backend.tones
            elide: Text.ElideLeft
            font.pixelSize: Math.round((screen.tight ? 17 : 25) * screen.unit)
        }
        Item {
            id: padSlot
            visible: screen.keypadShown
            Layout.fillWidth: true
            Layout.preferredHeight: screen.sidePad ? 0 : tones.implicitHeight
            Layout.topMargin: screen.sidePad ? 0 : (screen.tight ? 2 : 10) * screen.unit
            Layout.bottomMargin: screen.sidePad ? 0 : (screen.tight ? 5 : 20) * screen.unit
            Keypad {
                id: tones
                objectName: "callKeypad"
                compact: screen.sidePad
                parent: screen.sidePad ? screen : padSlot
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: screen.sidePad ? screen.controlsWidth / 2 : 0
                visible: screen.keypadShown
                unit: Math.max(0.42, Math.min(0.90 * screen.unit,
                      ((screen.sidePad ? screen.padWidth : screen.width) - 12) / 296,
                      (screen.height - (screen.sidePad ? 16 : (screen.tight ? 270 : 420) * screen.unit)) / 362))
                plus: false
                onKey: (key) => backend.tone(key)
            }
        }

        // Keep all targets in place while the DTMF pad is open.
        // The worker owns mute and routing. Never toggle a local check mark
        // ahead of its reply, including during a Wi-Fi to LTE handover.
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: false
            Layout.fillWidth: false
            // The second line of the Record button is part of the space below.
            Layout.bottomMargin: (screen.tight ? 7 : (screen.compact ? 16 : 28) - (screen.recordable ? 16 : 0)) * screen.unit
            visible: screen.active || screen.recordable
            spacing: 0
            CallAction {
                controlName: "muteToggle"
                visible: screen.active
                enabled: backend.audioReady
                selected: backend.muted
                icon: selected ? "\u{F036D}" : "\u{F036C}"
                title: selected ? qsTr("Unmute") : qsTr("Mute")
                description: selected ? qsTr("Unmute microphone") : qsTr("Mute microphone")
                onTapped: backend.setMuted(!backend.muted)
            }
            CallAction {
                controlName: "keypadToggle"
                visible: screen.active
                selected: screen.keypadShown
                icon: "\u{F061C}"
                title: selected ? qsTr("Hide keypad") : qsTr("Keypad")
                onTapped: screen.keypadShown = !screen.keypadShown
            }
            CallAction {
                controlName: "speakerToggle"
                visible: screen.active
                enabled: backend.audioReady
                selected: backend.speaker
                icon: "\u{F057E}"
                title: qsTr("Speaker")
                description: selected ? qsTr("Switch to earpiece") : qsTr("Switch to speaker")
                onTapped: backend.setSpeaker(!backend.speaker)
            }
            CallAction {
                controlName: "recordToggle"
                visible: screen.recordable
                selected: recordings.callState !== ""
                selectedColor: screen.red
                icon: selected ? "\u{F04DB}" : "\u{F044A}" // md-stop, md-record
                title: recordings.callState === "armed" ? qsTr("Don't record") : selected ? qsTr("Stop recording") : qsTr("Record")
                lines: screen.tight ? 1 : 2
                onTapped: screen.record()
            }
        }

        // The answer row.
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: false
            visible: !screen.ended
            spacing: Math.min(96 * screen.unit, screen.controlsWidth * 0.24)

            ColumnLayout {
                Layout.fillHeight: false
                spacing: 6 * screen.unit
                GlyphButton {
                    objectName: "hangUpButton"
                    Layout.alignment: Qt.AlignHCenter
                    unit: screen.unit * (screen.tight ? 1.12 : 1.55)
                    glyph: "\u{F03F5}" // md-phone_hangup
                    glyphColor: theme.background
                    background: Rectangle { radius: width / 2; color: screen.red }
                    Accessible.name: screen.incoming ? qsTr("Decline") : qsTr("Hang up")
                    onClicked: backend.hangUp()
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: screen.incoming ? qsTr("Decline") : qsTr("Hang up")
                    font.pixelSize: Math.round(14 * screen.unit)
                }
            }
            ColumnLayout {
                Layout.fillHeight: false
                visible: screen.incoming
                spacing: 6 * screen.unit
                GlyphButton {
                    objectName: "answerButton"
                    Layout.alignment: Qt.AlignHCenter
                    unit: screen.unit * (screen.tight ? 1.12 : 1.55)
                    glyph: "\u{F03F2}" // md-phone
                    glyphColor: theme.background
                    background: Rectangle { radius: width / 2; color: screen.green }
                    Accessible.name: qsTr("Answer")
                    onClicked: backend.answer()
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Answer")
                    font.pixelSize: Math.round(14 * screen.unit)
                }
            }
        }
    }
}
