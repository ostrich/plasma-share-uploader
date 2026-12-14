# Plasma Share Uploader Settings

A **target** tells Share where to upload a file and how to get the link back.
Open **Plasma Share Uploader Settings** from the application launcher, choose
**Configure…** in the upload picker, or run `plasma-share-uploader-config`.

## Add and manage targets

Choose **Add Target…** and pick a starting point.

- **Enable a preset** lists bundled services and templates. Select a preset
  to enable it, or choose **Set up copy** on a template and follow the
  [service setup notes](../targets/examples/README.md).
- **New custom target** starts a blank definition. Use the service’s upload
  API documentation to fill in the fields below.
- **Import JSON…** opens a [target file](#import-and-export) for review.

### Set up your own service

Suppose your service accepts a file in a multipart field called `image`
and returns `{"data":{"url":"https://example.org/photo.png"}}`.

1. In **General**, enter a name and unique ID. For images only, add `image/*`
   under **Accepted MIME types**. Leave the filters empty to allow any file.
2. In **Request**, enter the upload endpoint. Choose **POST** and
   **Multipart form**, then enter `image` as the **File field name**.
3. If the service requires a token, set it up in [Credentials](#credentials).
4. In **Response → Shared URL**, choose **JSON pointer** and enter
   `/data/url`. If the service returns just a link, choose **Plain URL**.
5. [Test the draft](#test-a-target) and choose **Enable**, then **Save**.
   If the picker is already open, click **Reload**.

You can also save a disabled draft and finish it later. **Save** (Ctrl+S)
applies changes to the selected target and its credentials. **Discard…**
cancels those edits. The **JSON** tab and the forms edit the same definition.
See the [JSON reference](target-format.md) for other request and response formats.

### Change or remove a target

| Goal | Action |
| --- | --- |
| Hide a service from Share | **Disable**. You can enable it again later. |
| Edit a linked preset | **Customize**. Saving creates an independent copy that stops receiving preset updates. |
| Undo a customization | **Restore preset…**. This replaces your custom settings with the packaged preset. |
| Keep two configurations | **Duplicate**. The copy gets a new ID and initially shares the same credential references. |
| Remove a custom target | **Delete…**. Stored credentials and the source of an external link are preserved. |

Click **Save** to apply your choice. For packaged presets such as Catbox
and Uguu, **Disable** removes the local link and leaves the preset available.

## Credentials

Use **Credentials** to store secrets in KWallet. For anonymous uploads, skip
this tab.

For a new credential, choose **Add a new binding…** if needed. Select
**API key**, **Bearer token**, or **Basic authentication**. For an API key,
choose the location and field name required by the service. Enter a **Wallet
name** and the secret, then **Save** and confirm the wallet changes.

### Use a copied target on another computer

1. Open **Credentials**. If there are several references, select the one
   you want under **Request field**.
2. Choose **Check credentials** to check the local wallet without uploading.
3. For a header such as `Bearer ${WALLET:work.api}`, keep the wallet name
   `work.api` and enter only the token in **Secret**. The request already
   supplies the `Bearer` prefix.
4. Choose **Save** and confirm. To test first, choose **Add to draft**.

Updating a wallet entry affects **every target that uses that name**. For a
separate credential, change the wallet name. **Remove request field** leaves
the secret in KWallet. **Mark secret for deletion** deletes the secret on
Save and leaves references in place.

If you use [environment variables](target-format.md#request-placeholders-and-credentials),
make sure the app opening Share has them too. A variable set in a terminal
may be missing from Dolphin or Gwenview.

## Import and export

Choose **Export…** to share one target. Review the JSON before sending it.
Export preserves credential references and replaces recognized inline secrets
with environment references. Check custom fields for private values the app
may have missed. Supply the referenced credentials separately on the other
computer.

Use **Add Target… → Import JSON…** to load the file as a disabled draft.
Review the upload endpoint and **Before Upload** commands before testing or
enabling it. **Commands run with your user account’s permissions.**

## Test a target

Open **Test** to try the current draft before saving it.

| Action | What it does |
| --- | --- |
| **Validate** | Checks the definition, environment variables and required programs locally. Use **Check credentials** for KWallet. |
| **Parse response** | Tests link extraction from a pasted response. Select a string in the JSON tree and choose **Use JSON string** to fill in its pointer. |
| **Preview commands** | Runs preprocessing on a temporary copy. Choose **Open prepared file** to inspect the result before uploading. |
| **Upload test file** | Sends the selected file to the service. Leave the selection empty to send a generated 32 × 32 PNG. |

Test uploads stay out of history and leave the clipboard unchanged.
Cancelling cannot retract a file the service has already accepted.

If Settings shows **Needs attention**, choose **Details…** and select an
issue to jump to the field or JSON line. If the JSON editor is read-only,
finish incomplete form entries or customize the linked preset first.

If a target is missing from Share, check that it’s enabled and saved. Each
selected file must match the target’s filters. If you specify both MIME types
and extensions, each file must match at least one of each.

## Global preferences

Open **Preferences…** at the bottom of the sidebar. **Save** here applies
only these preferences. Use **Reload** in an open picker to see changes.

### General

Choose a preferred service or remember the last selection. You still choose
when to upload. To prevent Share from contacting services for icons before
you select one, turn off both favicon and remote icon downloads.

### Clipboard

By default, Share copies one plain URL per line. Choose Markdown, BBCode or
HTML, preview a separator for multiple links, or turn off automatic copying.
You can also choose whether to copy successful links when some uploads fail.

### Notifications

Choose which results trigger a notification. Success, partial success and
failure are all enabled by default.

### Network

Uploads time out after 30 seconds of inactivity by default. Increase this
for slow services. By default, Share stops when a file fails. Turn this
option off to try the remaining files in the batch.

### Upload history

Under **Preferences → History**, enable **Record successful uploads** and
save. Recording is off by default. Use **Excluded targets…** to skip private
services. Exclusions apply by target ID on this computer.

Open **History…** from Settings or Share, or run
`plasma-share-uploader-config --history`.

- Press **Ctrl+F** to find an upload by filename, service or link. Select
  multiple files and press **Ctrl+C** to copy links in the order shown.
- **Remove Selected** and **Clear History…** affect only local records.
  Clearing includes hidden results. Choose **Save** to apply or **Discard**
  to undo.
- **Opening a deletion link can immediately delete the remote file.**
  Check the warning before proceeding.

Entries stay until you remove them unless you set an age or count limit.
Both limits apply when recording uploads, opening or refreshing History,
and saving new limits. Turning off recording keeps existing entries.

## Where files are stored

| File or directory | Default location |
| --- | --- |
| Targets | `~/.config/plasma-share-uploader/targets/` |
| Preferences | `~/.config/plasma-share-uploader/settings.json` |
| History | `~/.local/state/plasma-share-uploader/history.jsonl` |

These paths respect `XDG_CONFIG_HOME` and `XDG_STATE_HOME`. History stores
filenames, timestamps, service names and links, including deletion links,
**unencrypted**. Protect the file and its backups.

Use **Open target folder** to edit files by hand. Share reads top-level
`*.json` files up to 4 MiB. Keep IDs unique and move inactive files into
`disabled/`. Replace a preset link with a copy before editing it. Catbox
and Uguu are enabled automatically only when the folder is first created.
