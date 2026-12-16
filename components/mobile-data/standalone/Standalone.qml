import QtQuick
import qs.Ui
import qs.Commons
import "." as Cellular

// Installed next to the plugin by the standalone package. The four
// desktop-owned QML and layout files stay under Omarchy's control.
Cellular.BarSignal {
  id: widget
  openPage: function() { mobile.toggle() }

  Cellular.Panel {
    id: mobile
    objectName: "standaloneMobile"
    bar: widget.bar
    manageIpc: true
    ipcTarget: "mobile.data"

    LazyKeyboardPanel {
      id: popup
      anchorItem: widget
      owner: mobile
      bar: widget.bar
      open: mobile.popupOpen
      focusTarget: popup.loadedContent
      contentWidth: popup.fittedContentWidth(Style.space(380))
      contentHeight: popup.fittedContentHeight(popup.loadedContentHeight)
      content: mobile.pageContent
    }
  }
}
