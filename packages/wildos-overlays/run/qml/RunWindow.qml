pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import WildOS.UI as UI
import org.wildos.overlays
import org.wildos.shell as WildOS

// The Run box (Win+R), laid out as Windows 11's: what to type, the Open
// box with what was run before under its arrow, Run as administrator, then
// OK, Cancel and Browse. It opens in the bottom left corner above Start, in
// the flyouts' glass, and closes on Escape, on Cancel, on Win+R again or
// when another window is clicked. Enter runs what is typed and
// Ctrl+Shift+Enter runs it as administrator, as on Windows.
Window {
    id: box

    property bool wasActive: false
    property string error: ""
    // The list under the Open box: what was run before (its arrow, or the
    // down arrow key) or what starts with what is typed.
    property var items: []
    property bool listOpen: false
    property int current: -1
    // The arrow keys put the entry they reach in the box; that must not
    // count as typing.
    property bool picking: false

    readonly property string edge: WildOS.TaskbarStyle.edge
    // The docked bar is its size; the floating pills stand 10px taller and
    // 14px off the screen edge.
    readonly property int bar: WildOS.TaskbarStyle.floating ? WildOS.TaskbarStyle.shownSize + 24 : WildOS.TaskbarStyle.shownSize

    function run(admin: bool): void {
        const text = field.text.trim();
        if (text.length === 0) {
            return;
        }
        listOpen = false;
        error = RunApp.run(text, admin || adminBox.checked);
        if (error.length > 0) {
            field.forceActiveFocus();
        }
    }

    function showHistory(): void {
        items = RunApp.history;
        current = -1;
        listOpen = items.length > 0;
    }

    function pick(index: int): void {
        current = index;
        picking = true;
        field.text = items[index];
        field.cursorPosition = field.text.length;
        picking = false;
    }

    width: 440
    height: content.implicitHeight + 40
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | (placement.wayland ? 0 : Qt.Tool)
    title: qsTr("Run")
    visible: false

    OverlayPlacement {
        id: placement
        window: box
        edges: OverlayPlacement.Bottom | OverlayPlacement.Left
        fromScreenEdge: true
        marginLeft: (box.edge === "left" ? box.bar : 0) + 14
        marginBottom: (box.edge === "bottom" ? box.bar : 0) + 14
        layer: OverlayPlacement.Overlay
        keyboard: OverlayPlacement.OnDemand
        slideFrom: UI.Style.reducedMotion ? OverlayPlacement.NoEdge : OverlayPlacement.Bottom
        scope: "wildos-rundialog"
    }

    UI.WindowFrame {
        window: box
        radius: UI.Style.radius2xl
        shadowColor: UI.Style.shadowFlyout
    }

    Connections {
        target: RunApp
        function onShownChanged(): void {
            if (RunApp.shown) {
                // It opens on what was run last, selected, as on Windows.
                if (box.error.length === 0 && RunApp.history.length > 0) {
                    box.picking = true;
                    field.text = RunApp.history[0];
                    box.picking = false;
                }
                box.listOpen = false;
                adminBox.checked = false;
                box.wasActive = false;
                box.visible = true;
                box.requestActivate();
                field.forceActiveFocus();
                field.selectAll();
            } else {
                box.visible = false;
                box.error = "";
            }
        }
        function onFailed(text: string, message: string): void {
            box.picking = true;
            field.text = text;
            box.picking = false;
            box.error = message;
            field.selectAll();
        }
        function onBrowsingChanged(): void {
            if (RunApp.browsing) {
                box.visible = false;
            } else if (RunApp.shown) {
                box.wasActive = false;
                box.visible = true;
                box.requestActivate();
                field.forceActiveFocus();
            }
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: !field.activeFocus
        onActivated: RunApp.shown = false
    }

    onActiveChanged: {
        if (active) {
            wasActive = true;
        } else if (wasActive && visible && !RunApp.browsing) {
            RunApp.shown = false;
        }
    }

    FileDialog {
        id: browser
        title: qsTr("Browse")
        currentFolder: RunApp.homeUrl()
        fileMode: FileDialog.OpenFile
        onAccepted: {
            box.picking = true;
            field.text = RunApp.quotedPath(selectedFile);
            box.picking = false;
            box.error = "";
            RunApp.browsing = false;
        }
        onRejected: RunApp.browsing = false
    }

    Rectangle {
        anchors.fill: parent
        radius: UI.Style.radius2xl
        color: UI.Style.glassPanel
        border.width: 1
        border.color: UI.Style.borderGlass
    }

    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 20
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Rectangle {
                Layout.alignment: Qt.AlignTop
                implicitWidth: 36
                implicitHeight: 36
                radius: UI.Style.radiusMd
                color: UI.Style.accentTint
                border.width: 1
                border.color: UI.Style.accentBorder

                UI.Icon {
                    anchors.centerIn: parent
                    name: "menu-run"
                    size: 20
                    color: UI.Style.accent
                }
            }

            UI.Label {
                Layout.fillWidth: true
                size: 13
                wrapMode: Text.Wrap
                text: qsTr("Type the name of a program, folder, document or internet resource, and Wild OS will open it for you.")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            UI.Label {
                size: 13
                text: qsTr("Open:")
            }

            UI.TextField {
                id: field
                Layout.fillWidth: true
                accessibleName: qsTr("Open")
                escapeClears: false
                error: box.error.length > 0
                focus: true

                trailing: UI.IconButton {
                    width: 28
                    height: 28
                    iconName: "chevron-down"
                    tip: qsTr("Recent")
                    visible: RunApp.history.length > 0
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        if (box.listOpen) {
                            box.listOpen = false;
                        } else {
                            box.showHistory();
                        }
                        field.forceActiveFocus();
                    }
                }

                onTextChanged: {
                    if (box.picking) {
                        return;
                    }
                    box.error = "";
                    box.items = RunApp.complete(text);
                    box.current = -1;
                    box.listOpen = box.items.length > 0;
                }

                // The text field has an Escape handler of its own, and while
                // there is one onPressed isn't told about the key.
                Keys.onEscapePressed: {
                    if (box.listOpen) {
                        box.listOpen = false;
                    } else {
                        RunApp.shown = false;
                    }
                }
                Keys.onPressed: event => {
                    const ctrlShift = (event.modifiers & Qt.ControlModifier) !== 0 && (event.modifiers & Qt.ShiftModifier) !== 0;
                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        box.run(ctrlShift);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Down) {
                        if (!box.listOpen) {
                            box.showHistory();
                        }
                        if (box.items.length > 0) {
                            box.pick(Math.min(box.current + 1, box.items.length - 1));
                        }
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Up && box.listOpen) {
                        if (box.current > 0) {
                            box.pick(box.current - 1);
                        }
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Delete && (event.modifiers & Qt.ShiftModifier) && box.listOpen && box.current >= 0) {
                        // Shift+Delete takes an entry out of the list, as on Windows.
                        RunApp.forget(box.items[box.current]);
                        box.showHistory();
                        event.accepted = true;
                    }
                }
            }
        }

        Rectangle {
            id: list
            Layout.fillWidth: true
            visible: box.listOpen
            implicitHeight: Math.min(rows.contentHeight, 6 * 32) + 8
            radius: UI.Style.radiusMd
            color: UI.Style.surfaceRaised
            border.width: 1
            border.color: UI.Style.borderGlass

            ListView {
                id: rows
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                model: box.items
                currentIndex: box.current
                boundsBehavior: Flickable.StopAtBounds

                delegate: Rectangle {
                    id: row
                    required property string modelData
                    required property int index

                    width: rows.width
                    height: 32
                    radius: UI.Style.radiusSm
                    color: index === box.current ? UI.Style.surfaceSelected : hover.hovered ? UI.Style.surfaceHover : "transparent"

                    UI.Label {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: Text.AlignVCenter
                        size: 13
                        elide: Text.ElideMiddle
                        text: row.modelData
                    }

                    HoverHandler {
                        id: hover
                    }

                    TapHandler {
                        onTapped: {
                            box.pick(row.index);
                            box.listOpen = false;
                            field.forceActiveFocus();
                        }
                        onDoubleTapped: box.run(false)
                    }
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: box.error.length > 0
            size: 13
            wrapMode: Text.Wrap
            color: UI.Style.danger
            text: box.error
        }

        UI.CheckBox {
            id: adminBox
            text: qsTr("Run as administrator")

            UI.Tooltip {
                text: qsTr("Or press Ctrl+Shift+Enter")
                visible: adminBox.hovered
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            UI.Button {
                kind: "primary"
                text: qsTr("OK")
                enabled: field.text.trim().length > 0
                onClicked: box.run(false)
            }

            UI.Button {
                text: qsTr("Cancel")
                onClicked: RunApp.shown = false
            }

            UI.Button {
                text: qsTr("Browse…")
                onClicked: {
                    box.listOpen = false;
                    RunApp.browsing = true;
                    browser.open();
                }
            }
        }
    }
}
