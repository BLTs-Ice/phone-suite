// The image supplies every component below. Only the display and modem are simulated.
import QtQuick
import Quickshell
import "plugins/panels/cellular" as Cellular
import "controlcenter" as Center
import "plugins/status" as Lock

ShellRoot {
    id: root
    property int step: 0
    property int ticks: 0

    Cellular.Status { id: state }
    Center.ControlCenter { id: control; modules: pages; shell: null }
    Center.ControlCenterModules {
        id: pages
        shell: null
        center: host
    }
    QtObject {
        id: host
        property int pageRoom: 620
        property var page: null
        function showPage(p) { page = p; p.hostShown = true }
        function leavePage(p) { p.hostShown = false; page = null }
    }
    Loader {
        id: view
        width: 390
        height: 620
        sourceComponent: host.page ? host.page.pageContent : null
    }
    Loader {
        id: bar
        active: !!host.page
        sourceComponent: Cellular.BarSignal { bar: host.page ? host.page.bar : null }
    }
    Lock.StatusCluster { id: lockCluster; maxWidth: 390 }
    Component.onCompleted: {
        control.openPage("mobile.data")
    }
    Timer {
        interval: 90
        running: true
        repeat: true
        onTriggered: {
            if (++root.ticks > 200) {
                console.error("Timeout at", root.step, state.t("title"), state.hardware, state.registered,
                              state.dataOn, state.pending, state.maximumTechnology, state.bars)
                Qt.quit()
                return
            }
            if (!state.hardware || !state.modem || !state.registered || state.rat !== "4G" ||
                state.bars !== 3 || state.t("title") !== "Mobil Veri") return
            if (!view.item || !host.page || !bar.item || !bar.item.visible || !host.page.opened ||
                !lockCluster.items.some(row => row.module === "cellular" && row.shown)) return
            const tile = control.focusables.find(c => c && c.focusKey === "cellular")
            if (!tile || tile.page !== "mobile.data" || tile.title !== "Mobil Veri") return
            if (root.step === 0 && state.canChange && !state.requested && !state.connected) {
                console.log("Ready D211", state.t("title"), state.maximumTechnology, state.bars)
                if (!tile.available || tile.on) return
                // A second activation before the status acknowledgement must be ignored.
                tile.activate()
                tile.activate()
                if (tile.available) { console.error("Duplicate action allowed"); Qt.quit(); return }
                root.step++
            } else if (root.step === 1 && state.canChange && state.requested && state.connected && state.barLabel === "4G") {
                if (!tile.on || !tile.available) return
                console.log("Data on", state.barLabel)
                host.page.cursor = 0
                view.item.activateRequested(0)
                view.item.activateRequested(0)
                root.step++
            } else if (root.step === 2 && state.canChange && !state.requested && !state.connected && state.barLabel === "") {
                if (tile.on || !tile.available) return
                console.log("Data off")
                host.page.cursor = host.page.generationIndex
                view.item.moveRequested(-1, 0)
                view.item.activateRequested(0)
                root.step++
            } else if (root.step === 3 && state.maximumTechnology === "3g" && state.canChange) {
                console.log("3G accepted")
                view.item.moveRequested(1, 0)
                view.item.activateRequested(0)
                root.step++
            } else if (root.step === 4 && state.maximumTechnology === "4g" && state.canChange) {
                console.log("Control Center, bar and lock indicator OK")
                Qt.quit()
            }
        }
    }
}
