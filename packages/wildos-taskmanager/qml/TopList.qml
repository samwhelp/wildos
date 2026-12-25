import QtQuick
import WildOS.TaskManager
import WildOS.UI as UI

// "Using the most CPU" (TaskManagerPerf.dc): a 0.04 card, radius 10, with
// the three entries using a resource most, each with its icon, a 90px bar
// of its share and the amount in 12px.
Rectangle {
    id: card

    property string title
    property string metric
    property real total: 1
    property color colour: UI.Style.accent
    readonly property var entries: SystemStats.revision >= 0 && metric.length > 0 ? Processes.top(metric, 3) : []
    // True when the list is the fd-holder fallback (no engine times): the share
    // bar is replaced by a "uses this card" note.
    readonly property bool holderColumn: entries.some(e => e.holder === true)

    function amount(value) {
        // "gpu" and a later card's "gpu1", "gpu2", ... all read as a percentage.
        if (metric === "cpu" || metric.startsWith("gpu")) {
            return Format.cpu(value);
        }
        switch (metric) {
        case "memory":
        case "winmode":
            return Format.memory(value);
        case "disk":
            return Format.disk(value);
        case "network":
            return Format.network(value);
        }
        return "";
    }

    implicitHeight: column.implicitHeight + 24
    radius: 10
    color: UI.Style.surfaceRest

    Column {
        id: column
        x: 14
        y: 12
        width: parent.width - 28
        spacing: 8

        UI.Label {
            width: parent.width
            text: card.title
            size: 12
            font.weight: UI.Style.weightSemiBold
            color: UI.Style.inkStatus
        }

        UI.Label {
            visible: card.entries.length === 0
            width: parent.width
            text: qsTr("Nothing is using it right now.")
            size: 12
            color: UI.Style.inkMuted
        }

        // Shown with the holder fallback: the driver gives no per-app engine
        // times for this card's workload, so the apps holding it are listed
        // without a share.
        UI.Label {
            visible: card.holderColumn
            width: parent.width
            text: qsTr("The driver doesn't report how busy each app is, so these are the apps holding the card open.")
            size: 11
            wrapMode: Text.WordWrap
            color: UI.Style.inkMuted
        }

        Repeater {
            model: card.entries.length

            Item {
                required property int index
                readonly property var modelData: card.entries[index] || ({})
                // A holder: the driver reports no engine time for it, so it has
                // no share to show, it is listed as using the card, not a %.
                readonly property bool holder: modelData.holder === true
                width: column.width
                height: Math.max(16, nameColumn.implicitHeight)

                AppIcon {
                    width: 16
                    height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    icon: modelData.icon
                }

                // Widths resolve right-to-left: the value label takes what its
                // text needs (anchored right), the share bar a fixed 90px column
                // to its left (only when a share is shown), and the name the rest,
                // eliding if it does not fit. A holder row has no bar, so its
                // name reaches closer to the value.
                readonly property real valueWidth: Math.max(40, valueLabel.implicitWidth)
                readonly property real barWidth: card.holderColumn ? 0 : 90
                readonly property real nameWidth: Math.max(0, parent.width - 26 - 10 - barWidth - 10 - valueWidth)

                // The name, with the graphics memory the app holds on this
                // card beneath it. The driver reports that memory even for
                // workloads it gives no engine times for (a compute workload),
                // so the line appears on every card where the figure is known.
                Column {
                    id: nameColumn
                    x: 26
                    width: nameWidth
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 0

                    UI.Label {
                        width: parent.width
                        text: modelData.name
                        size: 12
                        elide: Text.ElideRight
                    }

                    UI.Label {
                        visible: modelData.vram >= 1048576
                        width: parent.width
                        text: qsTr("%1 graphics memory").arg(Format.vram(modelData.vram))
                        size: 11
                        elide: Text.ElideRight
                        color: UI.Style.inkMuted
                    }
                }

                Rectangle {
                    visible: !card.holderColumn
                    x: parent.width - valueWidth - 10 - 90
                    anchors.verticalCenter: parent.verticalCenter
                    width: 90
                    height: 4
                    radius: 2
                    color: UI.Style.tone(0.1)

                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, modelData.value / Math.max(card.total, 0.0001)))
                        height: parent.height
                        radius: 2
                        color: card.colour
                    }
                }

                UI.Label {
                    id: valueLabel
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: valueWidth
                    horizontalAlignment: Text.AlignRight
                    text: holder ? qsTr("uses this card") : card.amount(modelData.value)
                    size: 12
                    font.features: { "tnum": 1 }
                }
            }
        }
    }
}
