import QtQuick
import Zirah.Ui
import Zirah.Contacts

// One labelled field in the editor: "first", "company", "birthday"…
Row {
    id: one
    property string label: ""
    property alias text: f.text
    property alias field: f
    property string placeholder: ""
    signal edited(string text)
    spacing: 8
    LabelBox { label: one.label }
    Field { id: f; width: one.width - 90; placeholder: one.placeholder; name: one.label; onEdited: one.edited(text) }
}
