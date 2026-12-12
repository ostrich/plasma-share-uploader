pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Item {
    id: root

    required property TargetManagerController controller

    function showDetails() {
        details.open();
    }

    Connections {
        function onConfirmationRequested(title, text) {
            confirmation.title = title;
            confirmText.text = text;
            confirmation.open();
        }
        function onDiscardRequested() {
            discard.open();
        }
        function onError(text) {
            errorText.text = text;
            errorDialog.open();
        }
        function onExportReviewRequested(text, replaced) {
            exportText.text = text;
            review.replacements = replaced;
            showReplacements.checked = false;
            review.open();
        }
        function onFileDialogRequested(kind, name) {
            if (kind === "import")
                importDialog.open();
            else {
                exportDialog.selectedFile = name;
                exportDialog.open();
            }
        }

        target: root.controller
    }
    Dialog {
        id: discard

        anchors.centerIn: Overlay.overlay
        closePolicy: Popup.NoAutoClose
        modal: true
        objectName: "discardDialog"
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel
        title: qsTr("Unsaved changes")

        onAccepted: root.controller.resolveDraft("save")
        onDiscarded: root.controller.resolveDraft("discard")
        onRejected: root.controller.resolveDraft("cancel")

        Label {
            text: qsTr("Save changes to this target before continuing?")
            textFormat: Text.PlainText
        }
    }
    Dialog {
        id: confirmation
        objectName: "confirmChanges"

        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.No
        width: Math.min(520, Overlay.overlay.width - 40)

        onAccepted: root.controller.confirm(true)
        onRejected: root.controller.confirm(false)

        contentItem: ScrollView {
            id: scroll
            leftPadding: 16
            rightPadding: 16
            topPadding: 8
            bottomPadding: 8
            implicitHeight: Math.min(confirmText.implicitHeight, 260) + topPadding + bottomPadding
            contentWidth: availableWidth
            clip: true

            Label {
                id: confirmText
                textFormat: Text.PlainText
                width: scroll.availableWidth
                wrapMode: Text.Wrap
            }
        }
    }
    Dialog {
        id: errorDialog

        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Ok
        title: qsTr("Target configuration")
        width: Math.min(640, Overlay.overlay.width - 40)

        ScrollView {
            clip: true
            height: Math.min(errorText.implicitHeight, 350)
            width: parent.width

            TextArea {
                id: errorText

                readOnly: true
                wrapMode: TextEdit.Wrap
            }
        }
    }
    Dialog {
        id: details

        property int pendingIssue: -1

        onClosed: {
            const issue = pendingIssue;
            pendingIssue = -1;
            if (issue >= 0)
                Qt.callLater(root.controller.activateIssue, issue);
        }

        anchors.centerIn: Overlay.overlay
        height: Math.min(420, Overlay.overlay.height - 40)
        modal: true
        objectName: "diagnosticsDialog"
        standardButtons: Dialog.Close
        title: qsTr("Target diagnostics")
        width: Math.min(720, Overlay.overlay.width - 40)

        ScrollView {
            id: issueScroll
            anchors.fill: parent
            clip: true

            ColumnLayout {
                width: issueScroll.availableWidth
                Label {
                    Layout.fillWidth: true
                    visible: root.controller.issues.length > 0 && text.length > 0
                    text: root.controller.diagnosticNotice
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: root.controller.issues
                    delegate: Button {
                        id: issueButton
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        objectName: "diagnosticIssue." + index
                        text: modelData.message
                        contentItem: Label {
                            text: issueButton.text
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                        onClicked: {
                            details.pendingIssue = index;
                            details.close();
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.controller.issues.length === 0
                    text: root.controller.diagnosticText
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
    }
    Dialog {
        id: review

        property list<string> replacements

        anchors.centerIn: Overlay.overlay
        height: Math.min(600, Overlay.overlay.height - 40)
        modal: true
        objectName: "exportReview"
        standardButtons: Dialog.Save | Dialog.Cancel
        title: qsTr("Review portable JSON")
        width: Math.min(800, Overlay.overlay.width - 40)

        onAccepted: root.controller.acceptExport(exportText.text)
        onRejected: root.controller.cancelExport()

        ColumnLayout {
            anchors.fill: parent

            Label {
                Layout.fillWidth: true
                text: qsTr("Review the JSON for private values before sharing. Wallet and environment references contain names only.")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            CheckBox {
                id: showReplacements

                objectName: "showReplacements"
                text: qsTr("Show replaced inline secrets (%1)").arg(review.replacements.length)
                enabled: review.replacements.length > 0
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 100
                clip: true
                visible: showReplacements.checked

                TextArea {
                    readOnly: true
                    text: review.replacements.join("\n")
                    wrapMode: TextEdit.Wrap
                }
            }
            ScrollView {
                objectName: "exportEditor"
                Layout.minimumHeight: 160
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true

                TextArea {
                    id: exportText

                    font.family: "monospace"
                    wrapMode: TextEdit.NoWrap
                }
            }
        }
    }
    FileDialog {
        id: importDialog

        nameFilters: [qsTr("JSON files (*.json)"), qsTr("All files (*)")]
        title: qsTr("Import target JSON")

        onAccepted: root.controller.importFile(selectedFile)
    }
    FileDialog {
        id: exportDialog

        defaultSuffix: "json"
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON files (*.json)")]
        objectName: "exportFileDialog"
        title: qsTr("Export target JSON")

        onAccepted: root.controller.exportFile(selectedFile)
        onRejected: root.controller.cancelExport()
    }
}
