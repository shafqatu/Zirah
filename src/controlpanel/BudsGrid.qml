import QtQuick

// Cells of one width and one height, side by side or under each other when the
// page is narrow. Each cell sets width: grid.cell, height: grid.tall.
Grid {
    id: grid
    property int across: 3
    property real narrow: 540           // under this: half as many beside each other
    spacing: 10
    columns: width >= narrow ? across : Math.max(1, Math.floor(across / 2))
    readonly property real cell: Math.floor((width - (columns - 1) * spacing) / columns)
    readonly property real tall: {
        let h = 0
        for (const k of children) if (k.visible && k.implicitHeight) h = Math.max(h, k.implicitHeight)
        return h
    }
}
