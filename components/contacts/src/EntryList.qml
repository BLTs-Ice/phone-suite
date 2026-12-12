import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The editor's numbers or addresses: one field each, its kind beside it (a
// tap cycles through the kinds), a button to remove it, and one to add more.
ColumnLayout {
    id: entries

    required property real unit
    required property ListModel model
    required property var kinds // [{type, label}]
    property string hint
    property string addText
    property int inputHints: Qt.ImhNone
    property string objectPrefix

    spacing: 8 * unit

    function kindLabel(type) {
        for (const kind of kinds)
            if (kind.type === type)
                return kind.label
        return kinds[kinds.length - 1].label
    }
    function nextKind(type) {
        for (let i = 0; i < kinds.length; ++i)
            if (kinds[i].type === type)
                return kinds[(i + 1) % kinds.length].type
        return kinds[0].type
    }

    Repeater {
        model: entries.model
        delegate: RowLayout {
            required property int index
            required property string type
            required property string value
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 4 * entries.unit

            Button {
                objectName: entries.objectPrefix + "Kind" + index
                Layout.preferredWidth: 96 * entries.unit
                flat: true
                text: entries.kindLabel(type)
                font.pixelSize: Math.round(14 * entries.unit)
                focusPolicy: Qt.NoFocus
                onClicked: entries.model.setProperty(index, "type", entries.nextKind(type))
            }
            FlatField {
                objectName: entries.objectPrefix + index
                Layout.fillWidth: true
                unit: entries.unit
                hint: entries.hint
                text: value
                inputMethodHints: entries.inputHints
                onTextEdited: entries.model.setProperty(index, "value", text)
            }
            GlyphButton {
                unit: entries.unit
                glyph: "\u{F0374}" // md-minus_circle_outline
                onClicked: entries.model.remove(index)
            }
        }
    }
    Button {
        objectName: entries.objectPrefix + "Add"
        flat: true
        text: entries.addText
        icon.color: theme.accent
        font.pixelSize: Math.round(15 * entries.unit)
        Material.foreground: theme.accent
        onClicked: entries.model.append({ type: entries.kinds[0].type, value: "" })
    }
}
