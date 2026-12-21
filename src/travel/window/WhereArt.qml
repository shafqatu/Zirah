import QtQuick
import Zirah.Ui

// The three places (board "Where it waits"), 160 × 124 units.
VirusArt {
    id: pic
    property string kind: "drive"
    readonly property var a: TravelLook.art
    readonly property string line: a.line
    vw: 160; vh: 124
    Item {
        visible: pic.kind === "drive"
        VirusPath { d: "M14 62h132v44H14z M4 106h152v12H4z"; fill: pic.a.wood; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M24 62h112l-8-14H32z"; fill: pic.a.paper; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M56 24h48v34H56z"; fill: pic.a.body; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M64 34h20 M64 42h12"; stroke: VirusLook.mono ? pic.a.line : pic.a.paper; line: 2.4 }
        VirusPath { d: "M93.6 50a2.4 2.4 0 1 0 4.8 0a2.4 2.4 0 1 0 -4.8 0z"; fill: pic.a.glow }
        VirusPath { d: "M68 84h24"; stroke: pic.a.line; line: 4 }
    }
    Item {
        visible: pic.kind === "ssh"
        VirusPath { d: "M36 56L80 22l44 34v62H36z"; fill: pic.a.soft; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M54 62h52v34H54z"; fill: pic.a.body; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M72 96h16v8H72z M62 104h36v5H62z"; fill: pic.a.paper; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M132 42a14 14 0 0 1 14 14 M132 32a24 24 0 0 1 24 24"; stroke: pic.a.line; line: 3 }
        VirusPath { d: "M72 79a8 8 0 1 0 16 0a8 8 0 1 0 -16 0z"; stroke: VirusLook.mono ? pic.a.line : pic.a.paper; line: 3 }
    }
    Item {
        visible: pic.kind === "cloud"
        VirusPath { d: "M44 92a24 24 0 0 1-2-48A34 34 0 0 1 106 38a27 27 0 0 1 8 54z"; fill: pic.a.soft; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M62 62h36v26H62z"; fill: pic.a.body; stroke: pic.a.line; line: 2 }
        VirusPath { d: "M70 62v-6a10 10 0 0 1 20 0v6"; stroke: pic.a.line; line: 3 }
        VirusPath { d: "M76.6 74a3.4 3.4 0 1 0 6.8 0a3.4 3.4 0 1 0 -6.8 0z"; fill: pic.a.glow }
        VirusPath { d: "M80 118v-18 M72 108l8-8 8 8"; stroke: pic.a.line; line: 3 }
    }
}
