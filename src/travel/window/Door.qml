import QtQuick
import Zirah.Ui

// Zirah's vault door: in steel, or one ink in Mono.
Mark {
    finish: VirusLook.mono ? "flat" : "blueSteel"
    ink: VirusLook.ink
    accent: VirusLook.ink
}
