pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "clock.js" as Clock

// Over the tabs: the recordings of one person or call, and the player.
Rectangle {
    id: page

    required property real unit
    // Gives a row's time as the log shows it.
    required property var when
    readonly property bool player: recordings.view === "player"
    readonly property var current: recordings.current

    property bool reading: false
    function back() {
        if (reading)
            transcript.item.goBack()
        else
            recordings.back()
    }

    visible: recordings.view !== ""
    color: theme.background

    // Taps must not reach the page below.
    MouseArea { anchors.fill: parent }

    ColumnLayout {
        anchors.fill: parent
        visible: recordings.view === "list"
        spacing: 0
        PageHeader {
            unit: page.unit
            title: recordings.title
            showBack: true
            onBack: recordings.back()
        }
        ListView {
            objectName: "personRecordings"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: recordings.listed
            delegate: RecordingRow {
                unit: page.unit
                when: page.when(started, translator.language)
                onClicked: recordings.open(recordingId)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        visible: page.player && !page.reading
        spacing: 0
        PageHeader {
            unit: page.unit
            title: qsTr("Recording")
            showBack: true
            onBack: recordings.back()
            GlyphButton {
                objectName: "copyRecording"
                Accessible.name: qsTr("Copy to Downloads")
                unit: page.unit
                glyph: "\u{F01DA}" // md-download
                onClicked: recordings.copy()
            }
            GlyphButton {
                objectName: "deleteRecording"
                Accessible.name: qsTr("Delete recording")
                unit: page.unit
                glyph: "\u{F01B4}" // md-delete
                onClicked: confirm.open()
            }
        }
        Item { Layout.fillHeight: true }
        Avatar {
            Layout.alignment: Qt.AlignHCenter
            visible: page.height > 420 * page.unit
            unit: page.unit * 2
            name: page.current.name || ""
            photo: page.current.photo || ""
        }
        Label {
            objectName: "recordingName"
            Layout.fillWidth: true
            Layout.topMargin: 16 * page.unit
            Layout.leftMargin: 24 * page.unit
            Layout.rightMargin: 24 * page.unit
            horizontalAlignment: Text.AlignHCenter
            text: page.current.name || ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Math.round(26 * page.unit)
            font.bold: true
        }
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 4 * page.unit
            horizontalAlignment: Text.AlignHCenter
            text: {
                const language = translator.language
                return (page.current.direction === "incoming" ? qsTr("Incoming") : qsTr("Outgoing")) + " · "
                       + new Date(page.current.started || 0).toLocaleString(Qt.locale(), Locale.ShortFormat)
            }
            color: Qt.alpha(theme.foreground, 0.65)
            font.pixelSize: Math.round(15 * page.unit)
        }
        Label {
            objectName: "recordingMessage"
            Layout.fillWidth: true
            Layout.topMargin: 12 * page.unit
            Layout.leftMargin: 24 * page.unit
            Layout.rightMargin: 24 * page.unit
            Layout.minimumHeight: 24 * page.unit
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: recordings.message
            color: recordings.failed ? theme.colors.red || "#e06c75" : theme.accent
            font.pixelSize: Math.round(14 * page.unit)
        }
        Item { Layout.fillHeight: true }

        Slider {
            id: slider
            objectName: "recordingSlider"
            Layout.fillWidth: true
            Layout.leftMargin: 20 * page.unit
            Layout.rightMargin: 20 * page.unit
            to: Math.max(0.1, recordings.length)
            focusPolicy: Qt.NoFocus
            Accessible.name: qsTr("Position")
            // The place under the finger, until it is let go.
            onPressedChanged: if (!pressed) recordings.seek(value)
            Binding on value {
                when: !slider.pressed
                value: recordings.position
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.leftMargin: 28 * page.unit
            Layout.rightMargin: 28 * page.unit
            component Time: Label {
                color: Qt.alpha(theme.foreground, 0.65)
                font.pixelSize: Math.round(14 * page.unit)
            }
            Time { objectName: "recordingPosition"; text: Clock.text(slider.value) }
            Item { Layout.fillWidth: true }
            Time { text: Clock.text(recordings.length) }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: false
            Layout.fillHeight: false
            Layout.topMargin: 8 * page.unit
            spacing: 28 * page.unit
            GlyphButton {
                objectName: "back10"
                Accessible.name: qsTr("Back 10 seconds")
                unit: page.unit * 1.2
                glyph: "\u{F0D2A}" // md-rewind_10
                onClicked: recordings.seek(recordings.position - 10)
            }
            GlyphButton {
                objectName: "playRecording"
                Accessible.name: recordings.playing ? qsTr("Pause") : qsTr("Play")
                unit: page.unit * 1.6
                filled: true
                glyph: recordings.playing ? "\u{F03E4}" : "\u{F040A}" // md-pause, md-play
                onClicked: recordings.playOrPause()
            }
            GlyphButton {
                objectName: "forward10"
                Accessible.name: qsTr("Forward 10 seconds")
                unit: page.unit * 1.2
                glyph: "\u{F0D71}" // md-fast_forward_10
                onClicked: recordings.seek(recordings.position + 10)
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 16 * page.unit
            Layout.bottomMargin: 28 * page.unit
            spacing: 12 * page.unit
            AbstractButton {
                id: speed
                objectName: "recordingSpeed"
                implicitWidth: 76 * page.unit
                implicitHeight: 48 * page.unit
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Speed %1").arg(factor.text)
                onClicked: recordings.nextSpeed()
                background: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width
                        height: 34 * page.unit
                        radius: height / 2
                        color: Qt.alpha(theme.foreground, speed.down ? 0.22 : 0.10)
                    }
                }
                contentItem: Label {
                    id: factor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: Number(recordings.speed).toLocaleString(Qt.locale(), "f", recordings.speed % 1 ? 1 : 0) + "×"
                    font.pixelSize: Math.round(15 * page.unit)
                    font.bold: true
                }
            }
            AbstractButton {
                id: read
                objectName: "openTranscript"
                visible: recordings.transcript.available || recordings.transcript.entries.length > 0
                implicitHeight: 48 * page.unit
                implicitWidth: Math.min(page.width - 108 * page.unit, caption.implicitWidth + 32 * page.unit)
                focusPolicy: Qt.NoFocus
                text: qsTr("Transcript") + (recordings.transcript.running
                        ? (recordings.transcript.progress ? " · " + recordings.transcript.progress + "%" : "…") : "")
                onClicked: page.reading = true
                background: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width
                        height: 34 * page.unit
                        radius: height / 2
                        color: Qt.alpha(theme.accent, read.down ? 0.25 : 0.12)
                    }
                }
                contentItem: Label {
                    id: caption
                    text: read.text
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    font.pixelSize: Math.round(15 * page.unit)
                    font.bold: true
                    color: theme.accent
                }
            }
        }
    }

    Loader {
        id: transcript
        anchors.fill: parent
        active: page.reading
        sourceComponent: TranscriptPage {
            unit: page.unit
            onBack: page.reading = false
        }
    }

    AskPopup {
        id: confirm
        objectName: "confirmDelete"
        unit: page.unit
        title: qsTr("Delete this recording?")
        text: recordings.transcript.entries.length ? qsTr("The transcript will also be deleted.")
              : qsTr("It can't be brought back.")
        action: qsTr("Delete")
        dangerous: true
        onAccepted: recordings.remove()
    }
    onPlayerChanged: if (!player) {
        reading = false
        confirm.close()
    }
}
