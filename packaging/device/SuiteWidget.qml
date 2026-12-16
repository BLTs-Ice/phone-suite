import QtQuick
import Quickshell
import qs.Commons
import "." as Cellular

// Adding qmldir to a running desktop does not necessarily invalidate an
// already loaded type. Setup requests a single in-process reload if needed.
Cellular.Standalone {
  id: widget
  function integration() {
    const modules = widget.center && widget.center.modules
    if (!modules || !modules.loaders) return "loading"
    return modules.loaders["mobile.data"] ? "ready" : "stock"
  }

  ShellIpc {
    target: "phone.suite"
    function status(): string { return widget.integration() }
    function refresh(): string {
      if (widget.integration() !== "stock") return widget.integration()
      // The desktop disables file reloads as soon as a lock is requested.
      // Honor that guard again when the deferred call actually runs.
      if (!Quickshell.watchFiles) return "deferred"
      Qt.callLater(function() {
        if (Quickshell.watchFiles && widget.integration() === "stock") Quickshell.reload(false)
      })
      return "refreshing"
    }
  }
}
