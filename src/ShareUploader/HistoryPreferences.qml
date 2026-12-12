pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

PageScrollView {
    id: root

    required property var targets
    property var excluded: []
    readonly property bool editing: exclusions.visible
    readonly property bool recording: record.checked
    readonly property int ageDays: age.checked ? Number(days.text) : 0
    readonly property int entryLimit: count.checked ? Number(entries.text) : 0
    readonly property bool valid: (!age.checked || days.acceptableInput) && (!count.checked || entries.acceptableInput)
    signal openRequested()

    function loadValues(p: var) {
        record.checked = p.historyEnabled;
        excluded = Array.from(p.historyExcludedTargets);
        age.checked = p.historyMaxAgeDays > 0;
        days.text = String(p.historyMaxAgeDays || 90);
        count.checked = p.historyMaxEntries > 0;
        entries.text = String(p.historyMaxEntries || 5000);
    }

    component Note: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
    }

    ColumnLayout {
        width: root.availableWidth
        spacing: 6
        RowLayout {
            CheckBox {
                id: record
                objectName: "historyEnabled"
                text: qsTr("Record successful uploads")
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Open History…")
                onClicked: root.openRequested()
            }
        }
        Note {
            text: qsTr("Filenames, services, times and links are stored locally without encryption. Anyone with a deletion link may be able to delete the file. Turning recording off keeps existing history.")
        }
        Button {
            objectName: "manageExclusions"
            text: qsTr("Excluded targets (%1)…").arg(root.excluded.length)
            onClicked: {
                exclusions.draft = root.excluded.slice();
                search.clear();
                exclusions.open();
            }
        }
        Label {
            Layout.topMargin: 6
            font.bold: true
            text: qsTr("Retention")
        }
        GridLayout {
            columns: 3
            CheckBox {
                id: age
                objectName: "limitAge"
                text: qsTr("Remove entries older than")
            }
            TextField {
                id: days
                objectName: "historyDays"
                enabled: age.checked
                Layout.preferredWidth: 110
                validator: IntValidator { bottom: 1; top: 36500; locale: "C" }
                maximumLength: 5
                Accessible.name: qsTr("Maximum age in days")
            }
            Label { text: qsTr("days") }
            CheckBox {
                id: count
                objectName: "limitEntries"
                text: qsTr("Keep only the newest")
            }
            TextField {
                id: entries
                objectName: "historyEntries"
                enabled: count.checked
                Layout.preferredWidth: 110
                validator: IntValidator { bottom: 1; top: 1000000; locale: "C" }
                maximumLength: 7
                Accessible.name: qsTr("Maximum number of uploads")
            }
            Label { text: qsTr("uploads") }
        }
        Note {
            text: age.checked || count.checked
                ? qsTr("The first limit reached applies. Cleanup runs when recording, opening History or saving limit changes.")
                : qsTr("With both limits off, history is kept until you remove it.")
        }
    }

    Dialog {
        id: exclusions
        property var draft: []
        objectName: "historyExclusions"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(540, parent.width - 40)
        height: Math.min(460, parent.height - 40)
        title: qsTr("Exclude targets from history")
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: root.excluded = draft
        contentItem: ColumnLayout {
            Note { text: qsTr("Checked targets are excluded on this computer by ID. New IDs need separate exclusions. Existing entries are kept.") }
            TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: qsTr("Search targets")
            }
            ListView {
                id: list
                objectName: "exclusionList"
                clip: true
                Layout.fillHeight: true
                Layout.fillWidth: true
                ScrollBar.vertical: ScrollBar {}
                model: root.targets.filter(t => (t.name + " " + t.id).toLowerCase().includes(search.text.trim().toLowerCase()))
                delegate: CheckDelegate {
                    required property var modelData
                    width: list.width - 16
                    text: modelData.name.replace(/\s+/g, " ") + " (" + modelData.id + ")"
                    ToolTip.text: text
                    ToolTip.visible: hovered
                    checked: exclusions.draft.includes(modelData.id)
                    onToggled: exclusions.draft = checked ? exclusions.draft.concat([modelData.id])
                                                          : exclusions.draft.filter(v => v !== modelData.id)
                }
                Label {
                    anchors.centerIn: parent
                    visible: !list.count
                    text: qsTr("No matching targets")
                }
            }
        }
    }
}
