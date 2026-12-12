import QtQuick

// Four signal bars, as the mobile data page draws them, with
// the radio technology (2G/3G/4G) at their top right. Shared by the bar's
// widget and the lock screen.
Item {
  id: root

  property real size: 12
  property color color: "white"
  property string fontFamily: ""
  property int bars: 0
  property bool registered: false
  property string technology: ""

  readonly property real barWidth: Math.max(2, Math.round(size / 5))
  readonly property real gap: Math.max(1, Math.round(size / 12))

  implicitWidth: row.width + (label.visible ? gap + label.implicitWidth : 0)
  implicitHeight: size
  width: implicitWidth
  height: implicitHeight

  Row {
    id: row
    height: root.size
    spacing: root.gap
    Repeater {
      model: 4
      Rectangle {
        required property int index
        anchors.bottom: parent.bottom
        width: root.barWidth
        height: Math.round(root.size * (index + 1) / 4)
        radius: Math.min(1, width / 2)
        // Not registered: every bar dim, so the icon still says "no service".
        color: index < root.bars && root.registered ? root.color
          : Qt.rgba(root.color.r, root.color.g, root.color.b, 0.3)
      }
    }
  }

  Text {
    id: label
    visible: text !== ""
    x: row.width + root.gap
    // The capitals' top lines up with the tallest bar.
    y: Math.round(-(baselineOffset + metrics.tightBoundingRect(text).y))
    textFormat: Text.PlainText
    text: root.technology
    color: root.color
    font.family: root.fontFamily
    font.pixelSize: Math.max(8, Math.round(root.size * 0.75))
    font.weight: Font.DemiBold
    renderType: Text.NativeRendering
  }

  FontMetrics { id: metrics; font: label.font }
}
