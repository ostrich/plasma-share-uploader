import QtQuick
import QtQuick.Controls
import QtTest
import ShareUploader
import ShareUploaderTests

Item {
    TestCase {
        name: "HistoryWindow"
        when: windowShown
        property var win
        function item(name) {
            const obj = findChild(win, name) || Fixture.findItem(win, name);
            verify(!!obj, name);
            return obj;
        }
        function cleanup() {
            if (win) win.destroy();
            wait(0);
            Fixture.clear();
        }
        function test_history() {
            Fixture.reset();
            verify(Fixture.seedHistory());
            const comp = Qt.createComponent("qrc:/qt/qml/ShareUploader/HistoryWindow.qml");
            compare(comp.status, Component.Ready, comp.errorString());
            win = comp.createObject(null);
            win.requestActivate();
            const model = item("historyModel");
            const list = item("historyList");
            tryCompare(list, "count", 15);
            waitForRendering(win.contentItem);
            tryVerify(() => !!list.itemAtIndex(0));
            mouseClick(list.itemAtIndex(0));
            compare(model.selected, 1);
            verify(model.detail.hasDeletion);
            verify(Fixture.screenshot(win, "history-single"));
            item("openDeletion").click();
            const warning = item("deletionWarning");
            tryCompare(warning, "opened", true);
            verify(Fixture.screenshot(win, "history-warning"));
            mouseClick(warning.standardButton(Dialog.Cancel));
            tryCompare(warning, "visible", false);
            mouseClick(list.itemAtIndex(2), 10, 10, Qt.LeftButton, Qt.ControlModifier);
            compare(model.selected, 2);
            win.width = win.minimumWidth;
            win.height = win.minimumHeight;
            waitForRendering(win.contentItem);
            verify(Fixture.screenshot(win, "history-multiple"));
            keyClick(Qt.Key_F, Qt.ControlModifier);
            const search = item("historySearch");
            tryCompare(search, "activeFocus", true);
            Fixture.typeText(search, "panorama");
            tryCompare(list, "count", 1);
            compare(model.selected, 1);
            verify(Fixture.screenshot(win, "history-small"));
            const open = item("openDeletion");
            let details = open.parent;
            while (details && !(details instanceof ScrollView))
                details = details.parent;
            verify(!!details);
            const viewport = details.contentItem;
            viewport.contentY = Math.max(0, viewport.contentHeight - viewport.height);
            waitForRendering(win.contentItem);
            const atBottom = open.mapToItem(details, 0, open.height);
            verify(atBottom.y <= details.height + 1 && atBottom.y >= open.height);
            verify(Fixture.screenshot(win, "history-small-actions"));
            mouseClick(item("clearHistory"));
            const clear = item("clearConfirmation");
            tryCompare(clear, "opened", true);
            mouseClick(clear.standardButton(Dialog.Ok));
            tryCompare(model, "pending", 15);
            tryCompare(clear, "visible", false);
            win.close();
            const leave = item("leaveHistory");
            tryCompare(leave, "opened", true);
            mouseClick(leave.standardButton(Dialog.Cancel));
            tryCompare(leave, "visible", false);
            model.discard();
            compare(list.count, 1);
            tryVerify(() => !!list.itemAtIndex(0));
            mouseClick(list.itemAtIndex(0));
            keyClick(Qt.Key_Delete);
            tryCompare(model, "pending", 1);
            keyClick(Qt.Key_S, Qt.ControlModifier);
            tryCompare(model, "total", 14);
            compare(model.pending, 0);
            search.clear();
            list.forceActiveFocus();
            keyClick(Qt.Key_A, Qt.ControlModifier);
            tryCompare(model, "selected", 14);
            keyClick(Qt.Key_Delete);
            compare(model.pending, 14);
            win.close();
            tryCompare(leave, "opened", true);
            mouseClick(leave.standardButton(Dialog.Discard));
            tryCompare(win, "visible", false);
            compare(Fixture.historySize(), 14);
        }
    }
}
