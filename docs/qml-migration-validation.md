# QML migration validation

Implementation of [the migration plan](qml-migration-plan.md), starting from
`48f59dd` (`Document QML migration plan`). Verified on Arch Linux with Qt 6.11.2
and Plasma 6.7.4 on 2026-09-10.

## Implementation

Both application-owned interfaces now use the embedded `ShareUploader` QML module:
the configuration manager and the in-process Purpose upload picker. The manager
keeps its searchable sidebar, target actions, seven tabs, bottom actions, and
permanent diagnostic strip. Forms scroll inside the available space. Long names
and paths are elided, with tooltips; error icons keep their color when selected.

C++ controllers own the draft, target operations, credentials, test results, and
picker lifecycle. Qt item models back editable collections. Raw JSON remains
authoritative, including unknown fields and JSON types; incomplete structured
edits remain available for repair and block operations that would lose them.
Save/Discard/Cancel uses asynchronous transitions, including closing the manager.

The existing parser, validator, filesystem store, credential store, preprocessing,
and upload code remain the backend. Superseded Widgets views were removed.
`QApplication` and Qt Widgets remain for native KDE integration. The standalone
manager's desktop-style default is an executable-only resource, so loading the
picker does not change its host's style, graphics backend, or application identity.

Each picker owns its engine and window through its Purpose job. It is a modal
dialog with a transient parent, including the temporary focus gap after a Share
menu closes. Reload retains that parent. Cancellation completes once; destroying
the job cleans up the picker. QML and picker scene-graph failures become job errors.

No target format, storage layout, wallet-key, configuration migration, executable
name, plugin identity, version, tag, or release change is included. Existing
packaging version edits and generated package artifacts were preserved.

## Automated checks

Debug and Release builds and all ten CTest suites pass. The module's generated
`imshare_ui_qmllint` target passes without warnings.
The final Qt Quick run reports 20 passed, zero failed/skipped (including setup and
cleanup), in 8.786 seconds.

| Area | Coverage |
| --- | --- |
| Existing backend | Parsing, validation, registry, input staging, preprocessing, credential resolution/redaction, loopback uploads, limits, cancellation, original-file preservation |
| Target lifecycle | Creation, presets, customization, duplication, enable/disable, restore, deletion, reload, guarded transitions, import/export, external changes, revision conflicts, linked-preset protection |
| Editing | Every tab renders; unknown fields/types survive; malformed JSON repair; duplicate/incomplete map rows; incomplete JSON bodies; editing the second rule and command without losing selection |
| Credentials | Binding placements, validation, delayed callbacks, revision guards, transient-input clearing, incomplete-edit protection; automated tests use a fake store |
| Qt Quick interactions | Actual editing, focus/tab changes, keyboard target selection, Save/Discard/Cancel, clean/dirty window close, export review and file-dialog acceptance, offline parsing, explicit loopback upload |
| Purpose integration | Real built plugin/controller, selection, cancellation, linked presets, empty-list reload, staged inputs, outputs and clipboard, exactly-once completion |
| Picker lifecycle | Repeated creation/destruction, QWidget and QQuickWindow hosts, Share-menu closing, reload parenting, icon caching and callback lifetime, normal QML/graphics error reporting |

The Qt C++ and QML review workflows also covered model contracts, ownership,
threading, API use, bindings, layout, delegates, loading, errors, and performance.
Functional findings were repaired and exercised. Their advisory source-pattern
linters still report formatting/preferences and intentional patterns, such as
whole-path QML lists, bounded upload-result accumulation, and Qt container use;
these are distinct from the clean Qt type/binding lint result.

To reproduce the normal checks:

```sh
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build-debug --parallel
cmake --build build-debug --target imshare_ui_qmllint
ctest --test-dir build-debug --output-on-failure

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-release --parallel
ctest --test-dir build-release --output-on-failure
```

## Visual and desktop checks

Widgets reference screenshots were captured before replacing the views. The QML
manager was compared at 1180×860 and 960×720. All seven tabs were rendered in Breeze
Light and Breeze Dark at scale factors 1 and 2. Geometry tests cover valid, invalid,
malformed, long/multiline-name, and externally changed targets. Selected error
icons remain red; the diagnostic strip does not shift the editor. The compact
Test tab scrolls without overlapping Save or the footer.

The staged Release installation was also exercised on the live Plasma desktop
through XWayland at 125% scale, using OpenGL:

- Manager startup and native KDE export file-dialog display/cancellation.
- Real KWallet write/read comparison and removal of a uniquely named temporary
  credential. No existing credential was read or changed.
- The staged picker from Dolphin and Gwenview Share menus, with native transient
  parent, modal and focused window properties inspected.
- Picker Reload, Cancel, and Configure; Configure launched the staged manager.
- Manager and host launches with the source checkout hidden in a private mount
  namespace, demonstrating that the installed QML resources are sufficient.
- A style probe using the manager's resource confirmed the desktop default and
  explicit `-style Fusion` / `QT_QUICK_CONTROLS_STYLE=Fusion` overrides.

For the isolated host check, the staged plugin was mounted over the system plugin
only inside each test process's namespace. This avoids Dolphin selecting an older
installed plugin when both copies exist. The host's installation was not modified.
The namespace must include `--dev-bind /dev /dev` for GPU access; omitting it caused
test-environment OpenGL failures. Successful runs used the normal OpenGL backend.

## Artifacts and limits

Local validation artifacts from this run:

- Debug build: `/tmp/plasma-share-qml-build`
- Release build: `/tmp/plasma-share-qml-release`
- Staged install: `/tmp/plasma-share-qml-install`
- Widgets references: `/tmp/plasma-share-qml-baseline`
- QML and desktop screenshots: `/tmp/plasma-share-qml-shots`
- CTest logs: `/tmp/plasma-share-qml-ctest-debug.txt` and
  `/tmp/plasma-share-qml-ctest-release.txt`
- Qt Quick JUnit and Markdown reports: `/tmp/plasma-share-qml-build/tests/reports/`

Temporary artifacts are not part of the source distribution. The automated suite
requires neither public upload services nor a real wallet. Public-service behavior,
other Qt versions, and interactive native-Wayland host behavior were not reverified
by this migration; the live host interaction checks used XWayland on Plasma.

## Validation issue navigation (verified 2026-12-12)

Tested with the 1.1.0 working tree, Qt 6.12.1, Plasma Wayland at desktop scale
and KDE offscreen at 125% in light, dark and 14 pt light settings. The
ManagerWindow tests use isolated targets at 1180 × 860 and 960 × 720.

- **Settings → Target diagnostics**. Start with an editable invalid target.
  After resizing, wait for the window and rendered layout to settle. Activate
  `targetDiagnostics` and wait for `diagnosticsDialog.opened`. Look up the
  issue by its path in `manager.issues`. For offscreen rows, position
  `diagnosticList` at the index and wait for `itemAtIndex(index)` before
  clicking. Only visible rows have delegates.
- **Issue → editor**. Click `diagnosticIssue.<index>` or focus the list and
  press Enter on the selected issue. Wait for the dialog to close, then
  check `editorTabs.currentIndex` and the control's active focus. A syntax
  error takes focus to `targetJson` at the reported cursor. Use Reload and
  Discard to restore the saved target in the test workspace.
- Repeat with `test_diagnosticLayout`, `test_diagnosticWrappedPath`,
  `test_diagnosticSyntax`, `test_diagnosticSpecialKey`, `test_diagnosticGroup`,
  `test_diagnosticPreUpload` and `test_diagnosticHiddenMap` in
  `tests/qml/tst_ManagerWindow.qml`. These check local repair and navigation.
  They do not send uploads.

## Settings navigation verified 2026-12-11

These routes use the **Plasma Share Uploader Settings** window
(`managerWindow`) in the Qt 6.12.1 test fixture. Wait for the window to render,
then locate controls by object name in that window. Each test starts with
disposable files. Recreate the fixture to reset the selection and files.
Do not use real targets or wallet secrets for these tests.

- **Custom target → Delete confirmation.** In the disposable fixture, select
  the saved custom Catbox and choose **Delete…** (`deleteTarget`). Wait for
  `confirmChanges` to open, choose **No** and wait for it to close. For the
  linked variant, enable the packaged Catbox and save as described below.
  Choose **Customize** and **Save** to reach the custom override. Wait for
  `restoreTarget` and `deleteTarget` to appear. Reset the fixture afterward.
  Verified 2026-12-12 on Wayland and offscreen at 125% with 14 pt text
  (`ManagerWindow::test_targetActions`).
- **Linked preset → command arguments.** Choose Add Target → Enable a preset,
  select an available preset, choose Enable and wait for the layout to render.
  Click Save and wait for the linked target to be
  selected. Open Before Upload (`editorTabs` index 4). Scroll over the form
  margin outside the nested lists until `preCommands` and the argument rows
  are visible. The fixture uses the first rule and command from Catbox.
- **Details → conflicting request header.** With duplicate header names that
  differ in case, use the Details route above. Wait for the dialog to close
  and Request to become current. The name field is
  `request.headers.name.<row>`, counting from zero.
- **Test → response inspector.** Open `editorTabs` index 6. The `testResults`
  tabs are Response inspector, Diagnostics and Headers. After a capture wait
  for the test to finish. Use the first tab to return from diagnostics and
  select a string in `responseTree` before using `assignPointer`.
- **Export → replacement list.** Select `exportTarget`, wait for
  `exportReview.opened`, then toggle `showReplacements` when the count is
  positive. Cancel returns to the same draft without opening the file chooser.

The automated cases in `tests/qml/tst_ManagerWindow.qml` check focus, selection,
scrolling and export geometry separately from navigation. The compact window
is 960 × 720 and the default is 1180 × 860 logical pixels. The resize check
compares the rendered footer before and after filling the response editor.
The full offscreen suite ran at 100% and 125% scale. The loopback capture
tests run offscreen. The linked preset, duplicate header,
export and page rendering routes were also exercised under Plasma Wayland.

## Share picker icon inspection verified 2026-12-12

With a local PNG and compatible targets, use the Purpose ShareUrl controller
route in `tests/cpp/test_runtimeplugin.cpp` with the installed module. Wait for
the visible `targetPicker` window titled **Upload To…**. Inspect each visible
`pickerTarget<index>` by its current `targetName` and `iconSource`. Allow up
to the ten-second transfer timeout for a remote icon to replace the fallback.
Check the rendered window as well as the model. Use `cancelPicker` to finish
without uploading. Selecting a target starts an upload.

The inspection used Qt 6.12.1 on Plasma Wayland at 125% with a 480 × 520
logical pixel window. To exercise a cold cache, start a separate test process
with an empty temporary `XDG_CACHE_HOME`. Keep the normal cache intact.

### Credentials after copying a target

Verified 2026-12-12 on 68d550c with the credential changes, Qt 6.12.1,
Plasma Wayland and offscreen KDE at 125% scale (including 14 pt text).
Use the ManagerWindow Quick Test fixture with temporary files and its in-memory
wallet. The compact layout checks use a 960 × 720 window and a 280 px sidebar.

- **JSON → Credentials**. Start with the editable fixture target. In JSON,
  set a header to `Bearer ${WALLET:example.api}`. Open Credentials and wait
  for `credentialKey` to show the name. Check `credentialMode` for Bearer.
  Edit the header in Request and return to Credentials to check synchronization.
- **Credentials → Save**. Enter a dummy secret and activate `saveTarget`
  or press Ctrl+S. Wait for `confirmChanges.opened`. No keeps the staged
  changes. Yes commits to the test wallet. Wait for both `saving` and `dirty`
  to clear, then check saved data separately. Use **Add to draft** to stage
  more than one secret before saving.
- **Pending changes → Discard**. Activate `discardTarget`, confirm Yes and
  wait for the pending summary and dirty flag to clear. With a pending
  Enable or Disable, the same toggle becomes Undo until Save.
- **Multiple fields → one field**. With several references, focus
  `credentialBinding` and use Down from the initial prompt to select a field.
  Check the displayed wallet name before entering anything. The final option
  opens the new binding form. Restart the fixture to restore the initial state.

See `test_importedBearerKeepsScheme`, `test_pastedBearerAndRequestEdits`,
`test_bindingSelectionAndLayout`, `test_saveAndDiscard` and `test_credentialConfirmation` in
`tests/qml/tst_ManagerWindow.qml`. Never use real secrets in screenshots.

On 2026-12-12 the Wayland fixture also verified **Import → Enable → Save**
with a temporary definition. Wait for the unsaved disabled state, choose
Enable and verify that the title still shows an asterisk. Save and wait for
the active path. See `test_enableUnsavedImport`. For a wallet name change
without a new secret, `test_credentialRotation` checks that Save becomes
available after a single input-method edit and waits for the name lookup.

### Global preferences and picker selection

Verified 2026-12-12 with the preferences changes on Qt 6.12.1. The settings
fixture uses temporary XDG config, state and cache directories. Offscreen KDE
runs used 125% scale, light and dark themes and a 14 pt light variant. Native
Plasma Wayland checks used the desktop scale. Use `test_preferences` in
`tests/qml/tst_ManagerWindow.qml` for the compact 960 × 720 route.

- **Settings → Preferences**. In `managerWindow`, activate `openPreferences`
  at the bottom of the sidebar. Wait for `preferencesDialog.opened`. Choose
  General, Clipboard, Notifications or Network in `preferenceTabs`. Confirm
  focus on `preferredTarget` before using arrow keys.
- **Preferences → Settings**. With pending changes, Escape opens
  `discardPreferences`. Cancel returns to the edited dialog. Use
  `preferencesDiscard` to leave without applying changes, or `preferencesSave`
  or Ctrl+S to save. Wait for the dialog to close. Reopen it to check saved
  values. `preferencesDefaults` restores the form for review before saving.
  Recreate the isolated test workspace to recover the starting state.
- **Share → highlighted target**. With a preferred compatible target, wait for
  the `targetPicker` window to be active and its highlighted delegate to be
  visible. Enter confirms the selection. Exercise this in
  `PickerTest::preferredTargetRequiresConfirmation`, which uses a standalone
  picker without an upload job. On a real Share job confirmation sends files.

### Upload history

Verified 2026-12-12 on the 1.1.0 working tree with Qt 6.12.1. The Quick Tests
use synthetic records and temporary XDG directories. Tested on Plasma Wayland
at desktop scale and offscreen with KDE at 125% in light, dark and 14 pt light
settings. Use `HistoryWindow::test_history` and
`ManagerWindow::test_historyPreferences` in `imshare_qml_tests` to repeat.

- **Settings → recording and retention**. From `managerWindow`, open
  `openPreferences`, wait for `preferencesDialog.opened`, then choose History
  in `preferenceTabs`. Use `manageExclusions` and wait for
  `historyExclusions.opened` before choosing a row in `exclusionList`. OK
  returns to the draft. Saving a stricter limit that would remove entries
  opens `confirmRetention`. Cancel there and use Discard to return unchanged.
- **Command line → Upload History**. Launch `plasma-share-uploader-config
  --history`. Verified the built executable under Xvfb by matching its PID
  and visible Upload History title, focusing the window and closing with
  Ctrl+W. In the Quick Test wait for `historyList.count` to match the fixture
  and for the first delegate to exist. Use Ctrl+F to focus `historySearch`.
  Select an upload to show its details. Scroll the right pane at compact
  sizes to reach `openDeletion`. Cancel `deletionWarning` to return safely.
- **History → pending removals**. With list focus, Delete stages a removal.
  Clear History opens `clearConfirmation` and includes filtered entries.
  Closing with pending changes opens `leaveHistory`. Cancel returns to the
  list. Discard exits without saving. Recreate the fixture for a clean run.
- The Settings sidebar and picker expose `openHistory` and `pickerHistory`.
  The tests check the controls and exercise the destination separately.
  They do not launch the installed configuration app from the picker.

### JSON editors verified 2026-12-12

Use the Settings fixture with an editable custom target selected. The
ManagerWindow tests cover these routes on Qt 6.12.1 and KDE Syntax Highlighting
6.32, on native Wayland and offscreen at 125% with light, dark and 14 pt light
settings. The editor test uses a 960 × 720 window.

- Choose **JSON** and focus `targetJson`. Wait for `targetJson.line.2` before
  capturing the gutter. Use Ctrl+Z to undo a test edit.
- Choose **Request**, set **Body format** to **JSON** and enter a multiline
  body in `jsonBody`. Wait for `jsonBody.line.3` for a body of three or more lines.
- Choose **Export…** and wait for **Review portable JSON** (`exportReview`)
  to open. Focus `exportText` and wait for `exportText.line.2`. Cancel to
  return without writing a file. Reset the fixture between runs.

Run `ManagerWindow::test_jsonEditors` and `ManagerWindow::test_jsonGutterScroll`
for color, undo and scroll assertions. The latter uses a long target and
checks the gutter after vertical and horizontal movement.
