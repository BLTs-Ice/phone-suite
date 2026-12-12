import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Camera

ApplicationWindow {
    id: win
    width: 432
    height: 768
    minimumWidth: 320
    minimumHeight: 320
    visible: true
    title: "Camera"
    color: "black"

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // The preview is always dark, whatever the theme, so what lies on it is
    // drawn in white.
    readonly property color onPreview: "white"

    // The driver names its cameras in English; the window gives the rear
    // ones their zoom and words the front one.
    function lensLabel(name) {
        if (name.indexOf("Tele") === 0)
            return "2×"
        if (name.indexOf("Front") === 0)
            return qsTr("Front")
        if (name.indexOf("Rear") === 0)
            return "1×"
        return name
    }

    // What is drawn on the controls turns against the device, to face
    // whoever holds it.
    readonly property int glyphTurn: -backend.deviceTurn

    // The lens's own reach times the zoom, with one decimal.
    function zoomLabel(name, zoom) {
        const reach = (name.indexOf("Tele") === 0 ? 2 : 1) * zoom
        return reach.toLocaleString(Qt.locale(), 'f', 1) + "×"
    }

    function clock(seconds) {
        const minutes = Math.floor(seconds / 60)
        const rest = seconds % 60
        return minutes.toLocaleString(Qt.locale(), 'f', 0).padStart(2, (0).toLocaleString(Qt.locale(), 'f', 0))
            + ":" + rest.toLocaleString(Qt.locale(), 'f', 0).padStart(2, (0).toLocaleString(Qt.locale(), 'f', 0))
    }

    function biasText(step) {
        const stops = (step - 6) / 3
        return (stops > 0 ? "+" : "") + stops.toLocaleString(Qt.locale(), 'f', 1)
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    // While a video records, Q ends the video and stays: a slip of the
    // finger costs neither the recording nor the camera.
    Shortcut { sequence: "Q"; onActivated: backend.recording ? backend.primaryAction() : Qt.quit() }
    Shortcut { sequence: "Space"; onActivated: backend.primaryAction() }
    Shortcut { sequence: "V"; onActivated: backend.setVideoMode(!backend.videoMode) }
    Shortcut { sequence: "C"; onActivated: backend.nextCamera() }
    Shortcut { sequence: "F"; onActivated: backend.refocus() }
    Shortcut { sequence: "L"; onActivated: backend.setLocked(!backend.locked) }
    Shortcut { sequence: "Up"; onActivated: backend.setExposureBias(backend.exposureBias + 1) }
    Shortcut { sequence: "Down"; onActivated: backend.setExposureBias(backend.exposureBias - 1) }
    Shortcut { sequence: "O"; onActivated: backend.openLast() }
    Shortcut { sequences: ["+", "="]; onActivated: backend.setZoom(backend.zoom * 1.25) }
    Shortcut { sequence: "-"; onActivated: backend.setZoom(backend.zoom / 1.25) }

    // Wider than tall: on a device with a sensor, the desktop has turned the
    // screen to follow it.
    readonly property bool sideways: width > height
    onSidewaysChanged: backend.setWindowSideways(sideways)
    Component.onCompleted: backend.setWindowSideways(sideways)

    Item {
        anchors.fill: parent

        Preview {
            id: preview
            objectName: "preview"
            // The whole window is the viewfinder: the controls lie on it,
            // along the edge that is the device's own bottom.
            anchors.fill: parent
            inset: controls.height
            // In the hand the window has the screen but for the desktop's
            // bar, and a video is the screen's own shape: the picture is
            // laid out over the whole screen, its top lying under the bar,
            // rather than shrunk to what the bar leaves.
            under: backend.handheld ? Math.max(0, Screen.height - win.height) : 0
            insetEdge: [Qt.BottomEdge, Qt.LeftEdge, Qt.TopEdge, Qt.RightEdge][backend.screenTurn / 90]
            source: backend
            Component.onCompleted: backend.start()

            // Two fingers zoom, as far as the photo can be cropped.
            PinchArea {
                objectName: "pinch"
                anchors.fill: parent
                enabled: backend.canZoom
                property real from: 1
                onPinchStarted: from = backend.zoom
                onPinchUpdated: (pinch) => backend.setZoom(from * pinch.scale)

                // A tap focuses there and then; holding locks focus and exposure.
                MouseArea {
                    anchors.fill: parent
                    onClicked: (mouse) => {
                        focusRing.x = mouse.x - focusRing.width / 2
                        focusRing.y = mouse.y - focusRing.height / 2
                        focusFade.restart()
                        backend.refocus()
                    }
                    onPressAndHold: backend.setLocked(!backend.locked)
                }
            }

            Rectangle {
                id: focusRing
                objectName: "focusRing"
                width: 72
                height: 72
                color: "transparent"
                border.color: theme.accent
                border.width: 2
                radius: Math.min(4, theme.radius)
                opacity: 0
                SequentialAnimation {
                    id: focusFade
                    NumberAnimation { target: focusRing; property: "opacity"; to: 1; duration: 80 }
                    PauseAnimation { duration: 700 }
                    NumberAnimation { target: focusRing; property: "opacity"; to: 0; duration: 300 }
                }
            }

            // What is wrong, said in the window rather than worked around.
            Label {
                objectName: "problem"
                anchors.centerIn: parent
                width: parent.width - 48
                visible: backend.problem !== ""
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: win.onPreview
                font.pixelSize: 18
                text: backend.problem === "nocamera" ? qsTr("No camera found")
                    : backend.problem === "camera" ? qsTr("The camera stopped: %1").arg(backend.problemDetail)
                    : backend.problem === "recorder" ? qsTr("Could not save to %1").arg(backend.problemDetail)
                    : ""
            }
        }

        // The controls keep their places on the device however it is held,
        // as a camera's own buttons do: laid out for the device upright, and
        // turned with the screen when the desktop turns it. Only what is
        // drawn on them turns to face whoever holds it (win.glyphTurn).
        Item {
            id: deck
            objectName: "deck"
            anchors.centerIn: parent
            width: backend.screenTurn % 180 ? parent.height : parent.width
            height: backend.screenTurn % 180 ? parent.width : parent.height
            rotation: backend.screenTurn
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 12
                spacing: 12

                Label {
                    objectName: "recordingClock"
                    visible: backend.recording
                    text: "● " + win.clock(backend.recordedSeconds) + (translator.language ? "" : "")
                    color: theme.colors.red
                    font.pixelSize: 18
                    font.bold: true
                }
                // The video's size and rate; a tap takes the next.
                Chip {
                    objectName: "videoQuality"
                    visible: backend.videoMode && !backend.recording && backend.videoQualities.length > 1
                    text: backend.videoQualities[backend.videoQuality] || ""
                    onPicture: true
                    onTapped: backend.nextVideoQuality()
                }
                Item { Layout.fillWidth: true }
                Label {
                    objectName: "lockLabel"
                    visible: backend.locked
                    text: qsTr("Locked")
                    color: theme.accent
                    font.pixelSize: 14
                    font.bold: true
                }
                Label {
                    objectName: "biasLabel"
                    visible: backend.exposureBias !== 6
                    text: win.biasText(backend.exposureBias) + (translator.language ? "" : "")
                    color: win.onPreview
                    font.pixelSize: 14
                    font.bold: true
                }
            }

            // Exposure, brighter upwards, along the trailing edge.
            Slider {
                id: bias
                objectName: "bias"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -controls.height / 2
                anchors.rightMargin: 4
                height: Math.min(260, (parent.height - controls.height) * 0.5)
                orientation: Qt.Vertical
                from: 0
                to: 12
                stepSize: 1
                snapMode: Slider.SnapAlways
                value: backend.exposureBias
                focusPolicy: Qt.NoFocus
                onMoved: backend.setExposureBias(Math.round(value))
            }

            // Above the controls, on the picture: the focus and the lenses.
            ColumnLayout {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: controls.top
                anchors.margins: 12
                spacing: 8

                // Focus by hand, along the slider, once automatic focus is off.
                Slider {
                    objectName: "focus"
                    Layout.fillWidth: true
                    visible: !backend.autoFocus
                    from: 0
                    to: 255
                    value: backend.focusPosition
                    focusPolicy: Qt.NoFocus
                    onMoved: backend.setFocusPosition(Math.round(value))
                }

                // Automatic focus at the leading edge, the lenses in the middle
                // for as long as there is room.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Chip {
                        id: autoFocusChip
                        objectName: "autoFocus"
                        text: qsTr("Auto focus")
                        on: backend.autoFocus
                        onPicture: true
                        onTapped: backend.setAutoFocus(!backend.autoFocus)
                    }
                    Item { Layout.fillWidth: true }
                    RowLayout {
                        spacing: 4

                        Repeater {
                            model: backend.cameras
                            delegate: Chip {
                                required property string modelData
                                required property int index
                                objectName: "lens" + index
                                // The lens in use says how far it is zoomed in.
                                text: on && backend.zoom > 1 ? win.zoomLabel(modelData, backend.zoom) + (translator.language ? "" : "")
                                                             : win.lensLabel(modelData)
                                on: backend.camera === index
                                onPicture: true
                                turn: win.glyphTurn
                                onTapped: on ? backend.setZoom(1) : backend.selectCamera(index)
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Item { Layout.maximumWidth: autoFocusChip.width; Layout.preferredWidth: autoFocusChip.width; Layout.minimumWidth: 0 }
                }
            }

            // The controls: a dark veil over the picture, which shows through.
            Rectangle {
                id: controls
                objectName: "controls"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: column.implicitHeight + 24
                color: Qt.rgba(0, 0, 0, 0.45)

                // A tap on the controls is not a tap on the viewfinder beneath.
                MouseArea { anchors.fill: parent }

                ColumnLayout {
                    id: column
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 24

                        Label {
                            objectName: "photoMode"
                            text: qsTr("Photo")
                            font.bold: !backend.videoMode
                            color: backend.videoMode ? win.onPreview : theme.accent
                            TapHandler { onTapped: backend.setVideoMode(false) }
                        }
                        Label {
                            objectName: "videoMode"
                            // Videos need the hardware encoder.
                            visible: backend.canRecord
                            text: qsTr("Video")
                            font.bold: backend.videoMode
                            color: backend.videoMode ? theme.accent : win.onPreview
                            TapHandler { onTapped: backend.setVideoMode(true) }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true

                        // The last photo or video, opened by a tap.
                        Rectangle {
                            objectName: "last"
                            Layout.preferredWidth: 56
                            Layout.preferredHeight: 56
                            radius: Math.min(4, theme.radius)
                            color: "transparent"
                            border.color: Qt.rgba(1, 1, 1, 0.5)
                            border.width: 1
                            clip: true
                            rotation: win.glyphTurn
                            Behavior on rotation { RotationAnimation { direction: RotationAnimation.Shortest; duration: 180; easing.type: Easing.OutCubic } }

                            Image {
                                anchors.fill: parent
                                anchors.margins: 1
                                visible: backend.lastFile.endsWith(".jpg")
                                source: visible ? "file://" + backend.lastFile : ""
                                sourceSize.width: 112
                                sourceSize.height: 112
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                cache: false
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: backend.lastFile.endsWith(".mp4")
                                text: "▶"
                                color: win.onPreview
                                font.pixelSize: 22
                            }
                            TapHandler { onTapped: backend.openLast() }
                        }

                        Item { Layout.fillWidth: true }

                        // The shutter: a ring with a disc, red and square while
                        // a video records.
                        Rectangle {
                            id: shutter
                            objectName: "shutter"
                            Layout.preferredWidth: 76
                            Layout.preferredHeight: 76
                            radius: 38
                            color: "transparent"
                            border.color: win.onPreview
                            border.width: 3
                            opacity: backend.busy || backend.problem !== "" ? 0.4 : 1

                            Rectangle {
                                anchors.centerIn: parent
                                width: backend.recording ? 30 : shutterTap.pressed ? 56 : 62
                                height: width
                                radius: backend.recording ? Math.min(4, theme.radius) : width / 2
                                color: backend.videoMode ? theme.colors.red : win.onPreview
                                Behavior on width { NumberAnimation { duration: 90 } }
                            }
                            TapHandler {
                                id: shutterTap
                                onTapped: backend.primaryAction()
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Chip {
                            objectName: "flip"
                            Layout.preferredWidth: 56
                            Layout.preferredHeight: 56
                            icon: "qrc:/flip.svg"
                            onPicture: true
                            turn: win.glyphTurn
                            Accessible.name: qsTr("Switch between front and rear")
                            onTapped: backend.flip()
                        }
                    }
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
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Take a photo, or start and stop a video") },
                    { keys: "V", action: qsTr("Switch between photo and video") },
                    { keys: "C", action: qsTr("Next camera") },
                    { keys: "F", action: qsTr("Focus again") },
                    { keys: "L", action: qsTr("Lock focus and exposure") },
                    { keys: "↑ ↓", action: qsTr("Brighter or darker") },
                    { keys: "+ −", action: qsTr("Zoom in or out") },
                    { keys: "O", action: qsTr("Open the last photo or video") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit, or end the video being recorded") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 64
                        Layout.alignment: Qt.AlignTop
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    // A long translation wraps rather than running off a
                    // phone's narrow window.
                    Label {
                        Layout.maximumWidth: Math.max(120, win.width - 64 - 24 - 2 * help.padding - 32)
                        text: modelData.action
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
