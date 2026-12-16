import QtQuick
import qs.Ui
import qs.Commons
import qs.Commons as Commons

// Instantiated only on explicit entry from Mobile Data. The service ties
// the token to the operation, card, state and attempts before any typing.
Flickable {
  id: page
  objectName: "simPinPage"
  required property var provider
  required property color foreground
  required property string fontFamily
  signal dismiss()
  implicitHeight: body.implicitHeight
  contentWidth: width
  contentHeight: body.implicitHeight
  clip: true
  boundsBehavior: Flickable.StopAtBounds
  flickableDirection: Flickable.VerticalFlick

  readonly property string lock: provider.s.sim_lock || ""
  readonly property bool protectedSim: provider.s.sim_pin_enabled === true
  property string phase: "menu"
  property string action: ""
  property string token: ""
  property int attemptsLeft: 0
  property int step: 0
  property string digits: ""
  property string first: ""
  property string replacement: ""
  property string message: ""
  property var request: null
  readonly property bool puk: action === "unblock" && step === 0
  readonly property bool multiple: action === "unblock" || action === "change"
  readonly property bool last: !multiple || step === 2
  readonly property bool valid: phase === "entry" && digits.length >= (puk ? 8 : 4) && digits.length <= 8
  readonly property bool choosing: phase === "menu" && lock === "ready"
  function t(key) { return provider.t("pin." + key) }
  function clearInput() {
    digits = ""
    first = ""
    replacement = ""
    token = ""
    step = 0
    expiry.stop()
  }
  function cancelRequest() {
    deadline.stop()
    if (!request) return
    const old = request
    request = null
    old.cancel()
    old.destroy()
  }
  function finish(key) {
    cancelRequest()
    clearInput()
    phase = "result"
    message = key
    contentY = 0
  }
  function leave() {
    cancelRequest()
    clearInput()
    dismiss()
  }
  function send(line) {
    const wire = transport.createObject(page, {path: provider.profile.sim_socket})
    if (!wire) { finish("failed"); return }
    request = wire
    wire.reply.connect(function(result) {
      if (page.request !== wire) return
      page.cancelRequest()
      page.handle(result)
    })
    deadline.restart()
    wire.send(line)
  }
  function begin(verb) {
    if (phase !== "menu" || !provider.simControls || !provider.controlsReady) return
    const allowed = lock === "pin" ? ["unlock"] : lock === "puk" ? ["unblock"]
      : protectedSim ? ["change", "disable"] : ["enable"]
    if (!allowed.includes(verb)) return
    action = verb
    phase = "checking"
    send("sim pin " + verb)
  }
  function handle(result) {
    if (phase === "sending") {
      if (!result || result.accepted !== true || typeof result.pending !== "boolean") finish("uncertain")
      else finish(result.pending ? "pending" : "done")
      return
    }
    if (phase !== "checking") return
    if (!result || result.state !== lock || typeof result.token !== "string"
        || !/^[a-f0-9]{32}$/.test(result.token) || !Number.isInteger(result.attempts)
        || result.attempts < 1 || result.attempts > (puk ? 10 : 3)) {
      finish("failed")
      return
    }
    token = result.token
    attemptsLeft = result.attempts
    phase = "entry"
    expiry.restart()
  }
  function digit(key) {
    if (phase !== "entry") return
    if (key === "erase") digits = digits.slice(0, -1)
    else if (/^[0-9]$/.test(key) && digits.length < 8) digits += key
  }
  function proceed() {
    if (!valid || token === "") return
    if (!last) {
      if (step === 0) first = digits
      else replacement = digits
      digits = ""
      step++
      return
    }
    if (multiple && digits !== replacement) { finish("mismatch"); return }
    if (!provider.simControls || !provider.controlsReady) { finish("stale"); return }
    const input = multiple ? first + " " + replacement + " " + digits : digits
    const line = "sim pin " + action + " " + token + " " + input
    // Consume before doing I/O, including on double taps and timeouts.
    phase = "sending"
    clearInput()
    send(line)
  }
  function invalidate() {
    if (phase === "checking" || phase === "entry") finish("stale")
    else if (phase === "menu" && !provider.simControls) finish("stale")
  }
  onLockChanged: invalidate()
  onProtectedSimChanged: invalidate()
  onVisibleChanged: if (!visible && phase !== "result") { cancelRequest(); clearInput() }
  Component.onCompleted: {
    if (lock === "pin") begin("unlock")
    else if (lock === "puk") begin("unblock")
  }
  Component.onDestruction: clearInput()
  Connections {
    target: page.provider
    function onSimControlsChanged() { if (!page.provider.simControls) page.invalidate() }
    function onVoiceBusyChanged() { if (page.provider.voiceBusy) page.invalidate() }
  }
  Component { id: transport; SimRequest {} }
  Timer { id: expiry; interval: 110000; onTriggered: page.finish("stale") }
  Timer { id: deadline; interval: 45000; onTriggered: page.finish(page.phase === "sending" ? "uncertain" : "failed") }
  Keys.onPressed: function(event) {
    if (event.isAutoRepeat) { event.accepted = true; return }
    if (event.key === Qt.Key_Escape) page.leave()
    else if (event.key === Qt.Key_Backspace) page.digit("erase")
    else if (event.key === Qt.Key_Enter || event.key === Qt.Key_Return) page.proceed()
    else if (/^[0-9]$/.test(event.text)) page.digit(event.text)
    else return
    event.accepted = true
  }

  component Action: Button {
    width: parent.width
    foreground: page.foreground
    fontFamily: page.fontFamily
    fontSize: Style.font.bodySmall
    focusable: true
    bordered: true
    opacity: enabled ? 1 : 0.5
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: if (enabled) clicked()
  }
  component Caption: Text {
    width: parent.width
    color: page.foreground
    font.family: page.fontFamily
    font.pixelSize: Style.font.bodySmall
    horizontalAlignment: Text.AlignHCenter
    wrapMode: Text.Wrap
    textFormat: Text.PlainText
  }
  Column {
    id: body
    width: page.width
    spacing: Style.space(10)
    Caption {
      font.pixelSize: Style.font.title
      font.bold: true
      text: page.t(page.action || "title")
    }
    Caption {
      objectName: "simPinMessage"
      text: page.phase === "entry" ? page.t("attempts").arg(page.attemptsLeft)
        : page.phase === "result" ? page.t(page.message)
        : page.choosing ? page.t(page.protectedSim ? "enabled" : "disabled") : page.t("working")
      color: page.phase === "entry" && page.attemptsLeft === 1 ? Commons.Color.urgent : page.foreground
    }
    Repeater {
      model: page.choosing ? (page.protectedSim ? ["change", "disable"] : ["enable"]) : []
      Action {
        required property string modelData
        objectName: "simAction-" + modelData
        text: page.t(modelData)
        onClicked: page.begin(modelData)
      }
    }
    Column {
      visible: page.phase === "entry"
      width: parent.width
      spacing: Style.space(8)
      Caption {
        text: page.t(page.step === 2 ? "repeat" : page.step === 1 ? "new" : page.puk ? "puk" : "current")
      }
      Caption {
        objectName: "simDots"
        font.pixelSize: Style.font.display
        font.letterSpacing: Style.space(4)
        text: page.digits.length ? "●".repeat(page.digits.length) : "—"
      }
      Grid {
        id: pad
        width: parent.width
        columns: 3
        spacing: Style.space(6)
        Repeater {
          model: ["1","2","3","4","5","6","7","8","9","","0","erase"]
          Action {
            required property string modelData
            objectName: "simKey-" + modelData
            opacity: modelData ? 1 : 0
            enabled: !!modelData
            focusable: false
            width: (pad.width - pad.spacing * 2) / 3
            height: Math.max(implicitHeight, Style.space(44))
            fontSize: Style.font.title
            text: modelData === "erase" ? "⌫" : modelData
            Accessible.name: modelData === "erase" ? page.t("erase") : text
            onClicked: page.digit(modelData)
          }
        }
      }
      Action {
        objectName: "simSubmit"
        text: page.t(page.last ? "confirm" : "next")
        enabled: page.valid
        active: enabled
        onClicked: page.proceed()
      }
    }
    Action {
      objectName: "simCancel"
      text: page.t(page.phase === "result" || page.choosing ? "back" : "cancel")
      onClicked: page.leave()
    }
  }
}
