pragma Singleton
import QtQuick
import "earbud.js" as E

// The earbud drawings' icons and lines (earbud.js), for the programs that use them
QtObject {
    readonly property var icons: E.icons
    function music(drops) { return E.music(drops) }
    function inks(t, c, night) { return E.inks(t, c, night) }
}
