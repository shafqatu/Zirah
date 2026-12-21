import QtQuick
import QtQuick.Shapes

// A weather picture (Zirah Weather, the top bar, the clock's panel): up to
// three painted shapes on a 24-unit grid, as the design's board draws them.
// kind: sun, partly, cloud, rain, snow, sleet, fog, thunder, night, nightCloud.
// onDark: drawn on a dark ground (the sky card, a dark top bar).
Item {
    id: g
    property string kind: "cloud"
    property bool onDark: Theme.t.dark === true
    property int size: 24
    implicitWidth: size
    implicitHeight: size
    width: size; height: size

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property var col: {
        if (mono && onDark) return { sun: "#000000", sunLine: "#FFFFFF", ray: "#FFFFFF", cloud: "#000000", cloudLine: "#FFFFFF", rain: "#FFFFFF", moon: "#000000", moonLine: "#FFFFFF", bolt: "#FFFFFF", sw: 1.5 }
        if (mono) return { sun: "#FFFFFF", sunLine: "#000000", ray: "#000000", cloud: "#FFFFFF", cloudLine: "#000000", rain: "#000000", moon: "#FFFFFF", moonLine: "#000000", bolt: "#000000", sw: 1.5 }
        if (onDark && !classic) return { sun: "#FBBF24", sunLine: "transparent", ray: "#FBBF24", cloud: Qt.rgba(1, 1, 1, 0.94), cloudLine: "transparent", rain: "#7DD3FC", moon: "#FDE68A", moonLine: "transparent", bolt: "#FBBF24", sw: 1 }
        if (t.style === "unix") return { sun: "#D9A441", sunLine: "#2A2D38", ray: "#9A6A14", cloud: "#E6E8EE", cloudLine: "#2A2D38", rain: "#3E5C8A", moon: "#E9D9A6", moonLine: "#2A2D38", bolt: "#9A6A14", sw: 1.3 }
        if (t.style === "gray") return { sun: "#FFCC00", sunLine: "#000000", ray: "#000000", cloud: "#FFFFFF", cloudLine: "#000000", rain: "#0000CC", moon: "#FFFF99", moonLine: "#000000", bolt: "#CC9900", sw: 1.3 }
        if (t.dark) return { sun: "#FBBF24", sunLine: "transparent", ray: "#FBBF24", cloud: Qt.rgba(1, 1, 1, 0.9), cloudLine: "transparent", rain: "#7DD3FC", moon: "#FDE68A", moonLine: "transparent", bolt: "#FBBF24", sw: 1 }
        return { sun: "#F59E0B", sunLine: "transparent", ray: "#F59E0B", cloud: "#FFFFFF", cloudLine: "#94A3B8", rain: "#3B82F6", moon: "#FBBF24", moonLine: "transparent", bolt: "#F59E0B", sw: 1.2 }
    }

    readonly property var shapes: ({
        sunCore: "M12 7a5 5 0 1 0 0 10a5 5 0 1 0 0-10z",
        sunRays: "M12 1.8v2.4 M12 19.8v2.4 M1.8 12h2.4 M19.8 12h2.4 M4.8 4.8l1.7 1.7 M17.5 17.5l1.7 1.7 M4.8 19.2l1.7-1.7 M17.5 6.5l1.7-1.7",
        smallSun: "M9 3.5a4 4 0 1 0 0 8a4 4 0 1 0 0-8z",
        cloud: "M7 19h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 19z",
        cloudLow: "M9 21h9.5a3.5 3.5 0 0 0 .5-6.96a4.8 4.8 0 0 0-9.2-1A4 4 0 0 0 9 21z",
        cloudHigh: "M7 15.5h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 15.5z",
        drops: "M8.5 18.5l-1.2 2.8 M12.5 18.5l-1.2 2.8 M16.5 18.5l-1.2 2.8",
        flakes: "M8 19.2h.01 M12 20.6h.01 M16 19.2h.01 M10 22.4h.01 M14 22.4h.01",
        sleet: "M8.5 18.5l-1.2 2.8 M12.5 20h.01 M16.5 18.5l-1.2 2.8 M10.5 22.4h.01",
        fogLines: "M4 19h16 M6 22h12",
        cloudFog: "M7 15h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 15z",
        bolt: "M13 15.5l-3 4.5h3l-2 3.5",
        moon: "M18.5 14.5A7 7 0 1 1 9.5 5.5a5.5 5.5 0 0 0 9 9z",
        smallMoon: "M13 9.5A4.5 4.5 0 1 1 7.5 3.5a3.5 3.5 0 0 0 5.5 6z"
    })
    // [path, fill, stroke, width] × 3
    readonly property var layers: {
        const c = col, S = shapes, none = ["", "transparent", "transparent", 0]
        const cl = (d) => [d, c.cloud, c.cloudLine, c.sw]
        switch (kind) {
        case "sun": return [[S.sunRays, "transparent", c.ray, 2], [S.sunCore, c.sun, c.sunLine, c.sw], none]
        case "partly": return [[S.smallSun, c.sun, c.sunLine, c.sw], cl(S.cloudLow), none]
        case "rain": return [none, cl(S.cloudHigh), [S.drops, "transparent", c.rain, 2]]
        case "snow": return [none, cl(S.cloudHigh), [S.flakes, "transparent", c.rain, 2.6]]
        case "sleet": return [none, cl(S.cloudHigh), [S.sleet, "transparent", c.rain, 2.2]]
        case "fog": return [none, cl(S.cloudFog), [S.fogLines, "transparent", c.cloudLine === "transparent" ? c.cloud : c.cloudLine, 2]]
        case "thunder": return [none, cl(S.cloudHigh), [S.bolt, "transparent", c.bolt, 2.2]]
        case "night": return [[S.moon, c.moon, c.moonLine, c.sw], none, none]
        case "nightCloud": return [[S.smallMoon, c.moon, c.moonLine, c.sw], cl(S.cloudLow), none]
        default: return [none, cl(S.cloud), none]
        }
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: g.layers[0][1]; strokeColor: g.layers[0][2]; strokeWidth: g.layers[0][3] * g.size / 24
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            scale: Qt.size(g.size / 24, g.size / 24)
            PathSvg { path: g.layers[0][0] || "M0 0" }
        }
        ShapePath {
            fillColor: g.layers[1][1]; strokeColor: g.layers[1][2]; strokeWidth: g.layers[1][3] * g.size / 24
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            scale: Qt.size(g.size / 24, g.size / 24)
            PathSvg { path: g.layers[1][0] || "M0 0" }
        }
        ShapePath {
            fillColor: g.layers[2][1]; strokeColor: g.layers[2][2]; strokeWidth: g.layers[2][3] * g.size / 24
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            scale: Qt.size(g.size / 24, g.size / 24)
            PathSvg { path: g.layers[2][0] || "M0 0" }
        }
    }
}
