import QtQuick
import Omarchy.Contacts

// A conversation's mark: a sender's name gives its first letter, a number the
// person glyph (until the contacts app names it).
Rectangle {
    id: avatar

    required property real unit
    required property string name
    property string photo: ""
    readonly property bool hasPhoto: portrait.item?.ready ?? false

    readonly property bool named: /[A-Za-zÀ-ɏ]/.test(name)

    implicitWidth: 48 * unit
    implicitHeight: 48 * unit
    radius: width / 2
    color: hasPhoto ? "transparent" : Qt.alpha(theme.accent, 0.18)

    Loader {
        id: portrait
        anchors.fill: parent
        active: avatar.photo !== ""
        sourceComponent: ContactPortrait {
            photo: avatar.photo
            Accessible.ignored: true
        }
    }

    GlyphLabel {
        anchors.centerIn: parent
        visible: !avatar.hasPhoto && !avatar.named
        text: "\u{F0004}" // md-account
        color: theme.accent
        font.pixelSize: Math.round(26 * avatar.unit)
    }
    Text {
        anchors.centerIn: parent
        visible: !avatar.hasPhoto && avatar.named
        text: avatar.name.charAt(0).toUpperCase()
        color: theme.accent
        font.pixelSize: Math.round(20 * avatar.unit)
        font.bold: true
    }
}
