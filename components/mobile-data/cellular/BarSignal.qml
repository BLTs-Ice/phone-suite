import QtQuick
import Quickshell
import qs.Ui
import qs.Commons

// The mobile data icon beside Wi-Fi: four signal bars, as the control
// center's page draws them, with 2G/3G/4G at their top right while data is
// on. A tap opens the control center's mobile data page. Hidden while the
// modem is not up.
BarWidget {
  id: root
  moduleName: "mobile.data"
  visible: cellular.icon !== ""
  implicitWidth: visible ? button.implicitWidth : 0
  implicitHeight: button.implicitHeight

  Status { id: cellular }

  readonly property var center: root.bar && root.bar.shell ? root.bar.shell.controlCenter : null
  // The desktop image hosts the page in Control Center. An installed
  // widget can open the very same page in a native bar popup instead.
  property var openPage: function() {
    if (root.center) root.center.load().openPage("mobile.data")
    else Quickshell.execDetached(["quickshell", "ipc", "-p", "/usr/share/omarchy/shell",
                                 "call", "omarchy.controlcenter", "page", "mobile.data"])
  }

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    labelVisible: false
    hasVisualContent: true
    tooltipText: cellular.statusText
    fixedWidth: vertical ? -1 : Math.max(Style.bar.iconSlot, Math.ceil(icon.width) + Style.space(10))
    fixedHeight: vertical ? Style.bar.iconSlot : -1
    onPressed: root.openPage()

    SignalIcon {
      id: icon
      size: Style.bar.iconSize
      color: button.foreground
      fontFamily: button.fontFamily
      bars: cellular.bars
      registered: cellular.registered
      technology: cellular.barLabel
      // Bars and technology are centered as one group.
      x: Math.round((button.width - width) / 2)
      y: Math.round((button.height - height) / 2)
      scale: button.pressScale
    }
  }
}
