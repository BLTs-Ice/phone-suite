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
    readonly property bool tablet: Quickshell.env("SUITE_TEST_TABLET") === "1"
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
    Timer {
        id: sizes
        readonly property var screens: [[320, 480], [480, 320], [320, 568], [568, 320],
            [375, 667], [667, 375], [432, 768], [768, 432], [375, 812], [812, 375],
            [414, 736], [736, 414], [414, 896], [896, 414], [768, 1024], [1024, 768], [810, 1080], [1080, 810],
            [834, 1112], [1112, 834], [834, 1194], [1194, 834], [1024, 1366], [1366, 1024]]
        property int index: 0
        property bool withTorch: false
        property bool done: false
        interval: 55
        repeat: true
        running: root.standalone && root.integrated && !done
        onTriggered: {
            if (!state.hardware) return
            if (!control.opened) { control.open(); return }
            const box = control.measuredCard
            const cells = control.focusables.filter(c => c && c.visible)
            if (control.torchAvailable !== withTorch) {
                control.torchAvailable = withTorch
                return
            }
            if (cells.length !== (withTorch ? 15 : 14)) return
            if (cells.some(c => c.focusKey === "torch") !== withTorch ||
                    !cells.some(c => c.focusKey === "cellular")) return
            const size = screens[index]
            for (const cell of cells) {
                const pos = cell.mapToItem(box, 0, 0)
                if (cell.height < 44 || cell.width < 44 || pos.x < 0 || pos.y < 0 ||
                        pos.x + cell.width > box.width + 0.5 || pos.y + cell.height > box.height + 0.5) {
                    console.error("Control outside card", size, cell.focusKey, pos, cell.width, cell.height, box.width, box.height)
                    Qt.quit()
                    return
                }
            }
            if (++index === screens.length) {
                console.log("Control Center sizes OK", screens.length, "torch", withTorch)
                if (!withTorch) {
                    withTorch = true
                    control.torchAvailable = true
                    index = 0
                    control.screenWidth = screens[0][0]
                    control.screenHeight = screens[0][1]
                    return
                }
                done = true
                if (!(control.inputHeight > 0)) {
                    console.error("Control Center did not accept input while open")
                    Qt.quit()
                    return
                }
                control.close()
                if (control.inputHeight !== 0) {
                    console.error("Control Center still captures input while closing")
                    Qt.quit()
                    return
                }
                console.log("Control Center released input")
                return
            }
            control.screenWidth = screens[index][0]
            control.screenHeight = screens[index][1]
        }
    }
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
            if (sizes.running) return
            // The panel has closed and Phone has opened its own page.
            if (root.step === 7) {
                if (state.simState || !state.registered || !state.canChange) return
                console.log("Mobile Data integration OK,", root.standalone ? "standalone bar popup" : "image bar",
                            root.integrated ? "with Control Center and lock indicator" : "with stock shell",
                            root.tablet ? "and SIM security in Mobile Data" : "and SIM security in Phone")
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
            if (root.tablet && root.step === 4) {
                if (!state.tablet || state.simInPhone || state.volteSupported || state.wifiCallingSupported) return
                if (state.maximumTechnology !== "4g" || state.simState !== "pin" || !state.simControls) return
                const action = root.findItem(content, "simSecurity")
                if (!action || !action.enabled || !action.visible) return
                action.clicked()
                if (!root.findItem(content, "simPinPage")) return
                root.step = 7
                return
            }
            if (root.step === 6) {
                if (!state.volteOn || !state.wifiCallingOn || state.maximumTechnology !== "4g" || state.simState !== "pin" ||
                    !state.simControls || state.registered || state.canChange || state.canSetRadio) return
                const action = root.findItem(content, "simSecurity")
                if (!action || !action.enabled || !action.visible || !state.simInPhone) return
                action.clicked()
                if (panel.opened || root.findItem(content, "simPinPage")) return
                root.step++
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
                const network = root.findItem(content, "signalNetwork")
                const expected = state.s.ims === "wificalling" ? "Example Mobile WiFi" : "Example Mobile"
                if (!network || network.text !== expected) return
                console.log("Ready", Quickshell.env("SUITE_TEST_BOARD"), state.t("title"), state.maximumTechnology, state.bars)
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
            } else if (root.step === 4 && state.maximumTechnology === "4g" && state.canSetIms("volte")) {
                panel.cursor = panel.volteIndex
                content.activateRequested(0)
                root.step++
            } else if (root.step === 5 && state.volteOn && state.canSetIms("wifi")) {
                panel.cursor = panel.wifiIndex
                content.activateRequested(0)
                root.step++
            }
        }
    }
}
