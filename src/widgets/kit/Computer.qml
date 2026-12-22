import QtQuick
import Zirah.Ui

// This computer, from the host (needs reads: ["computer"]): cpu (0–100),
// cpuHistory (the last 30, one each 2 s, oldest first), memoryUsed and
// memoryTotal (bytes), memoryText ("5.1 / 16 GB").
QtObject {
    readonly property var _c: WidgetFeed.computer || ({})
    readonly property real cpu: Math.max(0, Math.min(100, Number(_c.cpu) || 0))
    readonly property var cpuHistory: {
        const out = []
        const h = _c.cpuHistory
        if (h) for (let i = Math.max(0, h.length - 30); i < h.length; ++i) out.push(Number(h[i]) || 0)
        return out
    }
    readonly property real memoryUsed: Math.max(0, Number(_c.memoryUsed) || 0)
    readonly property real memoryTotal: Math.max(0, Number(_c.memoryTotal) || 0)
    readonly property string memoryText: memoryTotal > 0
        ? Say.digits(qsTr("%1 / %2 GB").arg((memoryUsed / 1073741824).toFixed(1)).arg(Math.round(memoryTotal / 1073741824)))
        : ""
}
