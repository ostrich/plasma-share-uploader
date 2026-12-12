pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root

    property bool allowClose: false
    required property TargetManagerController controller

    function findControl(parentItem, name) {
        if (parentItem.objectName === name && parentItem.visible) return parentItem;
        for (const child of parentItem.children) {
            const found = findControl(child, name);
            if (found) return found;
        }
        return null;
    }
    function focusControl(control) {
        if (!control || !control.visible || !control.enabled) return false;
        if (typeof control.selectAll !== "function") {
            for (const child of control.children)
                if (focusControl(child)) return true;
        }
        if (!control.activeFocusOnTab) return false;
        control.forceActiveFocus();
        for (let ancestor = control.parent; ancestor; ancestor = ancestor.parent) {
            if (ancestor.contentItem && ancestor.contentY !== undefined && ancestor.contentHeight !== undefined) {
                const point = control.mapToItem(ancestor.contentItem, 0, 0);
                ancestor.contentY = Math.max(0, Math.min(point.y, ancestor.contentHeight - ancestor.height));
            }
        }
        return true;
    }
    function navigateIssue(issue) {
        const path = issue.path;
        tabs.currentIndex = issue.tab;
        if (path[0] === "preUpload" && path.length > 1) {
            const rules = findControl(root.contentItem, "preRules");
            if (rules) rules.currentIndex = Number(path[1]);
        }
        Qt.callLater(function () {
            if (path[0] === "preUpload" && path[2] === "commands" && path.length > 3) {
                const commands = findControl(root.contentItem, "preCommands");
                if (commands) commands.currentIndex = Number(path[3]);
            }
            Qt.callLater(function () {
                if (path[0] === "request" && path[1] === "body" && path[2] === "value"
                    && focusControl(findControl(root.contentItem, "jsonBody"))) return;
                if ((path[0] === "request" && path[1] === "body" || path[0] === "response")
                    && path.length === 2 && focusControl(findControl(root.contentItem, path.join(".") + ".type"))) return;
                for (let length = path.length; length > 0; --length) {
                    const name = path.slice(0, length).join(".");
                    const control = findControl(root.contentItem, name);
                    if (control && control.rows) {
                        const row = control.rows.fieldRow(path[length] || "");
                        const list = findControl(control, name + ".rows");
                        if (row >= 0 && list) {
                            list.currentIndex = row;
                            list.positionViewAtIndex(row, ListView.Contain);
                            const keyError = length === path.length || issue.code.startsWith("request.headers.key.");
                            const column = control.rows.map && keyError ? ".name." : ".value.";
                            Qt.callLater(function () { focusControl(findControl(control, name + column + row)); });
                            return;
                        }
                    }
                    if (focusControl(control)) return;
                }
                tabs.currentIndex = 5;
                const editor = findControl(root.contentItem, "targetJson");
                if (focusControl(editor) && issue.cursor >= 0)
                    editor.cursorPosition = Math.min(editor.length, issue.cursor);
            });
        });
    }

    height: 860
    minimumHeight: 720
    minimumWidth: 960
    objectName: "managerWindow"
    title: qsTr("Plasma Share Uploader Settings")
    visible: true
    width: 1180

    footer: Label {
        bottomPadding: 3
        elide: Text.ElideRight
        leftPadding: 8
        rightPadding: 8
        text: root.controller.saving ? qsTr("Saving changes…") : root.controller.message
        textFormat: Text.PlainText
        topPadding: 3
    }

    Component.onCompleted: if (controller.hasEntry && !controller.draft.hasObject)
        tabs.currentIndex = 5
    onClosing: function (close) {
        if (!allowClose) {
            close.accepted = false;
            if (preferences.visible)
                preferences.dismiss();
            else
                root.controller.request("close");
        }
    }

    Connections {
        function onCloseReady() {
            root.allowClose = true;
            // Finish the original closing event before retrying an approved close.
            Qt.callLater(root.close);
        }
        function onShowTab(index) {
            tabs.currentIndex = index;
        }

        target: root.controller
    }
    Shortcut {
        sequences: [StandardKey.Save]

        enabled: !preferences.visible
        onActivated: root.controller.request("save")
    }
    Shortcut {
        sequences: [StandardKey.Close]

        enabled: !preferences.visible
        onActivated: root.controller.request("close")
    }
    SplitView {
        enabled: !root.controller.saving
        anchors.fill: parent
        anchors.margins: 8

        handle: Rectangle {
            color: SplitHandle.pressed ? root.palette.highlight : "transparent"
            implicitHeight: 8
            implicitWidth: 8
        }

        TargetSidebar {
            objectName: "targetSidebar"
            onPreferencesRequested: preferences.showPreferences()
            SplitView.maximumWidth: Math.max(210, root.width - 680)
            SplitView.minimumWidth: 210
            SplitView.preferredWidth: 256
            controller: root.controller
        }
        ColumnLayout {
            SplitView.fillWidth: true
            SplitView.minimumWidth: 640
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    ToolTip.text: root.controller.title
                    ToolTip.visible: titleHover.hovered
                    elide: Text.ElideRight
                    font.bold: true
                    font.pointSize: root.font.pointSize * 1.3
                    objectName: "targetTitle"
                    text: root.controller.title.replace(/\s+/g, " ")
                    textFormat: Text.PlainText

                    HoverHandler {
                        id: titleHover
                    }
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: root.controller.state
                    textFormat: Text.PlainText
                }
                Label {
                    Layout.fillWidth: true
                    ToolTip.text: text
                    ToolTip.visible: pathHover.hovered
                    elide: Text.ElideMiddle
                    text: root.controller.selectedPath.replace(/\s+/g, " ") || " "
                    textFormat: Text.PlainText

                    HoverHandler {
                        id: pathHover
                    }
                }
            }
            RowLayout {
                Button {
                    visible: root.controller.actions.showToggle
                    enabled: root.controller.actions.toggle
                    objectName: "toggleTarget"
                    text: root.controller.actions.toggleText

                    onClicked: root.controller.request("toggle")
                }
                Button {
                    visible: root.controller.actions.showCustomize
                    enabled: root.controller.actions.customize
                    text: root.controller.actions.customizeText

                    onClicked: root.controller.request("customize")
                }
                Button {
                    visible: root.controller.actions.showDuplicate
                    enabled: root.controller.actions.duplicate
                    objectName: "duplicateTarget"
                    text: qsTr("Duplicate")

                    onClicked: root.controller.request("duplicate")
                }
                Button {
                    enabled: root.controller.actions.export
                    objectName: "exportTarget"
                    text: qsTr("Export…")

                    onClicked: root.controller.request("export")
                }
                Button {
                    visible: root.controller.actions.restore || root.controller.actions.delete
                    text: qsTr("More…")
                    onClicked: more.open()

                    Menu {
                        id: more

                        MenuItem {
                            visible: root.controller.actions.restore
                            height: visible ? implicitHeight : 0
                            text: qsTr("Restore preset…")
                            onTriggered: root.controller.request("restore")
                        }
                        MenuItem {
                            enabled: root.controller.actions.delete
                            text: qsTr("Delete…")
                            onTriggered: root.controller.request("delete")
                        }
                    }
                }
            }
            TabBar {
                id: tabs

                // Keep native tab painting, but share the spare space between labels.
                FontMetrics {
                    id: metrics
                    font: root.font
                }
                readonly property real labelWidth: labels.reduce((sum, label) => sum + Math.ceil(metrics.advanceWidth(label)), 0)
                readonly property list<string> labels: [qsTr("General"), qsTr("Request"), qsTr("Credentials"), qsTr("Response"), qsTr("Before Upload"), qsTr("JSON"), qsTr("Test")]
                readonly property int tabPadding: Math.max(12, Math.floor((availableWidth - labelWidth - spacing * (labels.length - 1)) / labels.length))

                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitWidth: labelWidth + labels.length * 24
                enabled: root.controller.hasEntry && !root.controller.test.busy
                objectName: "editorTabs"

                Repeater {
                    model: tabs.labels

                    TabButton {
                        required property string modelData
                        text: modelData
                        width: Math.ceil(metrics.advanceWidth(text)) + tabs.tabPadding
                    }
                }
            }
            Frame {
                Layout.fillHeight: true
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                objectName: "editorFrame"
                padding: 0

                StackLayout {
                    anchors.fill: parent
                    currentIndex: tabs.currentIndex
                    enabled: root.controller.hasEntry

                    GeneralPage {
                        draft: root.controller.draft
                    }
                    RequestPage {
                        draft: root.controller.draft
                    }
                    CredentialsPage {
                        controller: root.controller.credentials
                        draft: root.controller.draft
                    }
                    ResponsePage {
                        draft: root.controller.draft
                    }
                    BeforeUploadPage {
                        draft: root.controller.draft
                    }
                    Item {
                        JsonPage {
                            anchors.fill: parent
                            anchors.margins: 10
                            draft: root.controller.draft
                        }
                    }
                    TestPage {
                        credentialInputPending: root.controller.credentials.inputPending || root.controller.credentials.busy
                        controller: root.controller.test
                        draft: root.controller.draft
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    objectName: "targetStatus"
                    text: root.controller.status
                    textFormat: Text.PlainText
                }
                Button {
                    enabled: root.controller.diagnosticText.length > 0
                    objectName: "targetDiagnostics"
                    text: qsTr("Details…")

                    onClicked: dialogs.showDetails()
                }
            }
            RowLayout {
                Button {
                    enabled: root.controller.actions.open
                    text: qsTr("Open JSON externally")

                    onClicked: root.controller.request("open")
                }
                Item {
                    Layout.fillWidth: true
                }
                Button {
                    visible: root.controller.dirty
                    enabled: !root.controller.test.busy
                    objectName: "discardTarget"
                    text: qsTr("Discard…")
                    onClicked: root.controller.request("discard")
                }
                Button {
                    enabled: root.controller.actions.save
                    objectName: "saveTarget"
                    text: root.controller.actions.saveText

                    onClicked: root.controller.request("save")
                }
            }
        }
    }
    PreferencesDialog {
        id: preferences
        controller: root.controller
    }
    ManagerDialogs {
        id: dialogs
        onIssueChosen: issue => Qt.callLater(root.navigateIssue, issue)

        controller: root.controller
    }
}
