// Load the image's real registry and IPC implementation with an in-memory layout.
import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import "services"
import "controlcenter" as Center
import "plugins/panels/cellular" as Cellular

ShellRoot {
    id: root
    property var config: ({})
    property bool keyboardVisible: false
    property QtObject controlCenter: QtObject {
        property var page: null
        property int pageRoom: 620
        property var modules: pages
        function showPage(panel) { page = panel; panel.hostShown = true }
        function leavePage(panel) { page = null; panel.hostShown = false }
    }
    Center.ControlCenterModules { id: pages; center: root.controlCenter; shell: root }
    Cellular.SuiteWidget { bar: root.controlCenter.page ? root.controlCenter.page.bar : null }
    Component.onCompleted: pages.open("omarchy.network")
    FileView {
        id: settings
        path: Quickshell.env("OMARCHY_PATH") + "/config/omarchy-ipad/shell.json"
        onLoaded: root.config = JSON.parse(text())
    }
    PluginRegistry {
        id: registry
        firstPartyDir: Quickshell.env("OMARCHY_PATH") + "/shell/plugins"
        shellConfigProvider: () => root.config
        shellConfigMutator: function(mutate) {
            const copy = JSON.parse(JSON.stringify(root.config))
            mutate(copy)
            root.config = copy
        }
    }
    ShellIpc {
        target: "shell"
        function ping(): string { return root.config.bar ? "ready" : "waiting" }
        function rescanPlugins(): void { registry.rescan() }
        function putBarWidget(id: string, placementJson: string): string {
            return registry.putBarWidget(id, JSON.parse(placementJson)) || "ok"
        }
        function layout(): string { return JSON.stringify(root.config.bar.layout) }
    }
}
