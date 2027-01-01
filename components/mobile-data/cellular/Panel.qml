import QtQuick
import Quickshell
import qs.Ui
import qs.Commons
import qs.Commons as Commons

// Mobile data page of the control center, opened by a
// long press on its tile. Mobile data on and off, the signal, and which
// maximum radio generation the modem may use.
Panel {
  id: root
  moduleName: "mobile.data"
  manageIpc: false

  Status { id: cellular }

  // Left/right preview a generation. Only a click or activation changes it.
  property int cursor: -1
  readonly property int dataIndex: cellular.dataSupported ? 0 : -1
  readonly property int simIndex: cellular.simEntry ? dataIndex + 1 : -1
  readonly property int voiceStart: dataIndex + 1 + Number(cellular.simEntry)
  readonly property int volteIndex: cellular.volteSupported ? voiceStart : -1
  readonly property int wifiIndex: cellular.wifiCallingSupported ? voiceStart + Number(cellular.volteSupported) : -1
  readonly property int generationIndex: cellular.networks.length ? voiceStart + Number(cellular.volteSupported)
    + Number(cellular.wifiCallingSupported) : -1
  readonly property int lastIndex: Math.max(dataIndex, simIndex, volteIndex, wifiIndex, generationIndex)
  readonly property string layoutKey: cellular.modeKey + ":" + dataIndex + ":" + simIndex + ":" + volteIndex + ":" + wifiIndex
  onLayoutKeyChanged: cursor = -1

  readonly property Component pageContent: Component {
    PanelKeyCatcher {
      id: keys
      implicitHeight: security.active && security.item ? security.item.implicitHeight : column.implicitHeight
      blocked: security.active
      onCloseRequested: if (security.active) security.leave(); else root.close()
      onVisibleChanged: if (!visible) security.leave()
      onMoveRequested: function(dx, dy) {
        if (root.lastIndex < 0) return
        if (dy !== 0) root.cursor = Math.max(0, Math.min(root.lastIndex, root.cursor < 0 ? 0 : root.cursor + dy))
        else if (root.cursor >= 0 && root.cursor === root.generationIndex && dx !== 0) generation.move(dx)
      }
      onTabRequested: function(direction) {
        const count = root.lastIndex + 1
        if (!count) return
        root.cursor = root.cursor < 0 ? (direction > 0 ? 0 : root.lastIndex) : (root.cursor + direction + count) % count
      }
      onActivateRequested: {
        if (root.cursor < 0) return
        if (root.cursor === root.dataIndex) cellular.toggleData()
        else if (root.cursor === root.simIndex && simButton.enabled) simButton.open()
        else if (root.cursor === root.volteIndex) cellular.toggleIms("volte")
        else if (root.cursor === root.wifiIndex) cellular.toggleIms("wifi")
        else if (root.cursor === root.generationIndex) generation.choose(generation.cursor)
      }

      Loader {
        id: security
        active: false
        anchors.fill: parent
        focus: active
        function leave() {
          if (!active) return
          active = false
          if (keys.visible) keys.forceActiveFocus()
        }
        sourceComponent: SimPin {
          provider: cellular
          foreground: root.bar.foreground
          fontFamily: root.bar.fontFamily
          onDismiss: security.leave()
        }
        onLoaded: item.forceActiveFocus()
      }

      // Only the visible panel reads the last IMS result. Never retry registration.
      Loader {
        id: diagnosis
        active: keys.visible && !security.active && cellular.onLte && cellular.volteOn
          && cellular.controlsReady && cellular.s.sim_lock === "ready" && !cellular.s.ims
          && !cellular.s.ims_pending && !cellular.s.ims_stopping && !!cellular.profile.sim_socket
        sourceComponent: SimRequest {
          id: query
          path: cellular.profile.sim_socket || ""
          property bool conflict: false
          onReply: function(result) {
            conflict = !!result && !result.registered && !result.pending && !!result.last
              && result.last.access === "volte" && result.last.result === "cid-conflict"
          }
        }
        onLoaded: item.send("ims status")
        Timer {
          interval: 3000
          running: !!diagnosis.item && !diagnosis.item.done
          onTriggered: diagnosis.item.cancel()
        }
      }

      // The open page alone needs a name. A SIM's home provider can be
      // different from the network serving this phone.
      Loader {
        id: carrier
        readonly property string network: cellular.registered && typeof cellular.s.network_name === "string"
          ? cellular.s.network_name.trim() : ""
        readonly property double revision: keys.visible && !security.active && cellular.registered && !network
          && cellular.s.sim_lock === "ready" && !!cellular.profile.sim_socket
          && Number.isSafeInteger(cellular.s.network_revision) && cellular.s.network_revision > 0
          ? cellular.s.network_revision : 0
        readonly property string name: network || (item && item.requested === revision ? item.providerName : "")
        readonly property bool onWifi: cellular.s.call && cellular.s.call !== "idle" && cellular.s.ims_call
          ? cellular.s.ims_call === "wificalling"
          : cellular.s.ims === "wificalling" && !cellular.s.ims_stopping
        readonly property string label: name && onWifi && !/(^|\s)wi[-‐‑ ]?fi$/i.test(name) ? name + " WiFi" : name
        active: false
        onRevisionChanged: {
          // Retire an outstanding socket before accepting a different identity.
          active = false
          active = revision > 0
        }
        sourceComponent: SimRequest {
          path: cellular.profile.sim_socket || ""
          property string providerName: ""
          property double requested: 0
          onReply: function(result) {
            if (result && result.revision === requested && typeof result.name === "string")
              providerName = result.name.trim()
          }
        }
        Timer {
          interval: 1
          running: !!carrier.item && !carrier.item.requested && cellular.controlsReady
          onTriggered: {
            carrier.item.requested = carrier.revision
            carrier.item.send("network")
          }
        }
        Timer {
          interval: 5000
          running: !!carrier.item && carrier.item.requested && !carrier.item.done
          onTriggered: carrier.item.cancel()
        }
      }

      Flickable {
        id: scroll
        visible: !security.active
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: interactive
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height + 1
        Connections {
          target: root
          function onCursorChanged() {
            if (!scroll.interactive || root.cursor < 0) return
            const item = root.cursor === root.dataIndex ? dataSwitch : root.cursor === root.generationIndex
              ? generation : root.cursor === root.simIndex ? simButton : root.cursor === root.volteIndex ? volte : wifiCalling
            const y = item.mapToItem(column, 0, 0).y
            if (y < scroll.contentY) scroll.contentY = y
            else if (y + item.height > scroll.contentY + scroll.height)
              scroll.contentY = Math.min(scroll.contentHeight - scroll.height, y + item.height - scroll.height)
          }
        }

        Column {
          id: column
          width: scroll.width
          spacing: Style.space(14)

          // Hero: the way back, title and state, the data switch.
          Item {
            width: parent.width
            implicitHeight: Math.max(back.implicitHeight, labels.implicitHeight, dataSwitch.implicitHeight)

            Text {
              id: back
              text: Commons.I18n.rightToLeft ? "󰁔" : "󰁍"
              color: root.bar.foreground
              font.family: root.bar.fontFamily
              font.pixelSize: Style.font.display
              anchors.left: parent.left
              anchors.verticalCenter: parent.verticalCenter
              scale: backPress.pressed ? 0.85 : 1
              Behavior on scale { NumberAnimation { duration: Style.duration(120); easing.type: Easing.OutCubic } }
              MouseArea {
                id: backPress
                anchors.fill: parent
                anchors.margins: -Style.space(10)
                onClicked: root.close()
              }
            }

            Column {
              id: labels
              anchors.left: back.right
              anchors.leftMargin: Style.space(14)
              anchors.right: dataSwitch.visible ? dataSwitch.left : parent.right
              anchors.rightMargin: Style.space(10)
              anchors.verticalCenter: parent.verticalCenter
              spacing: Style.space(2)

              Text {
                width: parent.width
                textFormat: Text.PlainText
                text: cellular.t("title")
                color: root.bar.foreground
                font.family: root.bar.fontFamily
                font.pixelSize: Style.font.title
                font.bold: true
                elide: Text.ElideRight
              }
              Text {
                width: parent.width
                textFormat: Text.PlainText
                text: cellular.statusText.toUpperCase()
                color: cellular.error !== "" && cellular.busy === "" ? Commons.Color.urgent : Qt.darker(root.bar.foreground, 1.4)
                font.family: root.bar.fontFamily
                font.pixelSize: Style.font.caption
                font.bold: true
                font.letterSpacing: 1.2
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
              }
            }

            ToggleSwitch {
              id: dataSwitch
              objectName: "mobileData"
              visible: cellular.dataSupported
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              checked: cellular.dataOn
              busy: cellular.busy !== "" || cellular.pending !== ""
              enabled: cellular.canChange
              opacity: enabled ? 1 : 0.45
              hasCursor: visible && root.cursor === root.dataIndex
              foreground: root.bar.foreground
              onToggled: cellular.toggleData()
            }
          }

          Button {
            id: simButton
            objectName: "simSecurity"
            visible: cellular.simEntry
            enabled: visible && cellular.controlsReady
            function open() {
              if (!cellular.simInPhone) { security.active = true; return }
              // The control center would cover the window.
              if (root.hosted && typeof root.host.dismiss === "function") root.host.dismiss()
              else root.close()
              Quickshell.execDetached(["phone", "--sim"])
            }
            width: parent.width
            text: cellular.t(cellular.simState === "pin" ? "pin.unlock"
              : cellular.simState === "puk" ? "pin.unblock" : "pin.title")
            foreground: root.bar.foreground
            fontFamily: root.bar.fontFamily
            bordered: true
            active: cellular.waitingForSim
            hasCursor: root.cursor === root.simIndex
            opacity: enabled ? 1 : 0.5
            Accessible.name: text
            Accessible.role: Accessible.Button
            Accessible.onPressAction: if (enabled) open()
            onClicked: if (enabled) open()
          }

          Column {
            width: parent.width
            visible: cellular.imsSupported
            spacing: Style.space(6)
            Toggle {
              id: volte
              objectName: "imsVolte"
              visible: cellular.volteSupported
              width: parent.width
              label: cellular.t("volte")
              description: cellular.voiceText("volte", !!diagnosis.item && diagnosis.item.conflict)
              checked: cellular.volteOn
              enabled: visible && cellular.canSetIms("volte")
              opacity: enabled ? 1 : 0.7
              foreground: root.bar.foreground
              fontFamily: root.bar.fontFamily
              hasCursor: visible && root.cursor === root.volteIndex
              Accessible.name: label
              Accessible.description: description
              Accessible.role: Accessible.CheckBox
              Accessible.checked: checked
              Accessible.onPressAction: cellular.toggleIms("volte")
              onClicked: cellular.toggleIms("volte")
            }
            Toggle {
              id: wifiCalling
              objectName: "imsWifi"
              visible: cellular.wifiCallingSupported
              width: parent.width
              label: cellular.t("wifiCalling")
              description: cellular.voiceText("wifi")
              checked: cellular.wifiCallingOn
              enabled: visible && cellular.canSetIms("wifi")
              opacity: enabled ? 1 : 0.7
              foreground: root.bar.foreground
              fontFamily: root.bar.fontFamily
              hasCursor: visible && root.cursor === root.wifiIndex
              Accessible.name: label
              Accessible.description: description
              Accessible.role: Accessible.CheckBox
              Accessible.checked: checked
              Accessible.onPressAction: cellular.toggleIms("wifi")
              onClicked: cellular.toggleIms("wifi")
            }
          }

          // The signal row falls back to the radio technology for unnamed networks.
          PanelSeparator { foreground: root.bar.foreground; visible: cellular.modem }

          Column {
            visible: cellular.modem
            width: parent.width
            spacing: Style.space(10)

            PanelSectionHeader {
              text: cellular.t("signal")
              foreground: root.bar.foreground
              fontFamily: root.bar.fontFamily
            }

            Row {
              width: parent.width
              spacing: Style.space(14)

              Row {
                id: barsRow
                spacing: Style.space(4)
                height: Style.space(28)
                Repeater {
                  model: 4
                  Rectangle {
                    required property int index
                    anchors.bottom: parent.bottom
                    width: Style.space(7)
                    height: barsRow.height * (index + 1) / 4
                    radius: Math.min(Style.cornerRadius, width / 2)
                    color: index < cellular.bars ? Commons.Color.accent
                      : Qt.rgba(root.bar.foreground.r, root.bar.foreground.g, root.bar.foreground.b, 0.18)
                    Behavior on color { ColorAnimation { duration: Style.duration(200) } }
                  }
                }
              }

              Column {
                anchors.verticalCenter: barsRow.verticalCenter
                width: Math.max(0, parent.width - barsRow.width - parent.spacing)
                spacing: Style.space(2)
                Text {
                  objectName: "signalNetwork"
                  width: parent.width
                  textFormat: Text.PlainText
                  elide: Text.ElideRight
                  maximumLineCount: 1
                  text: carrier.label || (cellular.bars > 0
                    ? cellular.t("technology") + "  " + (cellular.rat !== "" ? cellular.rat : "—")
                    : cellular.t("noSignal"))
                  color: root.bar.foreground
                  font.family: root.bar.fontFamily
                  font.pixelSize: Style.font.bodySmall
                }
                Text {
                  visible: cellular.bars > 0
                  textFormat: Text.PlainText
                  text: cellular.t("strength") + "  " + cellular.t("percent").arg(Commons.I18n.formatNumber(cellular.strength))
                  color: root.bar.foreground
                  opacity: 0.6
                  font.family: root.bar.fontFamily
                  font.pixelSize: Style.font.bodySmall
                }
              }
            }
          }

          PanelSeparator { foreground: root.bar.foreground; visible: root.generationIndex >= 0 }

          Column {
            visible: root.generationIndex >= 0
            width: parent.width
            spacing: Style.space(8)

            PanelSectionHeader {
              text: cellular.t("maximumNetwork")
              foreground: root.bar.foreground
              fontFamily: root.bar.fontFamily
            }

            // Use the Wi-Fi DNS selector's Button, dimensions and theme states.
            Row {
              id: generation
              width: parent.width
              spacing: Style.space(6)
              enabled: cellular.canSetRadio
              opacity: enabled ? 1 : 0.45
              readonly property var modes: cellular.networks
              readonly property int current: modes.indexOf(cellular.maximumTechnology)
              readonly property bool focused: root.cursor >= 0 && root.cursor === root.generationIndex
              property int cursor: -1
              onFocusedChanged: cursor = focused ? current : -1
              onCurrentChanged: cursor = focused ? current : -1

              function move(dx) {
                if (!enabled) return
                const last = modes.length - 1
                cursor = cursor < 0 ? (dx < 0 ? last : 0) : Math.max(0, Math.min(last, cursor + dx))
              }
              function pointAt(i) {
                root.cursor = root.generationIndex
                cursor = i
              }
              function choose(i) {
                if (!enabled || i < 0 || i >= modes.length) return
                pointAt(i)
                cellular.setMaximumTechnology(modes[i])
              }

              Repeater {
                model: generation.modes
                Button {
                  id: choice
                  required property string modelData
                  required property int index
                  objectName: "network" + modelData
                  width: (generation.width - generation.spacing * (generation.modes.length - 1)) / generation.modes.length
                  text: modelData.toUpperCase()
                  fontSize: Style.font.bodySmall
                  foreground: root.bar.foreground
                  fontFamily: root.bar.fontFamily
                  horizontalPadding: Style.spacing.controlPaddingX
                  verticalPadding: Style.spacing.controlPaddingY + Style.space(2)
                  bordered: true
                  active: generation.current === index
                  hasCursor: generation.focused && generation.cursor === index
                  Accessible.role: Accessible.RadioButton
                  Accessible.name: cellular.t("maximumNetwork") + " " + text
                  Accessible.description: radioNote.text
                  Accessible.checkable: true
                  Accessible.checked: active
                  Accessible.onPressAction: generation.choose(index)
                  onHovered: function(inside) {
                    if (inside && enabled) generation.pointAt(choice.index)
                  }
                  onClicked: generation.choose(index)
                }
              }
            }

            Text {
              id: radioNote
              width: parent.width
              textFormat: Text.PlainText
              text: cellular.radioError || cellular.radioNote
              color: cellular.radioError ? Commons.Color.urgent : root.bar.foreground
              opacity: cellular.radioError ? 1 : 0.7
              wrapMode: Text.Wrap
              font.family: root.bar.fontFamily
              font.pixelSize: Style.font.caption
            }
          }
        }
      }
    }
  }
}
