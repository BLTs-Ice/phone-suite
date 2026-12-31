import QtQuick
import Quickshell.Io

// One connection per private request, including each half of the SIM PIN
// exchange. Never send a secret in argv, through D-Bus or to the shell log.
Socket {
  id: wire
  property string pendingLine: ""
  property bool done: false
  signal reply(var result)

  function send(line) {
    pendingLine = line
    connected = true
  }
  function cancel() {
    done = true
    pendingLine = ""
    connected = false
  }
  function finish(result) {
    if (done) return
    cancel()
    reply(result)
  }
  onConnectionStateChanged: {
    if (connected && !done && pendingLine.length) {
      const line = pendingLine
      pendingLine = ""
      write(line + "\n")
      flush()
    } else if (!connected && !done) finish(null)
  }
  onError: finish(null)
  parser: SplitParser {
    splitMarker: "\n"
    onRead: function(data) {
      let result = null
      if (data.length < 2048 && data.startsWith("ok ")) {
        try { result = JSON.parse(data.slice(3)) } catch (_) {}
      }
      wire.finish(result)
    }
  }
}
