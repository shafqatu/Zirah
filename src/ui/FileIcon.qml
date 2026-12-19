import QtQuick
import QtQuick.Shapes
import Ferrix.Ui

// The design's file icons (68 x 56): folder, document, image and app package,
// coloured by the theme; plus home (a folder with a house), the Trash and a
// drive (a USB stick or disk, while plugged in) for the desktop.
Item {
    id: icon
    property string kind: "doc"
    property bool selected: false
    readonly property var t: Theme.t
    implicitWidth: 68
    implicitHeight: 56

    component Part: ShapePath {
        property string d: ""
        strokeWidth: 1.5
        joinStyle: ShapePath.RoundJoin
        capStyle: ShapePath.RoundCap
        PathSvg { path: d }
    }

    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "folder" || icon.kind === "home"
        Part { d: "M4 10a4 4 0 0 1 4-4h16l6 6h30a4 4 0 0 1 4 4v32a4 4 0 0 1-4 4H8a4 4 0 0 1-4-4z"; fillColor: icon.t.folderC1; strokeColor: icon.t.folderStroke }
        Part { d: "M4 20a4 4 0 0 1 4-4h52a4 4 0 0 1 4 4v28a4 4 0 0 1-4 4H8a4 4 0 0 1-4-4z"; fillColor: icon.t.folderC2; strokeColor: icon.t.folderStroke }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "doc"
        Part { d: "M20 3h20l12 12v36a2 2 0 0 1-2 2H20a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z"; fillColor: "#FFFFFF"; strokeColor: icon.t.docStroke }
        Part { d: "M40 3v12h12"; fillColor: "transparent"; strokeColor: icon.t.docStroke }
        Part { d: "M24 26h22 M24 32h22 M24 38h14"; fillColor: "transparent"; strokeColor: icon.t.docStroke; strokeWidth: 2 }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "image"
        Part { d: "M11 8h46a3 3 0 0 1 3 3v34a3 3 0 0 1-3 3H11a3 3 0 0 1-3-3V11a3 3 0 0 1 3-3z"; fillColor: icon.t.imageC1; strokeColor: icon.t.imageStroke }
        Part { d: "M8 40l14-14l12 12l8-8l18 16v2a3 3 0 0 1-3 3H11a3 3 0 0 1-3-3z"; fillColor: icon.t.imageC2; strokeColor: "transparent" }
        Part { d: "M45 14a5 5 0 1 0 0 10a5 5 0 1 0 0-10z"; fillColor: icon.t.sunFill; strokeColor: icon.t.imageStroke }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "pkg"
        Part { d: "M34 4l24 10v28L34 52L10 42V14z"; fillColor: icon.t.pkgC1; strokeColor: icon.t.pkgC2; strokeWidth: 1.8 }
        Part { d: "M10 14l24 10l24-10 M34 24v28 M22 9l24 10"; fillColor: "transparent"; strokeColor: icon.t.pkgC2; strokeWidth: 1.8 }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "home"
        Part {
            d: "M24 33l10-8l10 8 M28 30v11h12v-11"
            fillColor: "transparent"; strokeWidth: 2.4
            strokeColor: icon.t.iconMono ? "#000000" : "#FFFFFF"
        }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "drive"
        Part { d: "M8 20a4 4 0 0 1 4-4h44a4 4 0 0 1 4 4v22a4 4 0 0 1-4 4H12a4 4 0 0 1-4-4z"; fillColor: icon.t.iconMono ? "#FFFFFF" : "#CBD5E1"; strokeColor: icon.t.docStroke }
        Part { d: "M8.8 31h50.4"; fillColor: "transparent"; strokeColor: icon.t.docStroke }
        Part { d: "M16 38.5h14"; fillColor: "transparent"; strokeColor: icon.t.docStroke; strokeWidth: 2.4 }
        Part { d: "M48 36.5a2.2 2.2 0 1 0 0 4.4a2.2 2.2 0 1 0 0-4.4z"; fillColor: icon.t.iconMono ? "#000000" : "#22C55E"; strokeColor: "transparent" }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: icon.kind === "trash"
        Part { d: "M21 15h26l-2.4 34a3 3 0 0 1-3 2.8H26.4a3 3 0 0 1-3-2.8z"; fillColor: "#FFFFFF"; strokeColor: icon.t.docStroke }
        Part { d: "M17 12h34 M29 12V8h10v4"; fillColor: "transparent"; strokeColor: icon.t.docStroke; strokeWidth: 2 }
        Part { d: "M29 21v24 M34 21v24 M39 21v24"; fillColor: "transparent"; strokeColor: icon.t.docStroke; strokeWidth: 1.6 }
    }
}
