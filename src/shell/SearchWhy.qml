import QtQuick
import Zirah.Ui
import Zirah.Shell

// The right half of the search box for something found by meaning (canvas
// boards SearchMeaning): a document with your words next to its closest part
// and the words it hasn't got, a photo with what it was found by, and a file
// in the field with the others like it. Everything shown is the index's copy
// (the sealed reader's): the shell opens no file itself.
Item {
    id: pane
    property var view: null
    property var row: null
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property color ink: view ? view.meaningInk : t.text
    readonly property color soft: view ? view.meaningSoft : "transparent"
    readonly property var like: view ? view.like : null
    readonly property var m: Search.meaning || ({})
    // What the service says about the picked one; the row's own words until then
    readonly property var w: row && Search.why.path === row.path ? Search.why : ({})
    readonly property var r: row || ({})
    readonly property bool photo: r.kind === "photo"
    readonly property bool means: r.kind === "means"
    readonly property int close: w.closeness || r.closeness || 0

    function day(secs, time) { return secs ? Say.date(new Date(secs * 1000), time ? "d MMMM yyyy, HH:mm" : "d MMMM yyyy") : "" }

    component Small: Text { color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11) }
    component Sheet: Rectangle {
        radius: pane.square ? 0 : 9
        color: pane.mono ? "#FFFFFF" : pane.t.cardBg
        border.width: pane.mono ? 1.5 : 1
        border.color: pane.mono ? "#000000" : pane.t.cardBorder
    }
    // How close, as three rising bars and in words
    component Close: Row {
        property int n: 0
        visible: n > 0
        spacing: 7
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: parent.n >= 3 ? qsTr("Very close") : parent.n === 2 ? qsTr("Close", "how near in meaning, not shutting something") : qsTr("Fairly close")
            color: pane.ink; font.family: pane.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        }
        Row {
            id: bars
            anchors.verticalCenter: parent.verticalCenter
            height: 14
            spacing: 2
            Repeater {
                model: 3
                delegate: Rectangle {
                    required property int index
                    readonly property bool on: index < bars.parent.n
                    anchors.bottom: parent.bottom
                    width: 4; height: 6 + index * 4
                    color: on ? pane.ink : "transparent"
                    border.width: on ? 0 : 1; border.color: pane.t.muted
                }
            }
        }
    }
    component Fact: Item {
        id: fact
        property string path: ""
        property color hue: "#7C3AED"
        property string title: ""
        property string text: ""
        property bool first: false
        width: parent.width; height: Math.max(48, factWords.height + 14)
        Rectangle { visible: !fact.first; width: parent.width; height: 1; color: pane.t.divider }
        Rectangle {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 28; radius: pane.square ? 0 : 7
            color: pane.mono ? "#FFFFFF" : Qt.alpha(fact.hue, pane.t.dark ? 0.28 : 0.13)
            border.width: pane.mono ? 1 : 0; border.color: "#000000"
            PathIcon { anchors.centerIn: parent; size: 16; path: fact.path; color: pane.mono ? "#000000" : pane.t.dark ? Qt.lighter(fact.hue, 1.6) : fact.hue }
        }
        Column {
            id: factWords
            x: 52; width: parent.width - 64
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { width: parent.width; wrapMode: Text.Wrap; text: fact.title; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Small { width: parent.width; wrapMode: Text.Wrap; text: fact.text }
        }
    }
    component Bubble: Rectangle {
        property alias words: bubbleText.text
        property bool mine: false
        property int most: 2
        radius: pane.square ? 0 : 12
        color: mine ? (pane.mono ? "#000000" : pane.t.style === "glass" || pane.t.dark ? Qt.darker(pane.t.accent, 1.5) : pane.t.accent) : pane.mono ? "#FFFFFF" : pane.soft
        border.width: mine ? 0 : 1
        border.color: pane.mono ? "#000000" : Qt.alpha(pane.ink, 0.35)
        implicitHeight: bubbleText.implicitHeight + 16
        Text {
            id: bubbleText
            x: 12; y: 8; width: parent.width - 24
            wrapMode: Text.Wrap; elide: Text.ElideRight; maximumLineCount: parent.most
            color: parent.mine ? "#FFFFFF" : pane.mono ? "#000000" : pane.t.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
    }
    // ≈, as two lines
    component Alike: PathIcon { size: 22; lineWidth: 2.4; color: pane.ink; path: "M3 9h18 M3 15h18" }

    Row {
        id: buttons
        anchors.bottom: parent.bottom; anchors.right: parent.right
        visible: pane.row !== null
        spacing: 8
        FButton { visible: !pane.like; text: qsTr("Find similar"); onClicked: pane.view.launcher.findSimilar(pane.r.path) }
        FButton {
            id: showBtn
            text: qsTr("Show in Files"); onClicked: pane.view.activate(pane.row, true)
            HoverHandler { id: showHover }
            HoverTip { target: showBtn; hovered: showHover.hovered; text: showBtn.text + " (Ctrl+Enter)" }
        }
        FButton {
            id: openBtn
            primary: true; text: qsTr("Open"); onClicked: pane.view.activate(pane.row, false)
            HoverHandler { id: openHover }
            HoverTip { target: openBtn; hovered: openHover.hovered; text: openBtn.text + " (Enter)" }
        }
    }

    // ---- a document ------------------------------------------------------------------------------
    Item {
        id: doc
        visible: pane.means
        width: parent.width; height: buttons.y - 12
        readonly property bool pdf: pane.r.filter === "pdf"
        readonly property var p: pane.like ? (Search.preview.path === pane.r.path ? Search.preview : ({})) : pane.w
        Row {
            id: head
            width: parent.width; height: 46
            spacing: 12
            SearchBadge { anchors.verticalCenter: parent.verticalCenter; size: 38; name: pane.r.name || ""; filter: pane.r.filter || ""; thumb: "" }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 50 - docClose.width - 12
                Text { width: parent.width; elide: Text.ElideMiddle; text: pane.r.name || ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Small {
                    width: parent.width; elide: Text.ElideRight
                    text: [pane.r.where || "", pane.r.pages > 1 ? qsTr("%1 pages").arg(pane.r.pages) : "", pane.r.inName ? qsTr("in %1").arg(pane.r.inName) : pane.day(pane.r.at || pane.r.mtime, false)].filter(x => x).join(" · ")
                }
            }
            Close { id: docClose; anchors.verticalCenter: parent.verticalCenter; n: pane.close }
        }
        // Your words, and the part that means the same
        Item {
            id: bubbles
            y: head.height + 10
            width: parent.width
            height: Math.max(mine.height, theirs.height)
            readonly property string closest: pane.w.mark || String(pane.r.snippet || "").replace(/^[^\u0001]*\u0001?/, "").replace(/\u0002.*$/, "").replace(/\s+/g, " ")
            Bubble {
                id: mine
                mine: true
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min((parent.width - 46) * 0.42, implicitWords + 26)
                readonly property real implicitWords: mineSize.advanceWidth
                height: implicitHeight
                words: pane.like ? pane.like.name : (pane.w.yourWords || (pane.view ? pane.view.query : ""))
                TextMetrics { id: mineSize; font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; text: mine.words }
            }
            Alike { id: alike; anchors.verticalCenter: parent.verticalCenter; x: mine.width + 12 }
            Bubble {
                id: theirs
                anchors.verticalCenter: parent.verticalCenter
                x: alike.x + alike.width + 12; width: parent.width - x
                height: implicitHeight
                words: pane.like ? (pane.r.name || "") : "“" + bubbles.closest + "”"
            }
        }
        Text {
            id: why
            y: bubbles.y + bubbles.height + 9
            width: parent.width
            wrapMode: Text.Wrap
            text: {
                if (pane.like) return qsTr("The two are about the same thing, as a whole.")
                const gone = pane.w.missing || []
                if (pane.w.inName) return qsTr("You wrote %1; the file is in %2. They mean the same thing.").arg(pane.w.askedName).arg(pane.w.inName)
                if (gone.length === 1) return qsTr("“%1” isn’t in this file. This part is the closest in meaning.").arg(gone[0])
                if (gone.length === 2) return qsTr("“%1” and “%2” aren’t in this file. This part is the closest in meaning.").arg(gone[0]).arg(gone[1])
                if (gone.length > 2) return qsTr("“%1”, “%2” and more of your words aren’t in this file. This part is the closest in meaning.").arg(gone[0]).arg(gone[1])
                return qsTr("This part is the closest in meaning.")
            }
            color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(12)
        }
        // The page, as on paper, with the part in violet
        Rectangle {
            id: paper
            y: why.y + why.height + 10
            width: parent.width; height: parent.height - y - (foot.visible ? foot.height + 8 : 0)
            radius: pane.square ? 0 : 6
            color: pane.mono ? "#FFFFFF" : pane.t.dark ? "#2A2A2E" : "#FFFFFF"
            border.width: 1; border.color: pane.mono ? "#000000" : pane.t.dark ? Qt.rgba(1, 1, 1, 0.12) : "#E2E8F0"
            Flickable {
                id: paperFlick
                anchors.fill: parent; anchors.margins: 18
                clip: true
                contentHeight: page.height
                boundsBehavior: Flickable.StopAtBounds
                TextEdit {
                    id: page
                    // (a PDF breaks its lines where the page ends: put together where a sentence goes on)
                    readonly property string words: pane.r.filter === "code" ? String(doc.p.text || "") : joined(String(doc.p.text || ""))
                    function joined(s) {
                        return s.replace(/([^\n.!?:;،۔؟])[ \r]*\n([\u0001\u0002]?)([^\n])/g, (all, end, mark, next) =>
                            next === next.toLowerCase() && next !== next.toUpperCase() ? end + " " + mark + next : all)
                    }
                    width: parent.width
                    readOnly: true; selectByMouse: false; activeFocusOnPress: false
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.RichText
                    text: words !== "" && pane.view ? pane.view.marked(words, true) : ""
                    color: pane.mono ? "#000000" : pane.t.dark ? "#F4F4F5" : "#111827"
                    font.family: pane.r.filter === "code" ? pane.t.monoFont || "monospace" : "serif"; font.pixelSize: Theme.fs(13)
                    // The part itself in sight, with a little before it
                    onTextChanged: Qt.callLater(toPart)
                    function toPart() {
                        const at = words.indexOf("\u0001")
                        const y = at > 0 ? positionToRectangle(Math.min(length, at)).y : 0
                        paperFlick.contentY = Math.max(0, Math.min(y - 70, paperFlick.contentHeight - paperFlick.height))
                    }
                }
            }
        }
        Small {
            id: foot
            visible: doc.pdf && !pane.like && (pane.r.page || 0) > 0
            anchors.bottom: parent.bottom
            text: qsTr("Opens at this part, page %1.").arg(pane.w.page || pane.r.page || 1)
        }
    }

    // ---- a photo ---------------------------------------------------------------------------------
    Item {
        visible: pane.photo && !pane.like
        width: parent.width; height: buttons.y - 12
        RoundPicture {
            id: big
            width: parent.width; height: parent.height - photoHead.height - facts.height - 22
            source: pane.r.thumb || ""
            radius: pane.square ? 0 : 10
            edge: pane.mono ? "#000000" : Qt.alpha(pane.t.text, 0.12)
        }
        Item {
            id: photoHead
            y: big.height + 10
            width: parent.width; height: 40
            Text { width: parent.width - photoClose.width - 12; elide: Text.ElideMiddle; text: pane.r.name || ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Small { y: 21; width: parent.width - photoClose.width - 12; elide: Text.ElideRight; text: [pane.r.where || "", pane.day(pane.r.at || pane.r.mtime, true)].filter(x => x).join(" · ") }
            Close { id: photoClose; anchors.right: parent.right; y: 6; n: pane.close }
        }
        Sheet {
            id: facts
            y: photoHead.y + photoHead.height + 10
            width: parent.width; height: factList.height
            Column {
                id: factList
                width: parent.width
                Fact {
                    first: true
                    path: "M4 5h16v14H4z M4 16l4.5-5 3.5 4 2.5-2.5L20 17 M15 9.5h.01"
                    title: qsTr("Found by the picture itself")
                    text: {
                        const gone = pane.w.missing || []
                        if (gone.length === 1) return qsTr("It has no name, tag or note that says %1.").arg(gone[0])
                        if (gone.length >= 2) return qsTr("It has no name, tag or note that says %1 or %2.").arg(gone[0]).arg(gone[1])
                        return qsTr("What’s in it is close to your words.")
                    }
                }
                Fact {
                    path: "M4 4l16 16 M9.5 5.6A9 9 0 0 1 12 5c5 0 8.5 4 9.5 7a13 13 0 0 1-2.6 3.9 M6.2 7.6A13 13 0 0 0 2.5 12c1 3 4.500 7 9.500 7a9 9 0 0 0 4-1 M9.900 10.100a3 3 0 0 0 4.100 4.200"
                    hue: "#16A34A"
                    title: qsTr("What it shows, not who")
                    text: qsTr("Zirah never recognises faces, and never puts a name to anyone.")
                }
            }
        }
    }

    // ---- what's like the picture in the field ------------------------------------------------------
    Item {
        visible: pane.like !== null && !pane.means
        width: parent.width; height: buttons.y - 12
        readonly property var best: pane.row && pane.photo ? pane.row : (pane.m.photos || [])[0] || null
        // This one + your words = these
        Item {
            id: equation
            width: parent.width; height: 116
            readonly property bool words: pane.view && pane.view.query !== ""
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 14
                Column {
                    spacing: 5
                    RoundPicture { width: 132; height: 92; source: pane.m.thumbData || pane.m.thumb || ""; radius: pane.square ? 0 : 8; edge: pane.mono ? "#000000" : Qt.alpha(pane.t.text, 0.12)
                        SearchBadge { anchors.centerIn: parent; visible: !parent.ready; size: 44; name: pane.like ? pane.like.name : ""; filter: pane.like && pane.like.picture ? "picture" : "document" } }
                    Small { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("This one") }
                }
                PathIcon { visible: equation.words; y: 35; size: 22; lineWidth: 2.4; color: pane.ink; path: "M12 4v16 M4 12h16" }
                Bubble {
                    visible: equation.words
                    mine: true
                    width: visible ? 118 : 0; height: implicitHeight
                    y: Math.max(0, 46 - height / 2)
                    most: 3
                    words: pane.view ? pane.view.query : ""
                }
                Alike { y: 35; visible: alikeOnes.visible }
                Column {
                    id: alikeOnes
                    visible: (pane.m.photos || []).length > 0
                    spacing: 5
                    RoundPicture { width: 132; height: 92; source: ((pane.m.photos || [])[0] || {}).thumb || ""; radius: pane.square ? 0 : 8; edge: pane.mono ? "#000000" : Qt.alpha(pane.t.text, 0.12) }
                    Small { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("These") }
                }
            }
        }
        RoundPicture {
            id: likeBig
            y: equation.height + 12
            width: parent.width; height: Math.max(0, parent.height - y - likeHead.height - (likeFacts.visible ? likeFacts.height + 10 : 0) - 10)
            source: parent.best ? (parent.best.thumb || "") : ""
            radius: pane.square ? 0 : 10
            edge: pane.mono ? "#000000" : Qt.alpha(pane.t.text, 0.12)
        }
        Item {
            id: likeHead
            y: likeBig.y + likeBig.height + 10
            width: parent.width; height: parent.best ? 40 : 0
            visible: parent.best !== null
            Text { width: parent.width - likeClose.width - 12; elide: Text.ElideMiddle; text: likeHead.parent.best ? likeHead.parent.best.name : ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Small { y: 21; width: parent.width - likeClose.width - 12; elide: Text.ElideRight; text: likeHead.parent.best ? [likeHead.parent.best.where || "", pane.day(likeHead.parent.best.at, true)].filter(x => x).join(" · ") : "" }
            Close { id: likeClose; anchors.right: parent.right; y: 6; n: likeHead.parent.best ? likeHead.parent.best.closeness : 0 }
        }
        Sheet {
            id: likeFacts
            visible: pane.height > 520
            anchors.bottom: parent.bottom
            width: parent.width; height: likeFactList.height
            Column {
                id: likeFactList
                width: parent.width
                Fact { first: true; hue: "#2563EB"; path: "M12 3v12 M7 10l5 5 5-5 M4 20h16"; title: qsTr("Drop a picture on the box"); text: qsTr("Or right-click one in Files or Pictures: Find similar.") }
                Fact { path: "M12 5v14 M5 12h14"; title: qsTr("Then add words, if you like"); text: qsTr("“but in the snow”, “at night”, “with a red ball”.") }
                Fact { hue: "#0F766E"; path: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6"; title: qsTr("Documents too"); text: qsTr("Find similar on a letter finds the other letters about the same thing.") }
            }
        }
    }
}
