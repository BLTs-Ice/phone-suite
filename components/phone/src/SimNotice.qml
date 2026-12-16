import QtQuick
import QtQuick.Controls

AbstractButton {
    id: bar
    objectName: "simNotice"
    required property real unit
    readonly property string warning: {
        const language = translator.language
        return backend.radio.warning
    }
    visible: backend.agentAvailable && warning !== ""
    enabled: backend.radio.canUnlock
    implicitHeight: visible ? label.implicitHeight + 24 * unit : 0
    height: implicitHeight
    Accessible.name: warning
    onClicked: backend.radio.openSettings()
    background: Rectangle { color: Qt.alpha(theme.accent, bar.pressed ? 0.26 : 0.13) }
    contentItem: Label {
        id: label
        leftPadding: 12 * bar.unit
        rightPadding: 12 * bar.unit
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: bar.warning + (bar.enabled ? "  ›" : "")
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: theme.foreground
        font.pixelSize: Math.round(14 * bar.unit)
    }
}
