import QtQuick
import Zirah.Ui
import Zirah.Nearby

// The text sheet in Nearby Share's window ("Text or link…", and a link from
// Firefox when the window was just opened for it). The form is ComposeForm.
Sheet {
    id: composeSheet
    title: qsTr("Send text or a link")
    sheetWidth: 600
    function reset(text, title) { form.reset(text, title) }
    ComposeForm { id: form; width: parent.width; onDismissed: composeSheet.dismissed() }
}
