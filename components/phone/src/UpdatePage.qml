pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Which version is installed, whether there is a newer one, and the way to it.
Item {
    id: page
    objectName: "updatePage"

    required property real unit
    signal back()

    readonly property bool working: updates.phase === "downloading" || updates.phase === "installing"

    function why(problem) {
        return problem === "network" ? qsTr("GitHub could not be reached. Check the internet connection.")
             : problem === "call" ? qsTr("There is a call. Try again after it.")
             : problem === "password" ? qsTr("The password was not entered. Nothing was changed.")
             : problem === "busy" ? qsTr("The system is installing something else. Try again in a moment.")
             : problem === "check" && updates.unchecked ? qsTr("GitHub gave an answer that makes no sense. Try again later.")
             : problem === "check" ? qsTr("The download was not complete or not genuine. Nothing was changed.")
             : problem === "current" ? qsTr("This version is already installed.")
             : qsTr("The package could not be installed. The old version is still there.")
    }

    component Note: Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: Qt.alpha(theme.foreground, 0.65)
        font.pixelSize: Math.round(15 * page.unit)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PageHeader {
            unit: page.unit
            title: qsTr("Update")
            showBack: true
            onBack: page.back()
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: body.implicitHeight + 24 * page.unit
            boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: body
                x: 24 * page.unit
                width: parent.width - 48 * page.unit
                spacing: 10 * page.unit

                GlyphLabel {
                    Layout.fillWidth: true
                    Layout.topMargin: 16 * page.unit
                    text: updates.phase === "available" || updates.phase === "checking" || updates.phase === "unknown" || page.working ? "\u{F06B0}" // md-update
                          : updates.phase === "failed" ? "\u{F0026}" : "\u{F05E0}" // md-alert, md-check_circle
                    color: updates.phase === "failed" ? theme.colors.red ?? theme.accent : theme.accent
                    font.pixelSize: Math.round(56 * page.unit)
                }
                Label {
                    objectName: "updateTitle"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: updates.phase === "unknown" ? "Phone Suite " + updates.installed
                          : updates.phase === "checking" ? qsTr("Checking…")
                          : updates.phase === "available" ? qsTr("Version %1 is available").arg(updates.newest)
                          : updates.phase === "downloading" ? qsTr("Downloading…")
                          : updates.phase === "installing" ? qsTr("Installing…")
                          : updates.phase === "done" ? qsTr("Updated to %1").arg(updates.newest)
                          : updates.unchecked ? qsTr("Could not check for updates")
                          : updates.phase === "failed" ? qsTr("The update did not work")
                          : qsTr("Phone Suite is up to date")
                    font.bold: true
                    font.pixelSize: Math.round(21 * page.unit)
                }
                Note {
                    text: updates.phase === "available" ? qsTr("You have %1. The download is %2.").arg(updates.installed).arg(updates.size)
                          : page.working ? qsTr("Phone, Messages, Contacts and Mobile Data")
                          : updates.phase === "done" ? qsTr("Open the apps again to use the new version.")
                          : updates.phase === "failed" ? page.why(updates.problem)
                          : updates.phase === "latest" ? qsTr("Version %1. Last checked: %2").arg(updates.installed)
                                .arg(updates.checked.toLocaleString(Qt.locale(translator.language), Locale.ShortFormat))
                          : qsTr("Phone, Messages, Contacts and Mobile Data")
                }
                ProgressBar {
                    id: bar
                    Layout.fillWidth: true
                    Layout.topMargin: 8 * page.unit
                    visible: page.working
                    value: updates.progress
                    background: Rectangle {
                        implicitHeight: 8 * page.unit
                        radius: height / 2
                        color: Qt.alpha(theme.foreground, 0.12)
                    }
                    contentItem: Item {
                        Rectangle {
                            width: parent.width * bar.position
                            height: parent.height
                            radius: height / 2
                            color: theme.accent
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 8 * page.unit
                    visible: updates.phase === "available" && updates.news.length > 0
                    implicitHeight: news.implicitHeight + 28 * page.unit
                    radius: Math.max(theme.radius, 4) * page.unit
                    color: Qt.alpha(theme.foreground, 0.06)
                    ColumnLayout {
                        id: news
                        x: 16 * page.unit
                        y: 14 * page.unit
                        width: parent.width - 32 * page.unit
                        spacing: 8 * page.unit
                        Label {
                            text: qsTr("What's new")
                            color: theme.accent
                            font.bold: true
                            font.pixelSize: Math.round(14 * page.unit)
                        }
                        Repeater {
                            model: updates.news
                            delegate: RowLayout {
                                id: line
                                required property string modelData
                                Layout.fillWidth: true
                                spacing: 8 * page.unit
                                Label {
                                    Layout.alignment: Qt.AlignTop
                                    text: "•"
                                    color: theme.accent
                                    font.pixelSize: Math.round(15 * page.unit)
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: line.modelData
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    font.pixelSize: Math.round(15 * page.unit)
                                }
                            }
                        }
                    }
                }
                AbstractButton {
                    id: action
                    objectName: "updateAction"
                    Layout.fillWidth: true
                    Layout.topMargin: 12 * page.unit
                    visible: !page.working && updates.phase !== "checking"
                    implicitHeight: 52 * page.unit
                    focusPolicy: Qt.NoFocus
                    text: updates.phase === "available" ? qsTr("Update")
                          : updates.phase === "done" ? qsTr("Restart app")
                          : updates.phase === "failed" ? qsTr("Try again") : qsTr("Check for updates")
                    onClicked: updates.proceed()
                    background: Rectangle {
                        radius: Math.max(theme.radius, 4) * page.unit
                        color: Qt.alpha(theme.accent, action.down ? 0.8 : 1)
                    }
                    contentItem: Label {
                        text: action.text
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: theme.accentForeground
                        font.bold: true
                        font.pixelSize: Math.round(17 * page.unit)
                    }
                }
                Note {
                    visible: updates.phase === "available" || page.working
                    text: page.working ? qsTr("This takes about a minute. Do not turn the phone off.")
                          : qsTr("Your contacts, messages, calls, recordings and settings stay as they are.")
                    font.pixelSize: Math.round(13 * page.unit)
                }
            }
        }
        SettingsRow {
            objectName: "updateAutomatic"
            Layout.fillWidth: true
            Layout.bottomMargin: 8 * page.unit
            visible: updates.phase === "unknown" || updates.phase === "checking" || updates.phase === "latest" || updates.phase === "available"
            unit: page.unit
            glyph: updates.automatic ? "\u{F0132}" : "\u{F0131}" // md-checkbox_marked / _blank_outline
            glyphColor: updates.automatic ? theme.accent : Qt.alpha(theme.foreground, 0.5)
            title: qsTr("Check for updates automatically")
            detail: qsTr("Once a day. You get a notification. Nothing is installed by itself.")
            onClicked: updates.automatic = !updates.automatic
        }
    }
}
