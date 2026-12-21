import QtQuick
import Zirah.Ui
import Zirah.App

// An answer's words, laid out as the boards show them: paragraphs, numbered
// steps in small purple circles, bullets, tables (board AIWindow "An answer")
// and commands in a box with Copy (a command is shown as text to copy, never run). A paragraph after the
// last step is quieter, like the boards' closing line. Plain text in, so
// nothing in an answer can draw or link anything else.
Column {
    id: answer
    property string text: ""
    property real fontSize: 13
    spacing: 8

    // **bold**, `code` and *slanted*, after the text is made safe
    function inline(s) {
        let h = s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        h = h.replace(/\*\*([^*]+)\*\*/g, "<b>$1</b>")
        h = h.replace(/`([^`]+)`/g, "<font face=\"" + Theme.t.monoFont + "\">$1</font>")
        h = h.replace(/(^|[\s(])\*([^*\s][^*]*)\*/g, "$1<i>$2</i>")
        return h
    }
    function parse(text) {
        // A model's thinking, when it shows it, isn't part of the answer
        const clean = text.replace(/<think>[\s\S]*?(<\/think>|$)/g, "").replace(/^\s+/, "")
        const out = []
        let para = [], code = null, table = null
        const flush = () => { if (para.length) { out.push({ kind: "p", text: para.join("<br>") }); para = [] } }
        const endTable = () => { if (table && table.rows.length) out.push(table); table = null }
        const cells = (line) => line.replace(/^\|/, "").replace(/\|\s*$/, "").split("|").map(c => inline(c.trim()))
        for (const raw of clean.split("\n")) {
            if (code !== null) {
                if (/^\s*```/.test(raw)) { out.push({ kind: "code", text: code.join("\n") }); code = null }
                else code.push(raw)
                continue
            }
            if (/^\s*```/.test(raw)) { flush(); endTable(); code = []; continue }
            const line = raw.trim()
            // | a | b |: a table; its |---| line only says where the head ends
            if (/^\|.*\|$/.test(line)) {
                flush()
                if (/^\|[\s:|-]+\|$/.test(line)) continue
                if (!table) table = { kind: "table", rows: [] }
                table.rows.push(cells(line))
                continue
            }
            endTable()
            if (line === "") { flush(); continue }
            let m = /^(\d{1,2})[.)]\s+(.*)$/.exec(line)
            if (m) { flush(); out.push({ kind: "step", n: m[1], text: inline(m[2]) }); continue }
            m = /^[-*•]\s+(.*)$/.exec(line)
            if (m) { flush(); out.push({ kind: "bullet", text: inline(m[1]) }); continue }
            m = /^#{1,4}\s+(.*)$/.exec(line)
            if (m) { flush(); out.push({ kind: "head", text: inline(m[1]) }); continue }
            para.push(inline(line))
        }
        if (code !== null) out.push({ kind: "code", text: code.join("\n") })
        endTable()
        flush()
        // After the last step, a closing line is quieter
        let lastStep = -1
        for (let i = 0; i < out.length; ++i) if (out[i].kind === "step" || out[i].kind === "bullet") lastStep = i
        for (let i = lastStep + 1; lastStep >= 0 && i < out.length; ++i) if (out[i].kind === "p") out[i].quiet = true
        return out
    }
    // Parsed at most once a frame while words stream in
    property var blocks: []
    property bool dirty: false
    onTextChanged: if (!dirty) { dirty = true; Qt.callLater(() => { dirty = false; blocks = parse(answer.text) }) }
    Component.onCompleted: blocks = parse(text)

    Repeater {
        model: answer.blocks
        delegate: Loader {
            required property var modelData
            width: answer.width
            sourceComponent: modelData.kind === "code" ? codeBlock : modelData.kind === "table" ? tableBlock
                           : (modelData.kind === "step" || modelData.kind === "bullet") ? stepBlock : textBlock
            property var block: modelData
        }
    }

    Component {
        id: textBlock
        Text {
            readonly property var block: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            text: block.text || ""
            textFormat: Text.StyledText
            wrapMode: Text.Wrap
            color: block.quiet ? Look.muted : Look.ink
            lineHeight: 1.18
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(block.kind === "head" ? answer.fontSize + 1 : answer.fontSize)
            font.weight: block.kind === "head" ? Font.DemiBold : Font.Normal
        }
    }
    Component {
        id: stepBlock
        Item {
            id: stepItem
            readonly property var block: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            implicitHeight: Math.max(stepText.implicitHeight, 22)
            Rectangle {
                visible: stepItem.block.kind === "step"
                x: 0; y: 1
                width: 20; height: 20
                radius: Look.square ? 0 : 10
                color: Look.mono ? Look.paper : Look.aiSoft
                border.width: Look.mono ? 1 : 0
                border.color: Look.ink
                Text {
                    anchors.centerIn: parent
                    text: stepItem.block.n || ""
                    color: Look.aiInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
            }
            Rectangle {
                visible: stepItem.block.kind === "bullet"
                x: 7; y: 8
                width: 6; height: 6
                radius: Look.square ? 0 : 3
                color: Look.aiMid
            }
            Text {
                id: stepText
                x: 29
                width: parent.width - 29
                text: stepItem.block.text || ""
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                color: Look.ink
                lineHeight: 1.18
                font.family: Theme.t.font; font.pixelSize: Theme.fs(answer.fontSize)
            }
        }
    }
    // A table: the head on a tint, lines between rows, columns as wide as their words need
    Component {
        id: tableBlock
        Rectangle {
            id: tableBox
            readonly property var block: parent ? parent.block : ({ rows: [] })
            readonly property var rows: block.rows || []
            readonly property int cols: rows.reduce((n, r) => Math.max(n, r.length), 0)
            // Each column's share, in letters: at least its longest word (no word
            // is broken while there's room), then as much of its longest cell
            // (at most 40) as the width allows
            readonly property real letter: Theme.fs(answer.fontSize - 0.5) * 0.6
            readonly property var shares: {
                const mins = [], prefs = []
                for (let c = 0; c < cols; ++c) {
                    let word = 3, cell = 4
                    for (const r of rows) {
                        const t = String(r[c] || "").replace(/<[^>]+>/g, "")
                        cell = Math.max(cell, t.length)
                        for (const w of t.split(/\s+/)) word = Math.max(word, w.length)
                    }
                    mins.push(word + 2)
                    prefs.push(Math.max(word + 2, Math.min(cell, 40)))
                }
                const sum = a => a.reduce((x, y) => x + y, 0)
                const room = Math.max(1, (width - 24) / letter), minSum = sum(mins), prefSum = sum(prefs)
                const w = room <= minSum ? mins : room >= prefSum ? prefs
                        : mins.map((m, i) => m + (prefs[i] - m) * (room - minSum) / Math.max(1, prefSum - minSum))
                const total = sum(w) || 1
                return w.map(x => x / total)
            }
            width: parent ? parent.width : 0
            implicitHeight: tableCol.implicitHeight
            radius: Look.ir
            color: "transparent"
            border.width: 1
            border.color: Look.line
            clip: true
            Column {
                id: tableCol
                width: parent.width
                Repeater {
                    model: tableBox.rows
                    delegate: Rectangle {
                        id: rowBox
                        required property var modelData
                        required property int index
                        width: tableCol.width
                        height: rowCells.implicitHeight + 14
                        color: index === 0 ? Look.quote : "transparent"
                        Rectangle { visible: rowBox.index > 0; width: parent.width; height: 1; color: Look.line }
                        Row {
                            id: rowCells
                            x: 12; y: 7
                            width: parent.width - 24
                            Repeater {
                                model: tableBox.cols
                                delegate: Text {
                                    required property int index
                                    width: rowCells.width * tableBox.shares[index]
                                    rightPadding: 10
                                    text: rowBox.modelData[index] || ""
                                    textFormat: Text.StyledText
                                    wrapMode: Text.Wrap
                                    color: Look.ink
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(answer.fontSize - 0.5)
                                    font.weight: rowBox.index === 0 || index === 0 ? Font.DemiBold : Font.Normal
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: codeBlock
        Rectangle {
            id: codeBox
            readonly property var block: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            implicitHeight: codeText.implicitHeight + 34
            radius: Look.ir
            color: Look.quote
            border.width: 1
            border.color: Look.line
            Text {
                id: codeText
                x: 10; y: 8
                width: parent.width - 20
                text: codeBox.block.text || ""
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: Look.ink
                font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                spacing: 4
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Shown to copy; nothing runs it")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                }
                IconButton {
                    implicitHeight: 22
                    icon: Look.icons.copy; iconSize: 12; label: qsTr("Copy"); tip: qsTr("Copy the command")
                    onClicked: Clipboard.copy(codeBox.block.text || "")
                }
            }
        }
    }
}
