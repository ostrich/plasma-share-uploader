# Plasma Share Uploader Settings

Launch **Plasma Share Uploader Settings** from the application menu, run
`plasma-share-uploader-config`, or choose **Configure...** in the Share picker.
The manager edits the same JSON definitions that the Share plugin reads.

## Add and manage targets

The left side lists configured targets. Search by name, ID, hostname, or filename,
and use the filter to browse enabled/disabled targets, packaged presets and
setup templates, or configurations needing attention.

**Add Target...** offers a blank target, packaged definitions, and native JSON
import. New targets, template copies, duplicates, and imports start as unsaved,
disabled drafts. Click **Enable** before **Save** to publish a valid target
in one step, or save it disabled and enable it later.
Enabling checks the definition and active ID/filename conflicts. It does not
check service availability or automatically upload anything.

**Save** (Ctrl+S) applies all pending edits for the selected target, including
wallet changes, enablement, deletion and preset restoration. The title shows
an asterisk while changes are pending. **Discard…** resets the draft without
changing the saved target or wallet. Switching targets, reloading and closing
offer the same Save and Discard choices. Cancel keeps the draft open.
Testing and exporting are separate actions that use the draft.

On Save, the following changes take effect.

- **Enable** on an available preset creates an active symlink. Package updates
  continue to update that definition.
- **Customize** on an enabled link unlocks the editor. **Save** atomically replaces
  the link with an independent regular file; the linked source is never modified.
- **Disable** removes an active packaged link or moves a custom target into
  `targets/disabled/`. Other linked targets are retained in that directory too.
- **Duplicate** creates a new ID and disabled copy. Credential references initially
  keep their existing names, so the duplicate shares those credentials.
- **More… → Restore preset...** replaces a custom active file with its same-filename
  packaged preset after confirmation.
- **More… → Delete...** removes the configured entry. Stored credentials are retained.

After saving an Enable or Disable change, the editor follows the target and widens the filter
if necessary. Disabling a packaged link selects its source preset. When a
search hides the current target, the editor shows **Outside current filter**.
Packaged definitions show whether the active filename is already in use.
**Set up copy** creates an independent disabled draft. You can scroll through
linked definitions and inspect rules and arguments before customizing them.

Only top-level JSON entries in the active directory are enabled. The manager
uses the plugin's existing initialization: a missing directory gets default
preset links; an existing empty directory stays empty. There is no enablement
list, inherited configuration overlay, migration process, or background daemon.

## Find and repair validation issues

Open **Details…** and select an issue to open its editor tab and focus the field.
Issues without a matching form control open the JSON editor. Finish
incomplete table rows and JSON body edits before changing the body format or editing the full JSON document. The JSON page stays read-only
until those entries can be represented in the document. To abandon the
entire draft, use **Reload** and choose **Discard**.

## Edit a definition

The editor exposes all fields in [target format version 1](target-format.md):

| Page | Contents |
| --- | --- |
| General | Name, description, icon, ID, accepted MIME types and extensions |
| Request | Endpoint, POST/PUT, multipart/raw/form URL encoded/JSON bodies, file field, content type, headers, query parameters |
| Credentials | API key, bearer, and basic-auth helpers backed by KWallet |
| Response | Shared URL and optional thumbnail, deletion, and error extractors; text, JSON pointer, regex/group, header, redirect, and XML path |
| Before Upload | First-match MIME rules, ordered commands and arguments, file handling, per-command timeout |
| JSON | Complete definition, including fields not known to the forms |
| Test | Local validation, response fixtures, preprocessing preview, and explicit uploads |

Form edits and JSON edits share one document. Unknown fields and JSON value
types are preserved. Invalid JSON remains repairable in the JSON page; validation
messages identify field paths. Duplicate table names are reported before they
can overwrite another value. Use the JSON page to repair unsupported structures.

The General page edits `accept.mimeTypes` and `accept.extensions`. Entries within
a list are alternatives; both nonempty categories must match. Request settings
use `request.body`; the primary response extractor is `response.url`. A JSON body
uses `body.value`, including scalar and null values. XML extraction uses the
limited `xml_path` syntax. Empty JSON Pointer selects the whole response; `/`
selects an empty object key. New targets include `schemaVersion: 1`.

The status row below the editor stays one line high. **Needs attention** shows
the issue count; **Details...** opens the complete, selectable diagnostics.
External-file warnings and draft notices use the same row. Long target names and
paths are shortened visually, with their full text available on hover, so changing
selection does not move the header, tabs, or action buttons.

**Save** is explicit. Navigation and closing offer Save, Discard, or Cancel for
unsaved edits. Invalid definitions can be saved as disabled drafts, but cannot
replace an active target or be enabled. Incomplete table edits that cannot be
represented in JSON must be repaired first. External file changes require a
reload before saving; an older draft cannot silently overwrite them.

**Open JSON externally** is available for saved custom regular files. Use
**Customize** and Save before opening a linked preset in an external editor.
Changes take effect on the next share. Use **Reload** in an already-open Share
picker to refresh it after configuration.

## Credentials

Managed credentials use the network wallet's `plasma-share-uploader` folder.
The target stores a reference such as:

```json
"headers": {
  "Authorization": "Bearer ${WALLET:work.api}"
}
```

**Credentials** follows the current request, including edits in **Request** or
**JSON**. It selects a single wallet reference automatically. If several fields
or names are present, choose the one you want under **Request field**.

- After copying a target to another computer, use **Check credentials** to
  check the local wallet without uploading. For `Bearer ${WALLET:racebin.api}`,
  leave the wallet name alone, enter just the token and click **Save**.
  Confirm the wallet changes. This preserves the request and updates every
  target using that name in this wallet.
- For a separate credential, change **Wallet name**, enter the new secret
  or choose **Use existing credential**, then click **Save**.
  Only the selected field changes. Custom prefixes and other placeholders stay
  intact. Names accept letters, digits, dots, dashes and underscores.
- Choose **Add a new binding…** to add another field. Clear an occupied field
  explicitly in **Request** before repurposing it.
- **Remove request field** edits the draft and leaves the wallet alone. Edit
  complex expressions, endpoints and nested JSON directly in the request.
  **Mark secret for deletion** removes the shared secret on Save and leaves
  the references in place.

Use **Add to draft** to prepare several secrets or test a new secret before
saving. **Check credentials** and test uploads use staged values. **Clear entry**
resets the current input. **Undo wallet changes** clears staged wallet operations
and keeps request edits. **Discard…** drops both. Secrets stay in memory until
Save and never appear in exported JSON. Cancelling confirmation keeps the draft.
If saving fails, the app attempts to restore any wallet entries already changed.
Check KWallet if it reports that a restoration failed.

API keys can be placed in a header, query parameter, multipart field, URL encoded
form field, or JSON object field. The body placement must match the request type.
When the selected wallet key is already bound to the Authorization header,
switching between **API key** and **Bearer token** with the secret box empty
updates the draft directly. Click **Save** to keep the change.
Bearer and basic helpers start with the Authorization header. Basic auth stores
the base64-encoded `username:password` value in KWallet and adds the `Basic ` prefix
in JSON. A reused basic credential must already contain that encoded value.
Anonymous targets need no authentication fields.

References are supported in the endpoint, header/query values, multipart/form
values, and JSON string values. They are not supported in field names, raw file
contents, content-type settings, response extractors, or preprocessing arguments.
`${ENV:NAME}` remains supported in the same request-value locations. Substitution
runs once: placeholder-looking text inside a secret or environment value stays
literal. Prefer the query table to embedding credentials directly in a URL so
query values receive the appropriate encoding.

Missing/empty references and wallet access failures stop an upload. There is no
plaintext fallback. Checking or using wallet credentials may show KWallet's
access/unlock prompt. Environment values are read from the current process:
a variable available to this app may be absent from Dolphin or Gwenview.

Managed secret entry is masked and its value is never written to target JSON.
Existing inline values remain editable as ordinary JSON; move those to references
when configuring credentials.

## Import and export

**Import JSON...** reads one target definition into a disabled draft for review.
Review endpoint, credential references, and preprocessing commands before enabling
or testing it. Incomplete imports can be saved disabled. ID/filename conflicts
produce a new unique draft ID; existing targets are not replaced by import.

**Export...** exports the complete definition, including when the selected target
is a packaged link. It preserves credential references and replaces recognized
inline secret fields with environment references. The preview shows a replacement
count. Select **Show replaced inline secrets** to inspect the paths in a separate
scrolling list. Review any other private values before sharing. The exporter
cannot identify every custom field. Export to a separate regular file.
Supply referenced environment values or wallet entries on the receiving machine.
The app never retrieves wallet values to embed them in an export.

This release supports our single-target JSON format, version 1. Older imports
remain editable as disabled drafts but require the [manual format changes](target-format.md#updating-older-targets)
before enabling; there is no automatic conversion. ShareX `.sxcu` conversion,
bulk transfer, declared service-setup forms, and broader preferences remain in
the [plan](configuration-app-plan.md).

## Test an unsaved draft

The Test page shows the destination origin for literal URLs. Verify templated
endpoints in Request. Changing targets clears the sample file. Saving the same
target retains it. Editing the draft or choosing another sample clears the
prepared preview. Reload external changes before previewing or uploading.

The Test page offers four actions.

1. **Validate** checks the schema, literal HTTP or HTTPS endpoints, environment
   requirements, wallet reference names, and executable availability. It does not unlock KWallet, execute commands, or
   make a network request. Use **Check credentials** to check wallet availability.
2. **Parse response** uses pasted or captured response text, status,
   headers, and response URL through the same parser used by uploads. Select a
   string in the JSON tree and **Use JSON string** to set a shared URL,
   thumbnail, deletion, or error pointer. Customize a read-only preset first.
3. **Preview commands** runs commands on a temporary copy and reports the
   resulting file, MIME type, and size. **Open prepared file** opens that copy.
   It performs no upload and needs no upload credentials.
4. **Upload test file** uploads the selected file or a generated 32×32 PNG through
   the shared engine, resolving credentials, checking file constraints, running
   preprocessing, and showing progress. This sends data to the configured endpoint.

Preprocessing commands are ordinary local programs, not a sandbox. Review imported
commands before running them. Arguments are passed directly without an implicit
shell. The original sample is retained unchanged, including for output-file rules.
The first matching MIME rule runs; a failed command stops the test.

**Cancel** stops local preprocessing/network work. The remote service may already
have accepted an upload. Cancel before saving, changing targets, or closing the
manager. Tests do not copy upload URLs to the clipboard, send normal upload
notifications, retry, or save history. Results stay in the inspector and diagnostics;
**Copy diagnostics** is explicit. Editing the draft does not retroactively change
a captured response—run the parser or upload again as needed.

Export excludes managed target directories even when reached through a directory
symlink. Sensitive fields mixing literal text with credential references are
redacted as a whole; complete references with optional `Bearer ` or `Basic `
prefixes remain portable. If a sensitive JSON field contains a number, boolean,
array or object, the export preview flags the replacement as a string reference.
Check the service's expected JSON type before reusing that export.

Production sharing also redacts known secrets from errors and captured response
metadata. The actual shared, thumbnail and deletion URLs remain usable.

Failed uploads and extraction failures open **Diagnostics**, including when the
server returned HTTP 200. For offline parsing, use **Headers** to edit response
headers. If no HTTP response arrived, choose **Set status** in **Response
inspector** to start a manual fixture with status 200.

Captured responses are capped at 1 MiB, and diagnostic output/tree sizes are
bounded. Known credential/environment values and recognized inline secrets are
redacted in test results; Set-Cookie values are concealed. Pasted fixtures are
user-provided text and should be reviewed before copying diagnostics, especially
for secrets that this process has never resolved.

## Development and verification

Build dependencies include KF6 Wallet. Install the Python test dependencies as
described in the [test setup](../README.md#test). For an isolated manager workspace:

```sh
cmake -S . -B build -DBUILD_TESTING=ON -DPLASMA_SHARE_UPLOADER_USE_SOURCE_DATA=ON \
  -DPython3_EXECUTABLE=/tmp/plasma-share-test-venv/bin/python
cmake --build build
mkdir -p /tmp/my-upload-targets
build/src/plasma-share-uploader-config --targets-dir /tmp/my-upload-targets --presets-dir "$PWD/targets"
ctest --test-dir build --output-on-failure
```

Creating that empty test directory deliberately suppresses default activation.
The directory options do not redirect KWallet: credential operations still use
the current desktop's wallet. Automated credential tests inject an in-memory
store and send uploads only to a loopback HTTP server.
