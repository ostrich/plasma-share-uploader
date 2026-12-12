pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root
    objectName: "historyWindow"
    title: qsTr("Upload History")
    visible: true
    width: 1050
    height: 680
    minimumWidth: Math.max(800, actions.implicitWidth + 32)
    minimumHeight: 520

    property bool closeAfterSave: false
    readonly property bool interactive: !clearDialog.visible && !leave.visible && !warning.visible && !history.busy
    readonly property var entry: history.detail
    HistoryModel {
        id: history
        objectName: "historyModel"
        onSaved: if (root.closeAfterSave) root.close()
        onChanged: if (!busy && pending) root.closeAfterSave = false
    }
    Component.onCompleted: history.refresh()
    onActiveChanged: if (active && interactive) history.checkForUpdates()
    Timer {
        running: root.visible && root.interactive
        interval: 1500
        repeat: true
        onTriggered: history.checkForUpdates()
    }
    onClosing: close => {
        if (history.pending) {
            close.accepted = false;
            if (interactive) leave.open();
        }
    }
    Shortcut { sequences: [StandardKey.Close]; enabled: root.interactive; onActivated: root.close() }
    Shortcut { sequences: [StandardKey.Find]; enabled: root.interactive; onActivated: { search.forceActiveFocus(); search.selectAll(); } }
    Shortcut { sequences: [StandardKey.SelectAll]; enabled: root.interactive && !search.activeFocus; onActivated: history.selectAll() }
    Shortcut { sequences: [StandardKey.Copy]; enabled: root.interactive && !search.activeFocus; onActivated: history.copy("links") }
    Shortcut { sequences: [StandardKey.Save]; enabled: root.interactive; onActivated: history.save() }
    Shortcut { sequences: [StandardKey.Delete]; enabled: root.interactive && !search.activeFocus; onActivated: history.removeSelected(false) }

    component Wrapped: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    component LinkActions: RowLayout {
        id: link
        required property string kind
        Button {
            text: qsTr("Copy")
            onClicked: history.copy(link.kind)
        }
        Button {
            text: qsTr("Open")
            onClicked: history.open(link.kind, root.entry.id)
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8
        RowLayout {
            TextField {
                id: search
                objectName: "historySearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Search files, targets or links")
                onTextChanged: history.filter(text, history.targetFilter)
                Keys.onEscapePressed: clear()
            }
            ComboBox {
                objectName: "historyTarget"
                Layout.preferredWidth: 210
                model: [qsTr("All targets")].concat(Array.from(history.targets))
                currentIndex: history.targets.indexOf(history.targetFilter) + 1
                onActivated: index => history.filter(search.text, index ? history.targets[index - 1] : "")
            }
            Button {
                text: qsTr("Refresh")
                enabled: !history.busy
                onClicked: history.refresh()
            }
        }
        Wrapped {
            visible: text.length > 0
            text: history.message
        }
        SplitView {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumHeight: 0
            ColumnLayout {
                SplitView.fillWidth: true
                SplitView.minimumWidth: 400
                spacing: 0
                Row {
                    id: header
                    Layout.fillWidth: true
                    property int column: 2
                    property bool descending: true
                    Repeater {
                        model: [qsTr("Filename"), qsTr("Target"), qsTr("Uploaded")]
                        Button {
                            required property int index
                            required property string modelData
                            width: header.width * (index === 1 ? 0.27 : 0.365)
                            text: modelData + (header.column !== index ? "" : header.descending ? " ▼" : " ▲")
                            onClicked: {
                                header.descending = header.column === index ? !header.descending : index === 2;
                                header.column = index;
                                history.order(index, header.descending);
                            }
                        }
                    }
                }
                ListView {
                    id: files
                    objectName: "historyList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: history.view
                    clip: true
                    focus: true
                    keyNavigationEnabled: false
                    ScrollBar.vertical: ScrollBar {}
                    Keys.onPressed: event => {
                        if (![Qt.Key_Up, Qt.Key_Down, Qt.Key_Space].includes(event.key)) return;
                        event.accepted = true;
                        if (event.key === Qt.Key_Up) decrementCurrentIndex();
                        if (event.key === Qt.Key_Down) incrementCurrentIndex();
                        history.select(currentIndex, !!(event.modifiers & Qt.ControlModifier), !!(event.modifiers & Qt.ShiftModifier));
                    }
                    delegate: ItemDelegate {
                        id: row
                        required property int index
                        required property bool marked
                        required property string filename
                        required property string service
                        required property string uploaded
                        width: files.width
                        height: Math.max(40, font.pointSize * 2 + 14)
                        padding: 0
                        highlighted: marked
                        Accessible.name: filename + ", " + service + ", " + uploaded
                        ToolTip.text: Accessible.name
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        onClicked: history.select(index, false, false)
                        contentItem: Row {
                            id: cells
                            Repeater {
                                model: [row.filename, row.service, row.uploaded]
                                Label {
                                    required property string modelData
                                    required property int index
                                    width: row.width * (index === 1 ? 0.27 : 0.365)
                                    leftPadding: 8
                                    rightPadding: index === 2 ? 17 : 6
                                    height: row.height
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                    text: modelData
                                    color: row.marked ? palette.highlightedText : palette.text
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: mouse => {
                                files.currentIndex = row.index;
                                files.forceActiveFocus();
                                history.select(row.index, !!(mouse.modifiers & Qt.ControlModifier), !!(mouse.modifiers & Qt.ShiftModifier));
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: !files.count
                        text: history.busy ? qsTr("Loading…") : history.total > history.pending ? qsTr("No matching uploads") : qsTr("No uploads in history")
                    }
                }
            }
            PageScrollView {
                id: details
                // Keep wrapped links at a stable width as the transient scrollbar appears.
                ScrollBar.vertical: ScrollBar { id: detailBar }
                rightPadding: padding + (mirrored ? 0 : detailBar.implicitWidth)
                leftPadding: padding + (mirrored ? detailBar.implicitWidth : 0)
                readonly property string entryId: root.entry.id ?? ""
                onEntryIdChanged: {
                    const viewport = contentItem as Flickable;
                    if (viewport) viewport.contentY = 0;
                }
                SplitView.minimumWidth: 260
                SplitView.preferredWidth: 340
                ColumnLayout {
                    width: details.availableWidth
                    spacing: 8
                    Wrapped {
                        font.bold: true
                        text: history.selected === 1 ? root.entry.filename ?? "" : history.selected
                            ? qsTr("%1 uploads selected").arg(history.selected) : qsTr("Select an upload to see its links.")
                    }
                    Wrapped {
                        visible: history.selected > 1
                        text: qsTr("Copy Links uses your clipboard preferences and the order shown.")
                    }
                    ColumnLayout {
                        visible: history.selected === 1
                        Layout.fillWidth: true
                        spacing: 8
                        Wrapped { text: (root.entry.service ?? "") + " (" + (root.entry.targetId ?? "") + ")" }
                        Wrapped { text: root.entry.date ?? "" }
                        Wrapped { font.bold: true; text: qsTr("Share link") }
                        Wrapped { text: root.entry.url ?? "" }
                        LinkActions { kind: "url" }
                        Wrapped { visible: !!root.entry.thumbnail; font.bold: true; text: qsTr("Thumbnail link") }
                        Wrapped { visible: !!root.entry.thumbnail; text: root.entry.thumbnail ?? "" }
                        LinkActions { visible: !!root.entry.thumbnail; kind: "thumbnail" }
                        Wrapped { visible: !!root.entry.hasDeletion; font.bold: true; text: qsTr("Deletion link") }
                        RowLayout {
                            visible: !!root.entry.hasDeletion
                            Button { text: qsTr("Copy"); onClicked: history.copy("deletion") }
                            Button {
                                objectName: "openDeletion"
                                text: qsTr("Open…")
                                onClicked: {
                                    warning.entryId = root.entry.id;
                                    warning.open();
                                }
                            }
                        }
                    }
                }
            }
        }
        Wrapped {
            text: history.pending ? qsTr("%1 pending removals. Save to remove local entries only.").arg(history.pending)
                : qsTr("%1 shown · %2 selected").arg(files.count).arg(history.selected)
                  + (history.recording ? "" : qsTr(" · Recording is off"))
        }
        RowLayout {
            id: actions
            Layout.fillWidth: true
            enabled: !history.busy
            Button { text: qsTr("Copy Links"); enabled: history.selected > 0; onClicked: history.copy("links") }
            Button { text: qsTr("Remove Selected"); enabled: history.selected > 0; onClicked: history.removeSelected(false) }
            Button {
                objectName: "clearHistory"
                text: qsTr("Clear History…")
                enabled: history.total > history.pending
                onClicked: clearDialog.open()
            }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Discard"); enabled: history.pending > 0; onClicked: history.discard() }
            Button { text: qsTr("Save"); enabled: history.pending > 0; onClicked: history.save() }
            Button { text: qsTr("Close"); onClicked: root.close() }
        }
    }

    component Prompt: Dialog {
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 460
        modal: true
    }
    Prompt {
        id: warning
        property string entryId
        objectName: "deletionWarning"
        title: qsTr("Open deletion link?")
        standardButtons: Dialog.Open | Dialog.Cancel
        contentItem: Wrapped { text: qsTr("Opening this link in a browser may immediately delete the uploaded file from the service. Continue?") }
        onAccepted: history.open("deletion", entryId)
    }
    Prompt {
        id: clearDialog
        objectName: "clearConfirmation"
        title: qsTr("Clear all history?")
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: Wrapped { text: qsTr("Mark all local entries for removal, including filtered-out uploads? Save to apply. Files will stay online.") }
        onAccepted: history.removeSelected(true)
    }
    Prompt {
        id: leave
        objectName: "leaveHistory"
        title: qsTr("Unsaved removals")
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel
        contentItem: Wrapped { text: qsTr("Save pending removals before closing?") }
        onAccepted: { root.closeAfterSave = true; history.save(); }
        onDiscarded: { history.discard(); root.close(); }
    }
}
