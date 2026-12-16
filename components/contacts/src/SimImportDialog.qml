import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog
    objectName: "simImport"
    required property real unit
    readonly property var sim: backend.sim
    readonly property bool review: sim.phase === "review"
    signal fileRequested()

    anchors.centerIn: Overlay.overlay
    width: Math.min(440 * unit, parent.width - 24 * unit)
    height: Math.min(parent.height - 32 * unit, (review && sim.rows.length ? 560 : 290) * unit)
    padding: 16 * unit
    modal: true
    focus: true
    onAboutToHide: sim.cancel()
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.28)
        radius: theme.radius
    }
    Connections {
        target: dialog.sim
        function onImported() { dialog.close() }
    }

    contentItem: ColumnLayout {
        spacing: 6 * dialog.unit
        Label {
            Layout.fillWidth: true
            text: dialog.sim.phase === "idle" ? qsTr("Import Contacts") : qsTr("Import from SIM")
            font.bold: true
            font.pixelSize: 20 * dialog.unit
            wrapMode: Text.Wrap
        }
        Button {
            objectName: "importVCard"
            visible: dialog.sim.phase === "idle"
            Layout.fillWidth: true
            text: qsTr("Import a .vcf file")
            font.capitalization: Font.MixedCase
            onClicked: { dialog.close(); dialog.fileRequested() }
        }
        Button {
            objectName: "readSim"
            visible: dialog.sim.phase === "idle" || dialog.sim.phase === "error"
            Layout.fillWidth: true
            text: dialog.sim.phase === "idle" ? qsTr("Import from SIM") : qsTr("Try again")
            font.capitalization: Font.MixedCase
            onClicked: dialog.sim.start()
        }
        BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            running: dialog.sim.phase === "loading"
            visible: running
        }
        Label {
            Layout.fillWidth: true
            font.pixelSize: 14 * dialog.unit
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: dialog.sim.phase === "error" ? dialog.sim.message
                : dialog.sim.phase === "loading" ? qsTr("Reading SIM contacts…")
                : dialog.review ? qsTr("SIM slots used %1/%2 · Skipped %3").arg(dialog.sim.used).arg(dialog.sim.total).arg(dialog.sim.skipped)
                : qsTr("Copies contacts to this phone. The SIM stays unchanged.")
        }
        Label {
            visible: dialog.review && !dialog.sim.rows.length
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("No new contacts to import")
        }
        CheckBox {
            visible: dialog.review && dialog.sim.rows.length > 0
            text: qsTr("Select all")
            checked: dialog.sim.selected === dialog.sim.rows.length
            onClicked: dialog.sim.selectAll(checked)
        }
        ListView {
            id: entries
            objectName: "simRows"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: dialog.sim.rows
            delegate: CheckDelegate {
                id: row
                required property var modelData
                required property int index
                width: entries.width
                height: Math.max(58 * dialog.unit, contentItem.implicitHeight + 14 * dialog.unit)
                checked: dialog.sim.selected > 0 && dialog.sim.checked(index)
                onClicked: dialog.sim.select(index, checked)
                Accessible.name: modelData.name
                contentItem: Column {
                    spacing: 2 * dialog.unit
                    Repeater {
                        model: [row.modelData.name,
                                row.modelData.name === row.modelData.number ? "" : row.modelData.number,
                                row.modelData.emails, row.modelData.partial ? qsTr("Some email data could not be read") : ""]
                        Label {
                            required property int index
                            required property string modelData
                            width: Math.max(0, row.width - 76 * dialog.unit)
                            visible: text.length > 0
                            text: modelData
                            textFormat: Text.PlainText
                            font.pixelSize: (index === 0 ? 16 : 13) * dialog.unit
                            font.bold: index === 0
                            opacity: index === 0 ? 1 : 0.8
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "cancelSim"
                Layout.fillWidth: true
                text: qsTr("Cancel")
                flat: true
                font.capitalization: Font.MixedCase
                onClicked: dialog.close()
            }
            Button {
                objectName: "saveSim"
                visible: dialog.review && dialog.sim.rows.length > 0
                Layout.fillWidth: true
                enabled: dialog.sim.selected > 0
                highlighted: true
                text: qsTr("Import (%1)").arg(dialog.sim.selected)
                font.capitalization: Font.MixedCase
                onClicked: dialog.sim.save()
            }
        }
    }
}
