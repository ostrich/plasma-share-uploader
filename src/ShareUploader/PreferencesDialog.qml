pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root

    required property TargetManagerController controller
    property var config: ({ ids: [""], labels: [], error: "" })
    property bool saving: false
    property bool clearIcons: false
    property string failure
    property string original
    readonly property list<string> formats: ["plain", "markdown", "bbcode", "html"]
    readonly property list<string> separators: ["\n", "\n\n", ", ", " "]
    readonly property var values: ({
        fetchFavicons: favicons.checked, fetchRemoteIcons: remoteIcons.checked,
        rememberLast: remember.checked, preferredTarget: config.ids[preferred.currentIndex] ?? "",
        copyLinks: copyLinks.checked, copyPartial: partial.checked,
        linkFormat: formats[format.currentIndex], separator: separators[separator.currentIndex],
        notifySuccess: success.checked, notifyFailure: failureNotice.checked, notifyPartial: partialNotice.checked,
        historyEnabled: historyPage.recording, historyExcludedTargets: historyPage.excluded,
        historyMaxAgeDays: historyPage.ageDays, historyMaxEntries: historyPage.entryLimit,
        timeoutSeconds: Number(timeout.text), stopOnFailure: stop.checked
    })
    readonly property bool dirty: !historyPage.valid || clearIcons || original !== JSON.stringify(values)

    objectName: "preferencesDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    Overlay.modal: Rectangle { color: "#50000000" }
    focus: true
    closePolicy: Popup.NoAutoClose
    width: Math.min(720, parent.width - 40)
    height: Math.min(Math.max(540, font.pointSize * 45), parent.height - 40)
    padding: 18

    function loadValues(p: var) {
        historyPage.loadValues(p);
        favicons.checked = p.fetchFavicons;
        remoteIcons.checked = p.fetchRemoteIcons;
        remember.checked = p.rememberLast;
        preferred.currentIndex = config.ids.indexOf(p.preferredTarget);
        copyLinks.checked = p.copyLinks;
        partial.checked = p.copyPartial;
        format.currentIndex = formats.indexOf(p.linkFormat);
        separator.currentIndex = separators.indexOf(p.separator);
        success.checked = p.notifySuccess;
        failureNotice.checked = p.notifyFailure;
        partialNotice.checked = p.notifyPartial;
        timeout.text = String(p.timeoutSeconds);
        stop.checked = p.stopOnFailure;
        clearIcons = false;
        failure = "";
    }

    function showPreferences() {
        config = controller.openPreferences();
        loadValues(config.values);
        original = JSON.stringify(values);
        sections.currentIndex = 0;
        open();
    }

    function save() { submit(0); }

    function submit(confirmedCount: int) {
        if (saving || !dirty || config.error)
            return;
        if (!timeout.acceptableInput) {
            sections.currentIndex = 3;
            timeout.forceActiveFocus();
            failure = qsTr("Enter an inactivity timeout between 1 and 3600 seconds.");
            return;
        }
        if (!historyPage.valid) {
            sections.currentIndex = 4;
            failure = qsTr("Enter 1–36500 days or 1–1000000 uploads for each enabled limit.");
            return;
        }
        failure = "";
        saving = true;
        controller.savePreferences(values, clearIcons, confirmedCount);
    }

    Connections {
        target: root.controller
        function onPreferencesFinished(error: string, previewCount: int) {
            root.saving = false;
            root.failure = error;
            if (previewCount) {
                prune.count = previewCount;
                prune.open();
            } else if (!error) {
                root.close();
            }
        }
    }

    Dialog {
        id: prune
        objectName: "confirmRetention"
        property int count
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, root.width)
        title: qsTr("Apply retention limits?")
        modal: true
        standardButtons: Dialog.Save | Dialog.Cancel
        onAccepted: root.submit(count)
        contentItem: Hint {
            text: qsTr("Saving will permanently remove %1 local history entries. Uploaded files will stay online.").arg(prune.count)
        }
    }

    function dismiss() {
        if (saving || historyPage.editing || prune.visible || abandon.visible)
            return;
        if (dirty)
            abandon.open();
        else
            close();
    }

    component Hint: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    contentItem: ColumnLayout {
        enabled: !root.saving
        spacing: 12
        Shortcut {
            sequences: [StandardKey.Save]
            enabled: root.visible && !root.saving && !abandon.visible && !prune.visible && !historyPage.editing
            onActivated: root.save()
        }
        Shortcut {
            sequences: [StandardKey.Close, "Escape"]
            enabled: root.visible && !root.saving && !abandon.visible && !prune.visible && !historyPage.editing
            onActivated: root.dismiss()
        }
        Label {
            text: qsTr("Preferences")
            font.bold: true
            font.pointSize: root.font.pointSize * 1.25
        }
        TabBar {
            id: sections
            objectName: "preferenceTabs"
            Layout.fillWidth: true
            TabButton { text: qsTr("General") }
            TabButton { text: qsTr("Clipboard") }
            TabButton { text: qsTr("Notifications") }
            TabButton { text: qsTr("Network") }
            TabButton { text: qsTr("History") }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            currentIndex: sections.currentIndex
            enabled: !root.config.error

            PageScrollView {
                id: general
                ColumnLayout {
                    width: general.availableWidth
                    spacing: 6
                    CheckBox {
                        id: favicons
                        objectName: "fetchFavicons"
                        text: qsTr("Automatically fetch favicons")
                    }
                    CheckBox {
                        id: remoteIcons
                        objectName: "fetchRemoteIcons"
                        text: qsTr("Allow remote icons specified by targets")
                    }
                    Hint {
                        text: qsTr("Opening Share can contact services before you choose one. Turn off both options to use only local and cached icons.")
                    }
                    Button {
                        objectName: "clearIcons"
                        text: root.clearIcons ? qsTr("Undo cache clearing") : qsTr("Clear icon cache on Save")
                        onClicked: root.clearIcons = !root.clearIcons
                    }
                    RowLayout {
                        Layout.topMargin: 8
                        Label { text: qsTr("Preferred target") }
                        ComboBox {
                            id: preferred
                            objectName: "preferredTarget"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            model: root.config.labels
                            ToolTip.text: currentText
                            ToolTip.visible: hovered
                        }
                    }
                    CheckBox {
                        id: remember
                        objectName: "rememberLast"
                        text: qsTr("Remember the last selected target")
                    }
                    Hint {
                        text: qsTr("Share highlights the last choice when available, then the preferred target. You always choose before uploading.")
                    }
                }
            }

            PageScrollView {
                id: clipboard
                ColumnLayout {
                    width: clipboard.availableWidth
                    spacing: 10
                    CheckBox {
                        id: copyLinks
                        objectName: "copyLinks"
                        text: qsTr("Automatically copy uploaded links")
                    }
                    CheckBox {
                        id: partial
                        objectName: "copyPartial"
                        enabled: copyLinks.checked
                        text: qsTr("Copy successful links when some uploads fail")
                    }
                    GridLayout {
                        columns: 2
                        Layout.fillWidth: true
                        enabled: copyLinks.checked
                        Label { text: qsTr("Link format") }
                        ComboBox {
                            id: format
                            objectName: "linkFormat"
                            Layout.fillWidth: true
                            model: [qsTr("Plain URL"), qsTr("Markdown"), qsTr("BBCode"), qsTr("HTML")]
                        }
                        Label { text: qsTr("Separate links with") }
                        ComboBox {
                            id: separator
                            objectName: "linkSeparator"
                            Layout.fillWidth: true
                            model: [qsTr("New line"), qsTr("Blank line"), qsTr("Comma and space"), qsTr("Space")]
                        }
                    }
                    Label { text: qsTr("Preview"); visible: copyLinks.checked }
                    Hint {
                        objectName: "linkPreview"
                        visible: copyLinks.checked
                        text: root.controller.linkPreview(root.values)
                    }
                }
            }

            PageScrollView {
                id: notifications
                ColumnLayout {
                    width: notifications.availableWidth
                    spacing: 10
                    Hint { text: qsTr("Show a desktop notification when") }
                    CheckBox {
                        id: success
                        objectName: "notifySuccess"
                        text: qsTr("All files upload successfully")
                    }
                    CheckBox {
                        id: failureNotice
                        objectName: "notifyFailure"
                        text: qsTr("The upload fails completely")
                    }
                    CheckBox {
                        id: partialNotice
                        objectName: "notifyPartial"
                        text: qsTr("Only some files upload successfully")
                    }
                    Hint { text: qsTr("The sharing application still receives upload results and errors.") }
                }
            }

            PageScrollView {
                id: network
                ColumnLayout {
                    width: network.availableWidth
                    spacing: 10
                    RowLayout {
                        Label { text: qsTr("Upload inactivity timeout") }
                        TextField {
                            id: timeout
                            objectName: "timeoutSeconds"
                            Layout.preferredWidth: 90
                            maximumLength: 4
                            validator: IntValidator { bottom: 1; top: 3600; locale: "C" }
                            inputMethodHints: Qt.ImhDigitsOnly
                            Accessible.name: qsTr("Upload inactivity timeout in seconds")
                        }
                        Label { text: qsTr("seconds") }
                    }
                    Hint { text: qsTr("Allow 1–3600 seconds without network activity. This does not limit total upload or preprocessing time.") }
                    CheckBox {
                        id: stop
                        objectName: "stopOnFailure"
                        text: qsTr("Stop the batch when a file fails")
                    }
                    Hint { text: qsTr("When off, Share continues with the remaining files. Failed files are never retried automatically.") }
                }
            }
            HistoryPreferences {
                id: historyPage
                targets: root.config.historyTargets ?? []
                onOpenRequested: root.controller.openHistory()
            }
        }
        Hint {
            visible: text.length > 0
            text: root.config.error || root.failure
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "preferencesDefaults"
                text: qsTr("Restore Defaults")
                enabled: !root.config.error
                onClicked: root.loadValues(root.config.defaults)
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "preferencesDiscard"
                text: root.dirty ? qsTr("Discard") : qsTr("Close")
                onClicked: root.close()
            }
            Button {
                objectName: "preferencesSave"
                text: qsTr("Save")
                enabled: root.dirty && !root.config.error
                onClicked: root.save()
            }
        }
    }

    Dialog {
        id: abandon
        objectName: "discardPreferences"
        parent: Overlay.overlay
        anchors.centerIn: parent
        title: qsTr("Unsaved preferences")
        modal: true
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel
        onAccepted: root.save()
        onDiscarded: root.close()
        Label { text: qsTr("Save preferences before closing?") }
    }
}
