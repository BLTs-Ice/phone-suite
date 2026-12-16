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
    readonly property bool standalone: Quickshell.env("SUITE_STANDALONE") === "1"
    readonly property bool integrated: !standalone || Quickshell.env("SUITE_SURFACES") === "1"

    function findItem(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        for (const child of item.children || []) {
            const match = findItem(child, name)
            if (match) return match
        }
        return null
    }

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
        sourceComponent: !root.standalone && host.page ? host.page.pageContent : null
    }
    Loader {
        id: bar
        active: !root.standalone && !!host.page
        sourceComponent: Cellular.BarSignal { bar: host.page ? host.page.bar : null }
    }
    PanelWindow {
        visible: root.standalone
        anchors { left: true; right: true; top: true }
        implicitHeight: 40
        Loader {
            id: installed
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            active: root.standalone && !!host.page
            source: active ? "plugins/panels/cellular/SuiteWidget.qml" : ""
            onLoaded: item.bar = host.page.bar
        }
    }
    Lock.StatusCluster { id: lockCluster; maxWidth: 390 }
    Component.onCompleted: {
        // The stock Network page supplies the shell's own bar interface.
        if (root.standalone) pages.open("omarchy.network")
        else control.openPage("mobile.data")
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
            const button = root.standalone ? installed.item : bar.item
            if (!button) return
            const panel = root.standalone ? root.findItem(button, "standaloneMobile") : host.page
            if (!panel) return
            if (root.standalone && !panel.opened) {
                if (button.visible && root.step === 0) button.openPage()
                return
            }
            const popup = root.standalone ? Array.from(panel.children).find(c => c.loadedContent) : null
            const content = root.standalone ? (popup ? popup.loadedContent : null) : view.item
            if (!content || !panel.opened) return
            if (root.step === 4) {
                if (state.maximumTechnology !== "4g" || state.simState !== "pin" ||
                    !state.simControls || state.registered || state.canChange || state.canSetRadio) return
                const action = root.findItem(content, "simSecurity")
                if (!action || !action.enabled || !action.visible) return
                action.clicked()
                root.step++
                return
            }
            if (root.step >= 5) {
                const pin = root.findItem(content, "simPinPage")
                if (!pin) return
                if (root.step === 5 && pin.phase === "entry" && pin.attemptsLeft === 3) {
                    for (const key of ["0", "0", "1", "2"]) root.findItem(pin, "simKey-" + key).clicked()
                    if (root.findItem(pin, "simDots").text !== "●●●●") return
                    const submit = root.findItem(pin, "simSubmit")
                    submit.clicked()
                    submit.clicked()
                    root.step++
                } else if (root.step === 6 && pin.phase === "result" && pin.message === "done" &&
                           !pin.digits && !pin.token && state.registered && state.canChange) {
                    pin.leave()
                    console.log("Mobile Data integration OK,", root.standalone ? "standalone bar popup" : "image bar",
                                root.integrated ? "with Control Center and lock indicator" : "with stock shell",
                                "and one masked SIM unlock")
                    Qt.quit()
                }
                return
            }
            if (!state.hardware || !state.modem || !state.registered || state.rat !== "4G" ||
                state.bars !== 3 || state.t("title") !== "Mobil Veri") return
            if (!button.visible) return
            const hasSignal = lockCluster.items.some(row => row.module === "cellular" && row.shown)
            const tile = control.focusables.find(c => c && c.focusKey === "cellular")
            if (root.integrated !== hasSignal || root.integrated !== !!tile) return
            if (root.integrated && (tile.page !== "mobile.data" || tile.title !== "Mobil Veri")) return
            if (root.step === 0 && state.canChange && !state.requested && !state.connected) {
                console.log("Ready D211", state.t("title"), state.maximumTechnology, state.bars)
                if (!root.integrated) {
                    panel.cursor = 0
                    content.activateRequested(0)
                    content.activateRequested(0)
                } else {
                    if (!tile.available || tile.on || !pages.open(tile.page) || host.page.moduleName !== "mobile.data") return
                    tile.activate()
                    tile.activate()
                    if (tile.available) { console.error("Duplicate action allowed"); Qt.quit(); return }
                }
                root.step++
            } else if (root.step === 1 && state.canChange && state.requested && state.connected && state.barLabel === "4G") {
                if (root.integrated && (!tile.on || !tile.available)) return
                console.log("Data on", state.barLabel)
                panel.cursor = 0
                content.activateRequested(0)
                content.activateRequested(0)
                root.step++
            } else if (root.step === 2 && state.canChange && !state.requested && !state.connected && state.barLabel === "") {
                if (root.integrated && (tile.on || !tile.available)) return
                console.log("Data off")
                panel.cursor = panel.generationIndex
                content.moveRequested(-1, 0)
                content.activateRequested(0)
                root.step++
            } else if (root.step === 3 && state.maximumTechnology === "3g" && state.canChange) {
                console.log("3G accepted")
                content.moveRequested(1, 0)
                content.activateRequested(0)
                root.step++
            }
        }
    }
}
