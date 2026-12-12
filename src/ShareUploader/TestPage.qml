pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Item {
    id: root

    required property bool credentialInputPending
    required property TestController controller
    required property TargetDraft draft

    ColumnLayout {
        id: panel

        anchors.fill: parent
        anchors.margins: 10

        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: root.controller.conflict ? qsTr("File changed on disk. Reload before testing.")
                : root.credentialInputPending ? qsTr("Finish adding credentials to the draft before uploading.")
                : qsTr("Upload destination: %1").arg(root.controller.destination)
            textFormat: Text.PlainText
            ToolTip.text: text
            ToolTip.visible: destinationHover.hovered
            HoverHandler { id: destinationHover }
        }
        RowLayout {
            TextField {
                Layout.fillWidth: true
                enabled: !root.controller.busy
                objectName: "testFile"
                placeholderText: qsTr("Empty uses a generated 32 × 32 PNG")
                text: root.controller.file

                onTextEdited: root.controller.file = text
            }
            Button {
                enabled: !root.controller.busy
                text: qsTr("Choose file…")

                onClicked: fileDialog.open()
            }
        }
        RowLayout {
            Button {
                objectName: "validateTarget"
                text: qsTr("Validate")
                enabled: !root.controller.busy
                onClicked: {
                    root.controller.validate();
                    results.currentIndex = 1;
                }
            }
            Button {
                enabled: !root.controller.busy && !root.controller.conflict
                text: qsTr("Preview commands")
                ToolTip.text: qsTr("Run preprocessing commands on a temporary copy without uploading.")
                ToolTip.visible: hovered
                onClicked: {
                    results.currentIndex = 1;
                    root.controller.start(true);
                }
            }
            Button {
                enabled: !root.controller.busy && !root.controller.conflict && !root.credentialInputPending
                objectName: "uploadTestFile"
                text: qsTr("Upload test file")
                onClicked: {
                    results.currentIndex = 1;
                    root.controller.start(false);
                }
            }
            Button {
                enabled: root.controller.busy
                text: qsTr("Cancel")
                onClicked: root.controller.cancel()
            }
        }
        ProgressBar {
            Layout.fillWidth: true
            visible: root.controller.busy
            indeterminate: root.controller.progress < 0
            value: root.controller.progress
        }
        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            objectName: "testSummary"
            visible: panel.height >= 400 || (root.controller.summary.length > 0 && !root.controller.busy)
            text: root.controller.summary || qsTr("Preview runs commands locally. Upload sends the prepared file.")
            textFormat: Text.PlainText
            ToolTip.text: text
            ToolTip.visible: summaryHover.hovered
            HoverHandler { id: summaryHover }
        }
        TabBar {
            id: results
            objectName: "testResults"

            Layout.fillWidth: true

            TabButton {
                text: qsTr("Response inspector")
            }
            TabButton {
                text: qsTr("Diagnostics")
            }
            TabButton {
                text: qsTr("Headers")
            }
        }
        StackLayout {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumHeight: 0
            Layout.minimumWidth: 0
            currentIndex: results.currentIndex

            ColumnLayout {
                Layout.minimumHeight: 0

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        text: qsTr("Response URL")
                        textFormat: Text.PlainText
                    }
                    TextField {
                        Layout.fillWidth: true
                        text: root.controller.responseUrl

                        onTextEdited: root.controller.responseUrl = text
                    }
                    Label {
                        text: qsTr("HTTP")
                        textFormat: Text.PlainText
                    }
                    Button {
                        objectName: "manualFixture"
                        visible: root.controller.status === 0
                        text: qsTr("Set status")
                        onClicked: root.controller.status = 200
                    }
                    SpinBox {
                        visible: root.controller.status !== 0
                        editable: true
                        from: 100
                        live: true
                        to: 599
                        value: root.controller.status || 200

                        onValueModified: root.controller.status = value
                    }
                }
                SplitView {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    Layout.minimumHeight: 50
                    clip: true

                    ScrollView {
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        SplitView.fillWidth: true
                        SplitView.minimumWidth: 120
                        clip: true

                        TextArea {
                            font.family: "monospace"
                            objectName: "testResponse"
                            placeholderText: qsTr("Paste a response body here, or capture one with Upload test file.")
                            text: root.controller.responseBody
                            wrapMode: TextEdit.Wrap

                            onTextChanged: if (activeFocus && text !== root.controller.responseBody)
                                root.controller.responseBody = text
                        }
                    }
                    TreeView {
                        id: tree

                        SplitView.minimumWidth: 120
                        SplitView.preferredWidth: 320
                        clip: true
                        columnWidthProvider: function (column) {
                            return column === 0 ? 145 : Math.max(145, width - 145);
                        }
                        model: root.controller.tree
                        objectName: "responseTree"

                        ScrollBar.horizontal: ScrollBar {}
                        ScrollBar.vertical: ScrollBar {}
                        delegate: TreeViewDelegate {}
                        selectionModel: ItemSelectionModel {
                            model: root.controller.tree
                        }
                    }
                }
                RowLayout {
                    Button {
                        objectName: "testResponseParsing"
                        text: qsTr("Parse response")
                        enabled: !root.controller.busy

                        onClicked: {
                            root.controller.parseResponse();
                            results.currentIndex = 1;
                        }
                    }
                    ComboBox {
                        id: output

                        model: [qsTr("Shared URL"), qsTr("Thumbnail"), qsTr("Deletion"), qsTr("Error")]
                    }
                    Button {
                        enabled: root.draft.editable && !root.controller.busy && tree.selectionModel.hasSelection
                            && root.controller.canUsePointer(tree.selectionModel.currentIndex)
                        objectName: "assignPointer"
                        text: qsTr("Use JSON string")

                        onClicked: root.controller.usePointer(tree.selectionModel.currentIndex, ["", "thumbnail", "deletion", "error"][output.currentIndex])
                    }
                }
            }
            ColumnLayout {
                Layout.minimumHeight: 0
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    TextArea {
                        font.family: "monospace"
                        objectName: "testLog"
                        readOnly: true
                        text: root.controller.diagnostics
                        wrapMode: TextEdit.Wrap
                        onTextChanged: cursorPosition = length
                    }
                }
                RowLayout {
                    Button {
                        enabled: root.controller.preview.length > 0
                        text: qsTr("Open prepared file")
                        onClicked: root.controller.openPreview()
                    }
                    Button {
                        text: qsTr("Copy diagnostics")
                        onClicked: root.controller.copyDiagnostics()
                    }
                    Button {
                        text: qsTr("Clear")
                        onClicked: root.controller.clearDiagnostics()
                    }
                }
            }
            PageScrollView {
                id: headerPage

                ColumnLayout {
                    width: headerPage.availableWidth
                    Label {
                        text: qsTr("Response headers")
                    }
                    StringTable {
                        rows: root.controller.headers
                    }
                }
            }
        }
        Connections {
            function onCaptureCompleted(success) {
                results.currentIndex = success ? 0 : 1;
            }
            function onResponseChanged() {
                Qt.callLater(function () {
                    tree.expandRecursively(-1, 3);
                });
            }

            target: root.controller
        }
        FileDialog {
            id: fileDialog

            title: qsTr("Test file")

            onAccepted: root.controller.setFileUrl(selectedFile)
        }
    }
}
