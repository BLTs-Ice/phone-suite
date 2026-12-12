import QtQuick

// One keypad key on the keyboard. Declared one per key in Main.qml rather
// than from a Repeater, so each is a child of the window that the
// screenshot harness can find.
Shortcut {
    required property string key
    signal typed(string key)

    sequence: key
    onActivated: typed(key)
}
