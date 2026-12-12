import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as SystemDialogs
import QtTest
import ShareUploader
import ShareUploaderTests

Item {
    id: root

    height: 860
    width: 1180

    TestCase {
        id: tests

        property var comp
        property var win

        function bounds(obj) {
            const point = obj.mapToItem(win.contentItem, 0, 0);
            return [point.x, point.y, obj.width, obj.height];
        }
        function cleanup() {
            if (win)
                win.destroy();

            if (comp)
                comp.destroy();

            wait(0);
            Fixture.clear();
        }
        function edit(name, value) {
            const obj = item(name);
            obj.forceActiveFocus();
            obj.selectAll();
            Fixture.typeText(obj, value);
        }
        function init() {
            Fixture.reset();
            comp = Qt.createComponent("qrc:/qt/qml/ShareUploader/ManagerWindow.qml");
            compare(comp.status, Component.Ready, comp.errorString());
            win = comp.createObject(null, {
                "controller": Fixture.manager
            });
            verify(win !== null);
            win.requestActivate();
            tryCompare(win, "visible", true);
            waitForRendering(win.contentItem);
        }
        function item(name) {
            const obj = findChild(win, name) || Fixture.findItem(win, name);
            verify(!!obj, "Object exists");
            return obj;
        }
        function tab(index) {
            const tabs = item("editorTabs");
            mouseClick(tabs.itemAt(index));
            waitForRendering(win.contentItem);
        }
        function test_historyPreferences() {
            verify(Fixture.seedHistory());
            function openHistoryPrefs() {
                mouseClick(item("openPreferences"));
                tryCompare(item("preferencesDialog"), "opened", true);
                mouseClick(item("preferenceTabs").itemAt(4));
                waitForRendering(win.contentItem);
            }
            openHistoryPrefs();
            const dialog = item("preferencesDialog");
            verify(!item("historyEnabled").checked);
            mouseClick(item("historyEnabled"));
            mouseClick(item("manageExclusions"));
            const exclusions = item("historyExclusions");
            tryCompare(exclusions, "opened", true);
            verify(Fixture.screenshot(win, "history-exclusions"));
            mouseClick(item("exclusionList").itemAtIndex(0));
            mouseClick(exclusions.standardButton(Dialog.Ok));
            tryCompare(exclusions, "visible", false);
            compare(dialog.values.historyExcludedTargets.length, 1);
            item("limitEntries").click();
            edit("historyEntries", "0");
            item("preferencesSave").click();
            verify(dialog.failure.length > 0);
            edit("historyEntries", "5");
            verify(Fixture.screenshot(win, "history-preferences"));
            item("preferencesSave").click();
            const prune = item("confirmRetention");
            tryCompare(prune, "opened", true);
            compare(prune.count, 10);
            compare(Fixture.historySize(), 15);
            mouseClick(prune.standardButton(Dialog.Cancel));
            tryCompare(prune, "visible", false);
            item("preferencesSave").click();
            tryCompare(prune, "opened", true);
            compare(prune.count, 10);
            mouseClick(prune.standardButton(Dialog.Save));
            tryCompare(dialog, "visible", false);
            openHistoryPrefs();
            verify(item("historyEnabled").checked);
            compare(dialog.values.historyExcludedTargets.length, 1);
            compare(dialog.values.historyMaxEntries, 5);
            compare(Fixture.historySize(), 5);
            verify(!dialog.dirty);
            verify(Fixture.screenshot(win, "history-saved"));
            item("preferencesDiscard").click();
        }
        function test_preferences() {
            const m = Fixture.manager;
            win.width = 960;
            win.height = 720;
            item("targetSidebar").SplitView.preferredWidth = 280;
            waitForRendering(win.contentItem);
            const saved = Fixture.saved("a-valid.json");
            edit("displayName", "Not saved yet");
            verify(m.dirty);
            function openPrefs() {
                mouseClick(item("openPreferences"));
                const prefs = item("preferencesDialog");
                tryCompare(prefs, "opened", true);
                return prefs;
            }
            const dialog = openPrefs();
            const tabs = item("preferenceTabs");
            function section(index, name) {
                mouseClick(tabs.itemAt(index));
                tryCompare(tabs, "currentIndex", index);
                waitForRendering(win.contentItem, 200);
                verify(Fixture.screenshot(win, "preferences-" + name));
            }
            verify(!dialog.dirty);
            mouseClick(item("fetchFavicons"));
            keyClick(Qt.Key_Escape);
            const prompt = item("discardPreferences");
            tryCompare(prompt, "opened", true);
            mouseClick(prompt.standardButton(Dialog.Cancel));
            tryCompare(prompt, "visible", false);
            verify(dialog.opened && dialog.dirty);
            mouseClick(item("preferencesDiscard"));
            tryCompare(dialog, "visible", false);
            openPrefs();
            verify(item("fetchFavicons").checked);
            section(0, "general");
            const save = item("preferencesSave");
            const defaults = item("preferencesDefaults");
            const discard = item("preferencesDiscard");
            verify(defaults.mapToItem(discard, defaults.width, 0).x <= 0);
            verify(discard.mapToItem(save, discard.width, 0).x <= 0);
            mouseClick(item("fetchFavicons"));
            mouseClick(item("fetchRemoteIcons"));
            mouseClick(item("clearIcons"));
            item("preferredTarget").forceActiveFocus();
            tryCompare(item("preferredTarget"), "activeFocus", true);
            keyClick(Qt.Key_Down);
            compare(item("preferredTarget").currentIndex, 1);
            item("rememberLast").click();
            section(1, "clipboard");
            item("linkFormat").forceActiveFocus();
            keyClick(Qt.Key_Down);
            verify(item("linkPreview").text.includes("[Link]"));
            item("linkSeparator").forceActiveFocus();
            keyClick(Qt.Key_Down);
            verify(item("linkPreview").text.includes("\n\n"));
            mouseClick(item("copyLinks"));
            verify(!item("copyPartial").enabled);
            section(2, "notifications");
            mouseClick(item("notifyFailure"));
            section(3, "network");
            mouseClick(item("stopOnFailure"));
            edit("timeoutSeconds", "0");
            mouseClick(item("preferencesSave"));
            verify(dialog.visible && dialog.failure.length > 0);
            edit("timeoutSeconds", "60");
            keyClick(Qt.Key_S, Qt.ControlModifier);
            compare(dialog.failure, "");
            tryCompare(dialog, "visible", false);
            verify(m.dirty);
            compare(Fixture.saved("a-valid.json"), saved);
            openPrefs();
            verify(!dialog.dirty);
            verify(!item("fetchFavicons").checked);
            verify(!item("fetchRemoteIcons").checked);
            verify(item("rememberLast").checked);
            compare(item("preferredTarget").currentIndex, 1);
            verify(!item("copyLinks").checked);
            compare(item("linkFormat").currentIndex, 1);
            compare(item("linkSeparator").currentIndex, 1);
            verify(!item("notifyFailure").checked);
            verify(!item("stopOnFailure").checked);
            compare(item("timeoutSeconds").text, "60");
            mouseClick(item("preferencesDefaults"));
            verify(dialog.dirty);
            mouseClick(item("preferencesSave"));
            tryCompare(dialog, "visible", false);
            openPrefs();
            verify(!dialog.dirty);
            verify(item("fetchFavicons").checked);
            compare(item("timeoutSeconds").text, "30");
            mouseClick(item("preferencesDiscard"));
        }
        function test_duplicateHeaderFocus() {
            const manager = Fixture.manager;
            manager.draft.setValue(["request", "headers"], {
                "Accept": "json", "Authorization": "first", "authorization": "second"
            });
            const index = manager.issues.findIndex(issue => issue.path.join("/") === "request/headers/authorization");
            verify(index >= 0);
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue." + index));
            tryCompare(item("diagnosticsDialog"), "visible", false);
            tryCompare(item("editorTabs"), "currentIndex", 1);
            tryCompare(item("request.headers.name.2"), "activeFocus", true);
        }
        function test_targetActions() {
            const manager = Fixture.manager;
            win.width = 960;
            win.height = 720;
            tryCompare(win, "width", 960);
            tryCompare(win, "height", 720);
            item("targetSidebar").SplitView.preferredWidth = 280;
            const remove = item("deleteTarget");
            const restore = item("restoreTarget");
            const exportButton = item("exportTarget");
            const dialog = item("confirmChanges");
            waitForRendering(win.contentItem);
            verify(remove.visible && remove.enabled && !restore.visible);
            compare(remove.height, exportButton.height);
            compare(remove.y, exportButton.y);
            verify(remove.x >= exportButton.x + exportButton.width);
            verify(Fixture.screenshot(win, "actions-custom"));
            mouseClick(remove);
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.No));
            tryCompare(dialog, "visible", false);
            verify(!manager.dirty);

            manager.request("presets");
            manager.request("toggle");
            mouseClick(item("saveTarget"));
            tryCompare(manager, "dirty", false);
            waitForRendering(win.contentItem);
            verify(item("toggleTarget").enabled && !remove.visible && !restore.visible);
            verify(Fixture.screenshot(win, "actions-linked"));
            manager.request("customize");
            mouseClick(item("saveTarget"));
            tryCompare(manager, "dirty", false);
            tryCompare(restore, "visible", true);
            waitForRendering(win.contentItem);
            verify(remove.visible && remove.enabled);
            compare(remove.height, restore.height);
            verify(remove.x >= restore.x + restore.width || remove.y >= restore.y + restore.height);
            verify(remove.x + remove.width <= remove.parent.width);
            verify(bounds(remove)[1] + remove.height <= bounds(item("editorTabs"))[1]);
            verify(Fixture.screenshot(win, "actions-customized"));
        }
        function test_presetInspection() {
            const manager = Fixture.manager;
            win.width = 960;
            win.height = 720;
            item("targetSidebar").SplitView.preferredWidth = 280;
            manager.search = "nothing";
            manager.request("presets");
            compare(manager.search, "");
            compare(manager.selectedIndex, 0);
            manager.request("toggle");
            verify(manager.dirty);
            waitForRendering(win.contentItem);
            verify(item("saveTarget").enabled);
            mouseClick(item("saveTarget"));
            tryCompare(manager, "dirty", false);
            verify(!manager.draft.editable);
            tab(4);
            let view = item("preRules");
            while (view && view.contentY === undefined)
                view = view.parent;
            verify(view && view.enabled);
            const frame = item("editorFrame");
            for (let i = 0; i < 12; ++i)
                mouseWheel(frame, 45, 240, 0, -120);
            tryVerify(() => view.contentY >= view.contentHeight - view.height - 1);
            const last = item("preUpload.0.commands.0.argv.value.2");
            verify(last.readOnly);
            verify(last.mapToItem(frame, 0, last.height).y <= frame.height);
            const commands = item("preCommands");
            verify(commands.mapToItem(frame, commands.width, 0).x <= frame.width);
            verify(!item("preCommands.add").enabled);
            verify(!manager.dirty);
            manager.request("presets");
            verify(!item("toggleTarget").visible);
            manager.request("select", manager.targets.pathAt(1));
            verify(item("toggleTarget").visible);
            verify(!item("duplicateTarget").visible);
            verify(!manager.actions.showCustomize);
        }
        function chooseBinding(index) {
            const selector = item("credentialBinding");
            compare(selector.currentIndex, -1);
            verify(!item("storeSecret").visible);
            selector.forceActiveFocus();
            for (let i = 0; i <= index; ++i)
                keyClick(Qt.Key_Down);
            tryCompare(selector, "currentIndex", index);
        }
        function storeDummy() {
            edit("credentialSecret", "test-only");
            const button = item("storeSecret");
            verify(button.enabled && button.visible);
            mouseClick(button);
            verify(Fixture.manager.dirty);
            verify(Fixture.manager.credentials.pendingSummary.length > 0);
            tryCompare(Fixture.manager.credentials, "busy", false);
            tryCompare(item("credentialSecret"), "text", "");
            verify(!Fixture.manager.draft.rawText.includes("test-only"));
        }
        function saveWithWallet() {
            mouseClick(item("saveTarget"));
            const dialog = item("confirmChanges");
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.Yes));
            tryCompare(dialog, "visible", false);
            tryCompare(Fixture.manager, "dirty", false);
        }
        function test_pastedBearerAndRequestEdits() {
            const m = Fixture.manager;
            const doc = JSON.parse(m.draft.rawText);
            const path = ["request", "headers", "Authorization"];
            doc.request.headers = { Authorization: "Bearer ${WALLET:racebin.api}" };
            tab(5);
            edit("targetJson", JSON.stringify(doc));
            tab(2);
            compare(item("credentialMode").currentIndex, 1);
            compare(item("credentialKey").text, "racebin.api");
            edit("credentialKey", "racebin-file.api");
            storeDummy();
            compare(m.draft.stringValue(path), "Bearer ${WALLET:racebin-file.api}");
            saveWithWallet();
            compare(JSON.parse(Fixture.saved("a-valid.json")).request.headers.Authorization,
                    "Bearer ${WALLET:racebin-file.api}");
            tab(1);
            edit("request.headers.value.0", "${WALLET:racebin-file.api}");
            tab(2);
            compare(item("credentialMode").currentIndex, 0);
            edit("credentialSecret", "unsubmitted");
            tab(1);
            edit("request.headers.value.0", "Bearer ${WALLET:racebin.api}");
            tab(2);
            compare(item("credentialMode").currentIndex, 1);
            compare(item("credentialKey").text, "racebin.api");
            compare(item("credentialSecret").text, "");
        }
        function test_credentialRotation() {
            const m = Fixture.manager;
            m.draft.setValue(["request", "headers"], { "X-API-Key": "${WALLET:service}" });
            verify(m.save());
            tab(2);
            const original = m.draft.rawText;
            compare(item("credentialKey").text, "service");
            verify(item("credentialBinding").currentText.includes("X-API-Key"));
            storeDummy();
            compare(m.draft.rawText, original);
            verify(m.dirty);
            saveWithWallet();
            edit("credentialKey", "other");
            storeDummy();
            compare(m.draft.document.request.headers["X-API-Key"], "${WALLET:other}");
            verify(!m.draft.document.request.headers.Authorization);
            saveWithWallet();
            edit("credentialKey", "service");
            verify(item("saveTarget").enabled);
            mouseClick(item("saveTarget"));
            tryCompare(m, "dirty", false);
            compare(m.draft.document.request.headers["X-API-Key"], "${WALLET:service}");
            compare(JSON.parse(Fixture.saved("a-valid.json")).request.headers["X-API-Key"], "${WALLET:service}");
        }
        function test_bindingSelectionAndLayout() {
            const m = Fixture.manager;
            win.width = 960;
            win.height = 720;
            item("targetSidebar").SplitView.preferredWidth = 280;
            m.draft.setValue(["request", "headers"], {
                "Authorization": "Bearer ${WALLET:racebin.api}",
                "X-Client": "${WALLET:client.api}"
            });
            tab(2);
            verify(Fixture.screenshot(win, "credentials-multiple"));
            chooseBinding(0);
            compare(item("credentialKey").text, "racebin.api");
            compare(item("credentialMode").currentIndex, 1);
            verify(Fixture.screenshot(win, "credentials-bearer"));
            edit("credentialSecret", "dont-carry-me");
            verify(!item("credentialBinding").enabled);
            verify(!item("uploadTestFile").enabled);
            item("clearCredentialInput").click();
            verify(item("credentialBinding").enabled);
            item("credentialBinding").forceActiveFocus();
            keyClick(Qt.Key_Down);
            compare(item("credentialSecret").text, "");
            compare(item("credentialKey").text, "client.api");
            compare(item("credentialMode").currentIndex, 0);
            edit("credentialKey", "newclient");
            storeDummy();
            compare(m.draft.document.request.headers.Authorization, "Bearer ${WALLET:racebin.api}");
            compare(m.draft.document.request.headers["X-Client"], "${WALLET:newclient}");
        }
        function test_importedBearerKeepsScheme() {
            const m = Fixture.manager;
            const path = ["request", "headers", "authorization"];
            m.draft.setValue(path, "Bearer ${WALLET:racebin.api}");
            verify(m.save());
            m.request("select", Fixture.path("b-fields.json"));
            m.importFile("file://" + Fixture.path("a-valid.json"));
            tab(2);
            compare(item("credentialMode").currentIndex, 1);
            compare(item("credentialKey").text, "racebin.api");
            const original = m.draft.rawText;
            storeDummy();
            compare(m.draft.rawText, original);
            edit("credentialKey", "laptop");
            storeDummy();
            compare(m.draft.stringValue(path), "Bearer ${WALLET:laptop}");
            saveWithWallet();
            compare(m.draft.stringValue(path), "Bearer ${WALLET:laptop}");
        }
        function test_createAnotherBinding() {
            const m = Fixture.manager;
            m.draft.setValue(["request", "headers", "Authorization"], "Bearer ${WALLET:raw.api}");
            tab(2);
            const selector = item("credentialBinding");
            selector.forceActiveFocus();
            keyClick(Qt.Key_Down);
            const field = item("credentialField");
            verify(field.visible);
            compare(item("credentialMode").currentIndex, 0);
            verify(item("credentialKey").text !== "raw.api");
            edit("credentialField", "X-Client");
            edit("credentialKey", "client");
            storeDummy();
            compare(m.draft.document.request.headers["X-Client"], "${WALLET:client}");
            compare(m.draft.document.request.headers.Authorization, "Bearer ${WALLET:raw.api}");
            chooseBinding(1);
            mouseClick(item("unlinkCredential"));
            compare(item("credentialMode").currentIndex, 1);
            compare(item("credentialKey").text, "raw.api");
            verify(!m.draft.document.request.headers["X-Client"]);
        }
        function test_enableUnsavedImport() {
            const m = Fixture.manager;
            m.importFile("file://" + Fixture.path("a-valid.json"));
            const name = m.selectedPath.split("/").pop();
            verify(m.selectedPath.includes("/disabled/"));
            verify(item("toggleTarget").enabled);
            m.request("toggle");
            compare(Fixture.saved(name), "");
            m.request("save");
            tryCompare(m, "dirty", false);
            compare(m.selectedPath, Fixture.path(name));
            verify(Fixture.saved(name).length > 0);
        }
        function test_saveAndDiscard() {
            const m = Fixture.manager;
            win.width = 960;
            win.height = 720;
            item("targetSidebar").SplitView.preferredWidth = 280;
            const original = Fixture.saved("a-valid.json");
            mouseClick(item("toggleTarget"));
            verify(m.dirty && item("saveTarget").enabled);
            compare(Fixture.saved("a-valid.json"), original);
            mouseClick(item("toggleTarget"));
            verify(!m.dirty);
            tab(2);
            edit("credentialSecret", "dummy-only");
            verify(item("saveTarget").enabled);
            mouseClick(item("saveTarget"));
            const dialog = item("confirmChanges");
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.No));
            tryCompare(dialog, "visible", false);
            verify(m.dirty);
            compare(Fixture.saved("a-valid.json"), original);
            verify(Fixture.screenshot(win, "credentials-pending"));
            const discard = item("discardTarget");
            verify(discard.mapToItem(item("saveTarget"), discard.width, 0).x <= 0);
            mouseClick(discard);
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.Yes));
            tryCompare(m, "dirty", false);
            compare(m.credentials.pendingSummary, "");
            compare(Fixture.saved("a-valid.json"), original);
        }
        function test_customCredentialLayout() {
            const m = Fixture.manager;
            win.width = 960;
            win.height = 720;
            item("targetSidebar").SplitView.preferredWidth = 280;
            tab(2);
            const frame = item("editorFrame");
            for (const type of ["new", "basic", "custom", "long"]) {
                if (type !== "new") {
                    const prefix = type === "basic" ? "Basic " : "Token ";
                    const field = type === "long" ? "X-" + "long-name-".repeat(18) : "Authorization";
                    m.draft.setValue(["request", "headers"], { [field]: prefix + "${WALLET:service}" });
                }
                waitForRendering(win.contentItem);
                for (const name of ["credentialMode", "credentialBinding", "credentialKey", "credentialSecret", "storeSecret", "linkCredential", "unlinkCredential"]) {
                    const control = item(name);
                    if (control.visible)
                        verify(control.mapToItem(frame, control.width, 0).x <= frame.width, type + " " + name);
                }
                verify(Fixture.screenshot(win, "credentials-" + type));
            }
        }
        function test_credentialModeEditsExistingAuthorization() {
            const manager = Fixture.manager;
            const path = ["request", "headers", "authorization"];
            const reference = "${WALLET:demo.api}";
            const otherPath = ["request", "headers", "A-Client"];
            const other = "${WALLET:client.api}";
            manager.draft.setValue(otherPath, other);
            manager.draft.setValue(path, reference);
            mouseClick(item("saveTarget"));
            tryCompare(manager, "dirty", false);
            tab(2);
            chooseBinding(1);
            const mode = item("credentialMode");
            compare(mode.currentIndex, 0);
            compare(item("credentialKey").text, "demo.api");
            mode.forceActiveFocus();
            keyClick(Qt.Key_Down);
            compare(manager.draft.stringValue(path), "Bearer " + reference);
            verify(item("saveTarget").enabled);
            mouseClick(item("saveTarget"));
            tryCompare(manager, "dirty", false);
            compare(JSON.parse(Fixture.saved("a-valid.json")).request.headers.authorization, "Bearer " + reference);
            manager.request("select", Fixture.path("b-fields.json"));
            manager.request("select", Fixture.path("a-valid.json"));
            chooseBinding(1);
            compare(mode.currentIndex, 1);
            mode.forceActiveFocus();
            keyClick(Qt.Key_Up);
            compare(manager.draft.stringValue(path), reference);
            compare(manager.draft.stringValue(otherPath), other);

            manager.draft.setValue(path, "Basic " + reference);
            mouseClick(item("saveTarget"));
            tryCompare(manager, "dirty", false);
            chooseBinding(1);
            compare(mode.currentIndex, 2);
            verify(!mode.enabled);
            compare(manager.draft.stringValue(path), "Basic " + reference);
            verify(!manager.dirty);
        }
        function test_credentialConfirmation() {
            const manager = Fixture.manager;
            manager.request("new");
            edit("id", "my_service");
            tab(2);
            compare(item("credentialKey").text, "my_service.api");
            edit("credentialKey", "separate.api");
            manager.draft.setValue(["id"], "renamed");
            compare(item("credentialKey").text, "separate.api");
            edit("credentialSecret", "temporary");
            keyClick(Qt.Key_S, Qt.ControlModifier);
            const dialog = item("confirmChanges");
            tryCompare(dialog, "opened", true);
            const content = dialog.contentItem;
            verify(content.height > 0);
            verify(content.mapToItem(dialog.footer, 0, content.height).y <= 1, "Confirmation text overlaps buttons");
            verify(Fixture.screenshot(win, "credentials-confirm"));
            mouseClick(dialog.standardButton(Dialog.No));
            tryCompare(dialog, "visible", false);
            verify(!manager.credentials.busy);
            verify(manager.dirty);
            verify(!manager.draft.rawText.includes("temporary"));
            verify(manager.credentials.pendingSummary.includes("separate.api"));
            saveWithWallet();
            verify(!manager.credentials.pendingSummary.length);
        }
        function test_exportManyFields() {
            win.width = 960;
            win.height = 720;
            const headers = {};
            for (let i = 0; i < 48; ++i)
                headers["X-Token-" + i] = "example";
            Fixture.manager.draft.setValue(["request", "headers"], headers);
            mouseClick(item("exportTarget"));
            const review = item("exportReview");
            tryCompare(review, "opened", true);
            compare(review.replacements.length, 48);
            mouseClick(item("showReplacements"));
            const editor = item("exportEditor");
            tryVerify(() => editor.height >= 160);
            verify(editor.mapToItem(review.contentItem, 0, editor.height).y <= review.contentItem.height + 1);
            mouseClick(review.standardButton(Dialog.Cancel));
        }
        function test_diagnosticLayout() {
            win.width = 960;
            win.height = 720;
            const draft = Fixture.manager.draft;
            draft.setValue(["request", "url"], "bad");
            draft.setValue(["request", "method"], "GET");
            draft.setValue(["response", "url"], { type: "regex", pattern: "(" });
            draft.setValue(["accept", "extensions"], Array(16).fill("a/b"));
            tryCompare(win, "width", 960);
            tryCompare(win, "height", 720);
            waitForRendering(win.contentItem, 250);
            mouseClick(item("targetDiagnostics"));
            const dialog = item("diagnosticsDialog");
            tryCompare(dialog, "opened", true);
            waitForRendering(win.contentItem);
            const list = item("diagnosticList");
            tryCompare(list, "count", 19);
            const row = list.itemAtIndex(0);
            verify(row.width < list.width && row.width >= list.width - 40);
            verify(row.contentItem.implicitHeight + row.topPadding + row.bottomPadding <= row.height + 1);
            verify(row.y + row.height <= list.itemAtIndex(1).y + 1);
            verify(Fixture.screenshot(win, "diagnostics-many"));
            list.positionViewAtEnd();
            tryVerify(() => !!list.itemAtIndex(18));
            verify(Fixture.screenshot(win, "diagnostics-bottom"));
            dialog.close();
        }
        function test_diagnosticSpecialKey() {
            Fixture.manager.draft.setValue(["request", "query"], { "a": "ok", "z/~1: x": false });
            const issue = Fixture.manager.issues[0];
            compare(issue.pointer, "/request/query/z~1~01: x");
            compare(issue.path[2], "z/~1: x");
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue.0"));
            tryCompare(item("request.query.value.1"), "activeFocus", true);
        }
        function test_diagnosticHiddenMap() {
            const draft = Fixture.manager.draft;
            const original = draft.rawText;
            draft.setValue(["request", "body"], { type: "raw", fields: { "": "x" } });
            verify(!draft.formErrors);
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue.0"));
            tryCompare(item("targetJson"), "activeFocus", true);
            verify(!item("targetJson").readOnly);
            draft.rawText = original;
            compare(Fixture.manager.issues.length, 0);
        }
        function test_diagnosticSyntax() {
            const draft = Fixture.manager.draft;
            draft.rawText = '{\n  "é": "☀",\n  "id": }';
            const issue = Fixture.manager.issues[0];
            verify(issue.message.includes("line 3"));
            verify(issue.cursor > 0 && issue.cursor <= draft.rawText.length);
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            verify(Fixture.screenshot(win, "diagnostics-syntax"));
            item("diagnosticList").forceActiveFocus();
            keyClick(Qt.Key_Return);
            tryCompare(item("targetJson"), "activeFocus", true);
            compare(item("targetJson").cursorPosition, issue.cursor);
        }
        function test_diagnosticWrappedPath() {
            const field = "long/key~".repeat(22);
            Fixture.manager.draft.setValue(["request", "query"], { [field]: false });
            mouseClick(item("targetDiagnostics"));
            const dialog = item("diagnosticsDialog");
            tryCompare(dialog, "opened", true);
            const list = item("diagnosticList");
            tryVerify(() => !!list.itemAtIndex(0));
            const row = list.itemAtIndex(0);
            verify(row.contentItem.implicitHeight > row.font.pointSize * 4);
            verify(row.contentItem.implicitHeight + row.topPadding + row.bottomPadding <= row.height + 1);
            verify(Fixture.screenshot(win, "diagnostics-wrapped"));
            dialog.close();
        }
        function test_diagnosticPreUpload() {
            const rule = {fileHandling: "inplace_copy", mime: ["image/jpeg"], commands: [{argv: ["test", "${FILE}"]}]};
            Fixture.manager.draft.setValue(["preUpload"], [rule, Object.assign({}, rule, {timeoutMs: 0})]);
            compare(Fixture.manager.issues[0].pointer, "/preUpload/1/timeoutMs");
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue.0"));
            tryCompare(item("editorTabs"), "currentIndex", 4);
            tryCompare(item("preRules"), "currentIndex", 1);
            tryCompare(item("preUpload.1.timeoutMs"), "activeFocus", true);
        }
        function test_diagnosticGroup() {
            Fixture.manager.draft.setValue(["response", "url"], { type: "regex", pattern: "(abc)", group: 2 });
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue.0"));
            tryCompare(item("editorTabs"), "currentIndex", 3);
            tryCompare(item("response.url.group"), "activeFocus", true);
        }
        function test_diagnosticOpensField() {
            Fixture.manager.draft.setValue(["request", "url"], "");
            const issues = Fixture.manager.issues;
            const index = issues.findIndex(issue => issue.path.join("/") === "request/url");
            verify(index >= 0);
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue." + index));
            tryCompare(item("editorTabs"), "currentIndex", 1);
            tryCompare(item("request.url"), "activeFocus", true);
        }
        function test_diagnosticOpensTableRow() {
            Fixture.manager.draft.setBodyType("multipart");
            tab(1);
            item("request.body.fields").rows.append("value");
            const index = Fixture.manager.issues.findIndex(issue => issue.path.join("/") === "request/body/fields");
            verify(index >= 0);
            tab(0);
            mouseClick(item("targetDiagnostics"));
            tryCompare(item("diagnosticsDialog"), "opened", true);
            mouseClick(item("diagnosticIssue." + index));
            tryCompare(item("editorTabs"), "currentIndex", 1);
            tryCompare(item("request.body.fields.name.0"), "activeFocus", true);
        }
        function test_addPreprocessingRule() {
            tab(4);
            mouseClick(item("preRules.add"));
            tryVerify(function () {
                return Fixture.manager.draft.document.preUpload.length === 1;
            });
            compare(Fixture.manager.draft.document.preUpload[0].commands[0].argv[0], "exiv2");
        }
        function test_closeWindowCleanAndDirty() {
            win.close();
            tryCompare(win, "visible", false);
            win.destroy();
            win = comp.createObject(null, {
                controller: Fixture.manager
            });
            verify(win !== null);
            waitForRendering(win.contentItem);
            edit("displayName", "Save before closing");
            win.close();
            const discard = item("discardDialog");
            tryCompare(discard, "opened", true);
            mouseClick(discard.standardButton(Dialog.Cancel));
            tryCompare(discard, "visible", false);
            verify(win.visible);
            verify(Fixture.manager.dirty);
            win.close();
            tryCompare(discard, "opened", true);
            mouseClick(discard.standardButton(Dialog.Save));
            tryCompare(win, "visible", false);
            compare(JSON.parse(Fixture.saved("a-valid.json")).displayName, "Save before closing");
        }
        function test_credentialInputClearsOnSelection() {
            tab(2);
            edit("credentialSecret", "transient-test-secret");
            verify(Fixture.manager.dirty);
            verify(item("saveTarget").enabled);
            verify(!Fixture.manager.draft.rawText.includes("transient-test-secret"));
            Fixture.manager.request("select", Fixture.path("b-fields.json"));
            const discard = item("discardDialog");
            tryCompare(discard, "opened", true);
            mouseClick(discard.standardButton(Dialog.Discard));
            tryCompare(item("credentialSecret"), "text", "");
            verify(!Fixture.manager.dirty);
        }
        function test_editAcceptedTypesAndExtensions() {
            mouseClick(item("accept.mimeTypes.add"));
            edit("accept.mimeTypes.value.0", "image/png");
            mouseClick(item("accept.mimeTypes.add"));
            edit("accept.mimeTypes.value.1", "image/jpeg");
            mouseClick(item("accept.extensions.add"));
            edit("accept.extensions.value.0", ".PNG");
            mouseClick(item("saveTarget"));
            tryCompare(Fixture.manager, "dirty", false);
            const json = JSON.parse(Fixture.saved("a-valid.json"));
            compare(json.schemaVersion, 1);
            compare(json.accept.mimeTypes, ["image/png", "image/jpeg"]);
            compare(json.accept.extensions, [".PNG"]);
            verify(json.constraints === undefined);
            verify(json.pluginTypes === undefined);
        }
        function test_editAndSave() {
            edit("displayName", "Edited name 123 + !");
            tryCompare(Fixture.manager, "dirty", true);
            mouseClick(item("saveTarget"));
            tryCompare(Fixture.manager, "dirty", false);
            const json = JSON.parse(Fixture.saved("a-valid.json"));
            compare(json.displayName, "Edited name 123 + !");
            compare(json.future, [true, 42]);
        }
        function test_errorIconColor() {
            verify(Fixture.redIcon(win));
            verify(Fixture.screenshot(win, "error-normal"));
            Fixture.manager.request("select", Fixture.path("b-fields.json"));
            waitForRendering(win.contentItem);
            verify(Fixture.redIcon(win));
            verify(Fixture.screenshot(win, "error-selected"));
        }
        function test_exportReviewAndFileDialog() {
            const file = item("exportFileDialog");
            file.options = SystemDialogs.FileDialog.DontUseNativeDialog;
            mouseClick(item("exportTarget"));
            const review = item("exportReview");
            tryCompare(review, "opened", true);
            mouseClick(review.standardButton(Dialog.Cancel));
            tryCompare(review, "visible", false);
            mouseClick(item("exportTarget"));
            tryCompare(review, "opened", true);
            mouseClick(review.standardButton(Dialog.Save));
            tryCompare(review, "visible", false);
            tryCompare(file, "visible", true);
            file.reject();
            tryCompare(file, "visible", false);
            win.requestActivate();
            waitForRendering(win.contentItem);
            Fixture.manager.request("export");
            tryCompare(review, "opened", true);
            mouseClick(review.standardButton(Dialog.Save));
            tryCompare(review, "visible", false);
            tryCompare(file, "visible", true);
            verify(file.selectedFile.toString().startsWith("file:"));
            verify(!file.selectedFile.toString().match(/^file:\/\/\/[^/]+$/));
            // Drive the dialog's filename control: selectedFile is only the
            // initial selection once the native/fallback dialog has opened.
            file.currentFolder = Fixture.transferFile().toString().replace(/[^/]+$/, "");
            edit("fileNameTextField", "export.json");
            const buttonBox = item("fileNameTextField").parent.children.find(child => child.standardButtons !== undefined);
            verify(!!buttonBox);
            mouseClick(buttonBox.standardButton(Dialog.Open));
            tryVerify(function () {
                return Fixture.exported().length > 0;
            }, 5000, "Export selection: " + file.selectedFile + ", message: " + Fixture.manager.message);
            compare(JSON.parse(Fixture.exported()).future, [true, 42]);
        }
        function test_initialMalformedDraftShowsJson() {
            win.destroy();
            wait(0);
            Fixture.manager.request("select", Fixture.path("d-json.json"));
            win = comp.createObject(null, {
                controller: Fixture.manager
            });
            verify(win !== null);
            waitForRendering(win.contentItem);
            verify(item("targetJson").visible);
            edit("targetJson", Fixture.saved("a-valid.json"));
            tryCompare(Fixture.manager.draft, "hasObject", true);
        }
        function test_invalidMapSurvivesTabs() {
            tab(1);
            mouseClick(item("request.headers.add"));
            edit("request.headers.name.0", "X-Test");
            edit("request.headers.value.0", "first");
            mouseClick(item("request.headers.add"));
            edit("request.headers.name.1", "X-Test");
            edit("request.headers.value.1", "second");
            tryVerify(function () {
                return Fixture.manager.status.startsWith("Needs attention");
            });
            tab(5);
            verify(item("targetJson").readOnly);
            tab(1);
            compare(item("request.headers.value.1").text, "second");
            edit("request.headers.name.1", "X-Other");
            mouseClick(item("saveTarget"));
            tryCompare(Fixture.manager, "dirty", false);
            compare(JSON.parse(Fixture.saved("a-valid.json")).request.headers["X-Other"], "second");
        }
        function test_jsonEditors() {
            const m = Fixture.manager;
            win.width = 960;
            win.height = 720;
            tryCompare(win, "width", 960);
            tryCompare(win, "height", 720);
            waitForRendering(win.contentItem, 250);
            tab(5);
            tryCompare(item("editorTabs"), "currentIndex", 5);
            const editor = item("targetJson");
            const original = editor.text;
            editor.forceActiveFocus();
            editor.cursorPosition = original.indexOf("displayName");
            tryCompare(editor, "activeFocus", true);
            tryVerify(() => !!Fixture.findItem(win, "targetJson.line.2"));
            tryVerify(() => Fixture.syntaxColors(editor).length >= 2);
            const marker = item("targetJson.currentLine");
            tryCompare(marker, "visible", true);
            compare(marker.y, editor.cursorRectangle.y);
            verify(!m.dirty);
            waitForRendering(win.contentItem);
            verify(Fixture.screenshot(win, "json-target"));
            editor.cursorPosition = 0;
            keyClick(Qt.Key_X);
            tryCompare(m.draft, "rawText", "x" + original);
            verify(m.issues.length > 0);
            keyClick(Qt.Key_Z, Qt.ControlModifier);
            tryCompare(editor, "text", original);
            compare(m.draft.rawText, original);
            verify(editor.canRedo);
            const colors = Fixture.syntaxColors(editor).join();
            editor.palette.base = editor.palette.base.hslLightness < 0.5 ? "white" : "black";
            tryVerify(() => Fixture.syntaxColors(editor).length >= 2 && Fixture.syntaxColors(editor).join() !== colors);
            compare(editor.text, original);
            verify(editor.canRedo);
            tab(1);
            m.draft.setBodyType("json");
            m.draft.jsonBody = JSON.stringify({image: "<b>café</b>", count: 42, public: false, notes: null}, null, 2);
            const body = item("jsonBody");
            body.forceActiveFocus();
            body.cursorPosition = body.text.indexOf("count");
            tryVerify(() => !!Fixture.findItem(win, "jsonBody.line.3"));
            waitForRendering(win.contentItem);
            verify(Fixture.syntaxColors(body).length >= 3);
            compare(body.text, m.draft.jsonBody);
            verify(Fixture.screenshot(win, "json-body"));
            mouseClick(item("exportTarget"));
            const review = item("exportReview");
            tryCompare(review, "opened", true);
            const exported = item("exportText");
            exported.forceActiveFocus();
            exported.cursorPosition = exported.text.indexOf("request");
            tryVerify(() => !!Fixture.findItem(win, "exportText.line.2"));
            tryVerify(() => Fixture.syntaxColors(exported).length >= 2);
            waitForRendering(win.contentItem);
            verify(Fixture.screenshot(win, "json-export"));
            mouseClick(review.standardButton(Dialog.Cancel));
        }
        function test_jsonGutterScroll() {
            const draft = Fixture.manager.draft;
            draft.setValue(["examples"], Array(1100).fill("☀ café"));
            draft.setValue(["description"], "long line ".repeat(100));
            tab(5);
            const editor = item("targetJson");
            editor.forceActiveFocus();
            editor.cursorPosition = editor.length;
            const last = "targetJson.line." + editor.lineCount;
            tryVerify(() => !!Fixture.findItem(win, last));
            const number = item(last);
            tryVerify(() => Math.abs(number.mapToItem(editor, 0, 0).y - editor.cursorRectangle.y) < 1.1);
            verify(number.current);
            verify(Fixture.screenshot(win, "json-scrolled"));
            editor.cursorPosition = 0;
            tryVerify(() => !!Fixture.findItem(win, "targetJson.line.1"));
            const gutterX = bounds(item("targetJson.line.2"))[0];
            const originalX = bounds(editor)[0];
            editor.cursorPosition = editor.text.lastIndexOf("long line");
            tryVerify(() => bounds(editor)[0] < originalX);
            compare(bounds(item("targetJson.line.2"))[0], gutterX);
            verify(item("targetJson.line.2").current);
        }
        function test_jsonBodyKeepsIncompleteText() {
            Fixture.manager.draft.setBodyType("json");
            Fixture.manager.draft.jsonBody = "{\"value\":42}";
            tab(1);
            const body = item("jsonBody");
            mouseClick(body);
            tryCompare(body, "text", "{\"value\":42}");
            edit("jsonBody", "[false,");
            tab(0);
            tab(1);
            compare(body.text, "[false,");
            verify(!item("request.body.type").enabled);
            verify(Fixture.manager.status.startsWith("Needs attention"));
            edit("jsonBody", "[false, 1, null]");
            mouseClick(item("saveTarget"));
            tryCompare(Fixture.manager, "dirty", false);
            compare(JSON.parse(Fixture.saved("a-valid.json")).request.body.value, [false, 1, null]);
        }
        function test_offlineParsing() {
            tab(6);
            edit("testResponse", "https://files.example/offline");
            mouseClick(item("testResponseParsing"));
            tryVerify(function () {
                return Fixture.manager.test.diagnostics.includes("https://files.example/offline");
            });
            compare(Fixture.requestCount(), 0);
        }
        function test_pagesRender() {
            for (const size of [
                {
                    "tag": "normal",
                    "w": 1180,
                    "h": 860
                },
                {
                    "tag": "compact",
                    "w": 960,
                    "h": 720
                }
            ]) {
                win.width = size.w;
                win.height = size.h;
                for (let i = 0; i < 7; ++i) {
                    tab(i);
                    verify(Fixture.screenshot(win, "manager-" + size.tag + "-" + i));
                }
            }
            const frame = item("editorFrame");
            const before = Fixture.footerDigest(win, frame);
            verify(before.length > 0);
            Fixture.manager.test.responseBody = "This text must stay inside the response editor.";
            waitForRendering(win.contentItem);
            compare(Fixture.footerDigest(win, frame), before);
            compare(Fixture.manager.draft.rawText, Fixture.saved("a-valid.json"));
        }
        function test_rawJsonRepair() {
            tab(5);
            edit("targetJson", "{broken");
            tryCompare(Fixture.manager.draft, "hasObject", false);
            edit("targetJson", Fixture.saved("a-valid.json"));
            tryCompare(Fixture.manager.draft, "hasObject", true);
            tab(0);
            edit("displayName", "Repaired");
            mouseClick(item("saveTarget"));
            tryCompare(Fixture.manager, "dirty", false);
        }
        function test_secondRuleAndCommandKeepSelection() {
            Fixture.manager.draft.setValue(["preUpload"], [
                {
                    "mime": ["image/png"],
                    "fileHandling": "inplace_copy",
                    "commands": [
                        {
                            "argv": ["first", "${FILE}"]
                        }
                    ]
                },
                {
                    "mime": ["image/jpeg"],
                    "fileHandling": "inplace_copy",
                    "commands": [
                        {
                            "argv": ["second", "${FILE}"]
                        },
                        {
                            "argv": ["third", "${FILE}"]
                        }
                    ]
                }
            ]);
            compare(Fixture.manager.draft.document.preUpload.length, 2);
            tab(4);
            mouseClick(item("preRules.row.1"));
            edit("preUpload.1.mime.value.0", "image/webp");
            tryCompare(item("preUpload.1.mime.value.0"), "text", "image/webp");
            mouseClick(item("preCommands.row.1"));
            const args = item("preUpload.1.commands.1.argv");
            // Bring the argument table into view in the scrolling form.
            args.forceActiveFocus();
            edit("preUpload.1.commands.1.argv.value.0", "edited-third");
            compare(Fixture.manager.draft.document.preUpload[1].commands[1].argv[0], "edited-third");
            compare(Fixture.manager.draft.document.preUpload[0].commands[0].argv[0], "first");
        }
        function test_sidebarKeyboardUsesDraftGuard() {
            const list = item("targetList");
            Fixture.pressKey(list, Qt.Key_Down);
            tryCompare(Fixture.manager, "selectedPath", Fixture.path("b-fields.json"));
            Fixture.pressKey(list, Qt.Key_Up);
            tryCompare(Fixture.manager, "selectedPath", Fixture.path("a-valid.json"));
            edit("displayName", "Unsaved keyboard edit");
            Fixture.pressKey(list, Qt.Key_Down);
            const dialog = item("discardDialog");
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.Cancel));
            tryCompare(Fixture.manager, "selectedPath", Fixture.path("a-valid.json"));
        }
        function test_stableLayout(data) {
            win.width = data.width;
            win.height = data.height;
            waitForRendering(win.contentItem);
            const frame = bounds(item("editorFrame"));
            const status = bounds(item("targetStatus"));
            for (const name of ["b-fields.json", "c-long.json", "d-json.json", "a-valid.json"]) {
                Fixture.manager.request("select", Fixture.path(name));
                waitForRendering(win.contentItem);
                compare(bounds(item("editorFrame")), frame);
                compare(bounds(item("targetStatus")), status);
            }
            Fixture.externalChange();
            tryVerify(function () {
                return Fixture.manager.diagnosticText.includes("changed on disk");
            });
            compare(bounds(item("editorFrame")), frame);
            compare(bounds(item("targetStatus")), status);
            verify(Fixture.screenshot(win, "layout-" + data.tag));
        }
        function test_stableLayout_data() {
            return [
                {
                    "tag": "normal",
                    "width": 1180,
                    "height": 860
                },
                {
                    "tag": "compact",
                    "width": 960,
                    "height": 720
                }
            ];
        }
        function test_unsavedDialog() {
            edit("displayName", "Discard me");
            mouseClick(item("duplicateTarget"));
            const dialog = item("discardDialog");
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.Cancel));
            tryCompare(Fixture.manager, "title", "Discard me *");
            tryCompare(dialog, "visible", false);
            mouseClick(item("duplicateTarget"));
            tryCompare(dialog, "opened", true);
            mouseClick(dialog.standardButton(Dialog.Discard));
            tryCompare(Fixture.manager, "title", "Catbox (copy) *");
            tryCompare(dialog, "visible", false);
            mouseClick(item("saveTarget"));
            tryCompare(Fixture.manager, "dirty", false);
        }
        function test_failedExtractionShowsDiagnostics() {
            Fixture.startServer();
            Fixture.manager.draft.setValue(["response", "url", "pointer"], "/missing");
            tab(6);
            mouseClick(item("uploadTestFile"));
            tryVerify(() => Fixture.requestCount() === 1 && !Fixture.manager.test.busy);
            compare(Fixture.manager.test.status, 200);
            compare(item("testResults").currentIndex, 1);
            verify(item("testSummary").text.includes("failed"));
            const selection = item("responseTree").selectionModel;
            const tree = Fixture.manager.test.tree;
            const rootIndex = tree.index(0, 0);
            selection.setCurrentIndex(rootIndex, ItemSelectionModel.ClearAndSelect);
            verify(!item("assignPointer").enabled);
            selection.setCurrentIndex(tree.index(0, 0, rootIndex), ItemSelectionModel.ClearAndSelect);
            tryCompare(item("assignPointer"), "enabled", true);
        }
        function test_failedConnectionShowsDiagnostics() {
            Fixture.startServer();
            Fixture.stopServer();
            tab(6);
            mouseClick(item("uploadTestFile"));
            tryCompare(Fixture.manager.test, "status", 0);
            tryCompare(Fixture.manager.test, "busy", false);
            const results = item("testResults");
            compare(results.currentIndex, 1);
            mouseClick(results.itemAt(0));
            const manual = item("manualFixture");
            tryCompare(manual, "visible", true);
            mouseClick(manual);
            compare(Fixture.manager.test.status, 200);
            tryCompare(manual, "visible", false);
        }
        function test_uploadThroughButton() {
            mouseClick(item("openPreferences"));
            const dialog = item("preferencesDialog");
            tryCompare(dialog, "opened", true);
            mouseClick(item("preferenceTabs").itemAt(4));
            item("historyEnabled").click();
            item("preferencesSave").click();
            tryCompare(dialog, "visible", false);
            Fixture.startServer();
            tab(6);
            mouseClick(item("uploadTestFile"));
            tryVerify(function () {
                return Fixture.requestCount() === 1 && !Fixture.manager.test.busy;
            });
            verify(Fixture.manager.test.responseBody.includes("https://files.example/qml-test"));
            verify(Fixture.manager.test.diagnostics.includes("https://files.example/qml-test"));
            compare(Fixture.historySize(), 0);
        }

        name: "ManagerWindow"
        when: windowShown
    }
}
