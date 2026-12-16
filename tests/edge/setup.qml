// Load the image's real registry and IPC implementation with an in-memory layout.
import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import "services"

ShellRoot {
    id: root
    property var config: ({})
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
