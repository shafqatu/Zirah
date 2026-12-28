import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Games (the Gaming board of 28 Dec 2026, G4): the game
// controllers with their batteries and a button test, game mode while a game
// plays, and "Will it play?". All of it is the person's game service's
// (zirah-games, src/games); Steam itself comes from Zirah Store's Games.
// Sub-pages: games/mode, games/play, games/test.
Column {
    id: gp
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#DC2626"
    readonly property bool mono: c.mono
    property string view: ""
    property string testing: ""

    // games/test opens the first controller's button test (for Help and pictures)
    onHostChanged: if (host && host.subPage) {
        view = host.subPage === "test" ? "" : host.subPage
        if (host.subPage === "test") testing = ((Games.state.pads || []).find(p => !p.made) || { id: "" }).id
    }
    Connections {
        target: ControlPanel
        function onPageRequested(p) { if (p === "games") { gp.view = ""; gp.testing = "" } else if (p.startsWith("games/")) gp.view = p.slice(6) }
    }

    Segmented {
        visible: gp.testing === ""
        options: [{ label: qsTr("Controllers"), value: "" }, { label: qsTr("Game mode"), value: "mode" }, { label: qsTr("Will it play?"), value: "play" }]
        current: gp.view
        onPicked: (v) => gp.view = v
    }

    GamesPads {
        visible: gp.view === "" && gp.testing === ""
        width: parent.width
        page: gp
        onTest: (id) => gp.testing = id
    }
    // The button test, only while it's open (the presses come only then)
    Loader {
        active: gp.view === "" && gp.testing !== ""
        visible: active
        sourceComponent: GamesTest {
            width: gp.width
            page: gp
            padId: gp.testing
            onBack: gp.testing = ""
        }
    }
    GamesMode {
        visible: gp.view === "mode"
        width: parent.width
        page: gp
    }
    GamesWill {
        visible: gp.view === "play"
        width: parent.width
        page: gp
    }
}
