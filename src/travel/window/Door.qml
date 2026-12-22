import QtQuick
import Zirah.Ui

// Zirah's mark, the round shield: in steel, or one ink in Mono.
Mark {
    finish: VirusLook.mono ? "flat" : "blueSteel"
    ink: VirusLook.ink
    accent: VirusLook.ink
}
