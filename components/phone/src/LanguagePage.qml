pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The language of Phone, which Messages and Contacts follow: Omarchy's, or another.
Item {
    id: page
    objectName: "languagePage"

    required property real unit
    signal back()

    component Choice: SettingsRow {
        required property string code
        readonly property bool chosen: translator.choice === code
        objectName: "language-" + (code || "system")
        implicitHeight: (detail ? 64 : 56) * page.unit
        unit: page.unit
        glyph: chosen ? "\u{F043E}" : "\u{F043D}" // md-radiobox_marked, md-radiobox_blank
        glyphColor: chosen ? theme.accent : Qt.alpha(theme.foreground, 0.5)
        Accessible.role: Accessible.RadioButton
        Accessible.checked: chosen
        onClicked: translator.choice = code
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: qsTr("Language")
            showBack: true
            onBack: page.back()
        }
        ListView {
            id: list
            objectName: "languages"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: translator.languages
            header: Choice {
                width: list.width
                code: ""
                title: qsTr("Same as Omarchy A")
                detail: translator.nameOf(translator.systemLanguage)
            }
            delegate: Choice {
                required property var modelData
                width: list.width
                code: modelData.code
                title: modelData.name
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.margins: 20 * page.unit
            text: qsTr("Phone, Messages, Contacts and their notifications use this language.")
            wrapMode: Text.Wrap
            color: Qt.alpha(theme.foreground, 0.65)
            font.pixelSize: Math.round(14 * page.unit)
        }
    }
}
