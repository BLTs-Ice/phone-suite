pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    objectName: "speechModelsPage"

    required property real unit
    readonly property var models: recordings.models
    readonly property bool busy: recordings.transcript.busy
    signal back()
    Component.onCompleted: models.refresh()

    function errorMessage(code) {
        if (code === "invalid")
            return qsTr("The download was not complete or not genuine. Nothing was changed.")
        if (code === "space")
            return qsTr("Storage is almost full.")
        if (code === "storage")
            return qsTr("Could not change the files on this phone.")
        if (code === "settings")
            return qsTr("The setting could not be saved.")
        return qsTr("Could not download the model. Check your connection and try again.")
    }

    component Note: Label {
        Layout.fillWidth: true
        Layout.leftMargin: 20 * page.unit
        Layout.rightMargin: 20 * page.unit
        Layout.topMargin: 8 * page.unit
        Layout.bottomMargin: 12 * page.unit
        wrapMode: Text.Wrap
        color: Qt.alpha(theme.foreground, 0.75)
        font.pixelSize: Math.round(15 * page.unit)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PageHeader {
            unit: page.unit
            title: qsTr("Speech models")
            showBack: true
            onBack: page.back()
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: column.implicitHeight
            ColumnLayout {
                id: column
                width: parent.width
                spacing: 0
                Note {
                    text: qsTr("Tap to download a multilingual Whisper model. Recordings and transcripts stay on this phone.")
                }
                Repeater {
                    model: page.models.catalog
                    delegate: SettingsRow {
                        id: option
                        required property var modelData
                        readonly property string name: modelData.name
                        readonly property bool installed: page.models.installed.includes(name)
                        readonly property bool selected: page.models.selected === name
                        readonly property bool loading: page.models.downloading === name
                        objectName: "speechModel-" + name
                        unit: page.unit
                        Layout.fillWidth: true
                        enabled: loading || (!page.busy && !page.models.downloading)
                        glyph: loading ? "\u{F0156}" : !installed ? "\u{F01DA}"
                             : selected ? "\u{F043E}" : "\u{F043D}"
                        glyphColor: installed && !selected ? Qt.alpha(theme.foreground, 0.5) : theme.accent
                        Accessible.name: loading ? qsTr("Cancel") : installed ? title
                                         : qsTr("Download %1").arg(title)
                        Accessible.checked: selected
                        title: name + " · " + (loading ? page.models.progress + "%" : qsTr("%1 MB").arg(modelData.megabytes))
                        detail: loading ? qsTr("Downloading…") + " · " + qsTr("Cancel")
                              : name === "Base" ? qsTr("Fastest, uses the least memory")
                              : name === "Small" ? qsTr("More accurate than Base, takes longer")
                              : qsTr("Slowest, needs the most memory")
                        onClicked: {
                            if (loading)
                                page.models.cancel()
                            else if (installed)
                                page.models.choose(name)
                            else
                                page.models.download(name)
                        }
                        GlyphButton {
                            objectName: "removeModel-" + option.name
                            visible: option.installed
                            Accessible.name: qsTr("Delete the %1 model").arg(option.name)
                            Layout.rightMargin: 8 * page.unit
                            unit: page.unit
                            glyph: "\u{F01B4}"
                            onClicked: {
                                confirm.name = option.name
                                confirm.open()
                            }
                        }
                    }
                }
                Note {
                    visible: page.busy
                    text: qsTr("Transcribing…")
                }
                Note {
                    visible: page.models.problem !== ""
                    text: page.errorMessage(page.models.problem)
                    color: theme.colors.red || "#e06c75"
                }
            }
        }
    }
    AskPopup {
        id: confirm
        property string name
        objectName: "confirmRemoveModel"
        unit: page.unit
        title: qsTr("Delete the %1 model").arg(name)
        text: qsTr("Your saved transcripts will stay on this phone.")
        action: qsTr("Delete")
        dangerous: true
        onAccepted: page.models.remove(name)
    }
}
