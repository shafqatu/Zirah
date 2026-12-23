import QtQuick

// The doctor, still, in one of his poses (branding/professor/doctor, drawn from
// the professor's own model with DOCTOR=1): ink and watercolour, pen in Mono.
// Poses: hello reads talking thinking idea happy waiting books surprised watch draws calm.
Image {
    id: doctor
    property int size: 84
    property string move: "calm"
    width: size; height: size
    source: "file:///usr/share/zirah/professor/doctor/" + move + "-" + (DoctorLook.mono ? "pen" : "ink") + ".webp"
    sourceSize: Qt.size(size * 2, size * 2)
    fillMode: Image.PreserveAspectFit
    smooth: true; mipmap: true
    asynchronous: true
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("The doctor")
}
