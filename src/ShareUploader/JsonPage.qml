pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root

    required property TargetDraft draft

    Label {
        Layout.fillWidth: true
        text: root.draft.formErrors ? qsTr("JSON is read-only until you finish incomplete entries. Use Details to find them.")
            : qsTr("Advanced JSON edits update the forms. Unknown fields are preserved. Save explicitly to apply changes.")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    JsonEditor {
        Layout.fillHeight: true
        Layout.fillWidth: true
        editor.objectName: "targetJson"
        editor.readOnly: !root.draft.editable || root.draft.formErrors
        editor.text: root.draft.rawText
        onEdited: value => root.draft.rawText = value
    }
}
