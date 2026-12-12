import QtQuick
import QtQuick.Controls

// A flat, tappable label that fills with the accent when it is on. Drawn
// from a plain rectangle, so it looks the same when the window is rendered
// in software, where Material's own button backgrounds don't appear.
Rectangle {
    id: chip

    property string text
    property bool on: false
    property int fontSize: 14
    // A drawing in place of the text, for an action a word would crowd.
    property url icon
    // Degrees what is drawn on the chip is turned, to face whoever holds a
    // device that is not upright; the chip itself stays where it is.
    property int turn: 0
    // On the camera's picture a chip is white on a dark veil, whatever the
    // theme, so it reads on anything the camera sees.
    property bool onPicture: false
    signal tapped()

    implicitWidth: Math.max(48, label.implicitWidth + 28)
    implicitHeight: 40
    radius: theme.radius
    color: on ? theme.accent : onPicture ? Qt.rgba(0, 0, 0, 0.35) : "transparent"
    opacity: tap.pressed ? 0.7 : 1
    Accessible.role: Accessible.Button
    Accessible.name: text

    Label {
        id: label
        anchors.centerIn: parent
        visible: chip.icon.toString() === ""
        rotation: chip.turn
        Behavior on rotation { RotationAnimation { direction: RotationAnimation.Shortest; duration: 180; easing.type: Easing.OutCubic } }
        text: chip.text
        font.pixelSize: chip.fontSize
        color: chip.on ? theme.accentForeground : chip.onPicture ? "white" : theme.foreground
    }
    Image {
        anchors.centerIn: parent
        visible: chip.icon.toString() !== ""
        source: chip.icon
        rotation: chip.turn
        Behavior on rotation { RotationAnimation { direction: RotationAnimation.Shortest; duration: 180; easing.type: Easing.OutCubic } }
        sourceSize.width: 32
        sourceSize.height: 32
    }
    // A mouse area rather than a tap handler: it keeps the tap to itself,
    // so nothing beneath the chip, the viewfinder least of all, acts on it.
    MouseArea {
        id: tap
        anchors.fill: parent
        onClicked: chip.tapped()
    }
}
