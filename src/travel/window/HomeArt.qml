import QtQuick
import Zirah.Ui

// The house with its lights on and the suitcase at the door, 300 × 196 units.
VirusArt {
    id: pic
    readonly property var a: TravelLook.art
    vw: 300; vh: 196
    VirusPath { d: "M222 18h26v40h-26z"; fill: TravelLook.homeLine }      // (a path of its own: where two cross, one path has a hole)
    VirusPath { d: "M165 8L290 84H40z"; fill: TravelLook.homeLine }
    VirusPath { d: "M62 84h206v112H62z"; fill: pic.a.soft; stroke: TravelLook.homeLine; line: 4 }
    VirusPath { d: "M84 108h44v36H84z M202 108h44v36h-44z"; fill: VirusLook.mono ? VirusLook.paper : pic.a.glow; stroke: TravelLook.homeLine; line: 3 }
    VirusPath { d: "M106 108v36 M84 126h44 M224 108v36 M202 126h44"; stroke: TravelLook.homeLine; line: 2.4 }
    VirusPath { d: "M143 196v-72h44v72z"; fill: TravelLook.bagLine; stroke: TravelLook.homeLine; line: 3 }
    VirusPath { d: "M174.6 162a3.4 3.4 0 1 0 6.8 0a3.4 3.4 0 1 0 -6.8 0z"; fill: VirusLook.mono ? VirusLook.paper : pic.a.glow }
    VirusPath { d: "M4 160h44v34H4z"; fill: VirusLook.dk ? VirusLook.mix(TravelLook.leather, "#18181B", 0.5) : TravelLook.bagFill; stroke: TravelLook.bagLine; line: 4 }
    VirusPath { d: "M17 158v-10h18v10"; stroke: TravelLook.bagLine; line: 4 }
    VirusPath { d: "M13 160v34 M39 160v34"; stroke: TravelLook.bagLine; line: 3 }
}
