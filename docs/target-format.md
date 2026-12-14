# Target JSON format, version 1

Each target is a UTF-8 JSON object. This example uploads a PNG or JPEG as
a multipart form and reads the share link from `{"data":{"url":"…"}}`.
Replace the endpoint, file field and response pointer to match your service.

```json
{
  "schemaVersion": 1,
  "id": "example",
  "displayName": "ExampleHost",
  "accept": {
    "mimeTypes": ["image/png", "image/jpeg"],
    "extensions": ["png", "jpg", "jpeg"]
  },
  "request": {
    "url": "https://example.com/upload",
    "method": "POST",
    "body": {
      "type": "multipart",
      "fileField": "image"
    }
  },
  "response": {
    "url": {"type": "json_pointer", "pointer": "/data/url"},
    "error": {"type": "json_pointer", "pointer": "/error/message"}
  }
}
```

Start with a [service template](../targets/examples/README.md) or use the
[JSON Schema](../schemas/target-v1.schema.json) in your editor. To try a
definition, [import it into Settings](configuration-app.md#import-and-export)
and open **Test**.

## Fields

| Required field | Value |
| --- | --- |
| `schemaVersion` | Integer `1`. |
| `id` | Unique string matching `[a-z0-9][a-z0-9_-]*`. |
| `request` | [Upload endpoint, method and body](#request). |
| `response` | [How to extract links and errors](#response-extraction). Must include `url`. |

| Optional field | Value |
| --- | --- |
| `displayName` | Name in the picker. Defaults to `id` if omitted or empty. |
| `description` | Short description of the service. |
| `icon` | Local image path, HTTP(S) image URL or theme icon name. |
| `accept` | [File filters](#accepted-files). Omit to accept all files. |
| `preUpload` | [Ordered preprocessing rules](#pre-upload-commands). |
| `$schema` | Schema path or URL for editors. The uploader does not fetch it. |

Omit unused fields. Use the specified JSON types. Only `request.body.value`
accepts `null`. The editor preserves unknown metadata. Use
[Settings](configuration-app.md#add-and-manage-targets) to enable a target.

A local image or explicit icon URL takes priority over favicon lookup.
Otherwise Share can request `/favicon.ico` from the upload origin when the
picker opens. The fallback is the chosen theme icon or `image-x-generic`.
[Preferences → General](configuration-app.md#general) controls icon downloads.

## Accepted files

Both filters are optional arrays of strings. Matching ignores case.

- `mimeTypes` matches file contents. Use exact types such as `image/png`,
  a family such as `image/*`, or `*/*`.
- `extensions` matches the final filename suffix. Both `jpg` and `.jpg` work.
  Compound suffixes, wildcards, spaces and path separators are invalid.

Every selected file must match at least one entry in each nonempty list.
In the example, renaming a PNG to `.txt` fails the extension check, and
renaming text to `.png` fails the MIME check. Filters apply before preprocessing.

## Request

Set `request.url` to an absolute HTTP(S) URL, `request.method` to uppercase
`POST` or `PUT`, and `request.body` to one of the objects described below.

| `body.type` | Methods | Fields |
| --- | --- | --- |
| `multipart` | POST | Required nonempty `fileField` names the file part. Optional `fields` adds form values. |
| `raw` | POST, PUT | Sends the file bytes. Optional `contentType` defaults to `application/octet-stream`. |
| `form_urlencoded` | POST, PUT | Required `fields` map, which can be empty. Sends `application/x-www-form-urlencoded`. |
| `json` | POST, PUT | Required `value` accepts any JSON value. Sends `application/json`. |

Only multipart and raw bodies send the file itself. Form and JSON requests
send the configured data once per selected file. For example, to send the
filename and a flag, use this `request.body` object.

```json
{"type": "json", "value": {"name": "${FILENAME}", "public": true}}
```

`request.headers`, `request.query` and body `fields` are maps with nonempty
keys and string values. Header names must be valid HTTP field names and
unique regardless of case. Query parameters are percent-encoded and appended
to any existing query. Let the body type set `Content-Type`, especially
for multipart requests that need a boundary.

When switching body types, only the selected type’s settings are sent.
Any retained fields must still have the correct JSON type.

### Request placeholders and credentials

| Placeholder | Substitution |
| --- | --- |
| `${FILENAME}` | Upload basename, percent-encoded in the endpoint URL. |
| `${ENV:NAME}` | Environment variable in the calling app. Names match `[A-Za-z_][A-Za-z0-9_]*`. |
| `${WALLET:name}` | KWallet entry. Names can contain letters, digits, dots, dashes and underscores. |

Use placeholders in the URL, header and query values, multipart and form
values, and strings anywhere in a JSON body. Keys, content types, file
contents and response extractors stay literal. Expansion happens once.
Missing or empty credentials and environment values stop the upload.
Use `request.query` for query values that need encoding.

For bearer authentication, set `request.headers` as follows and
[store the token in KWallet](configuration-app.md#credentials).

```json
{"Authorization": "Bearer ${WALLET:work.api}"}
```

Malformed `${ENV:…}` and `${WALLET:…}` references are invalid. JSON body
strings also reject unsupported uppercase placeholders. There is no token
for file contents or base64 encoding.

## Response extraction

Set `response.url` to an extractor for the shared URL. Add `thumbnail`,
`deletion` or `error` under `response` as needed. Each extractor is an object
with a required `type`. Responses are limited to 1 MiB.

| Type | How to select a value |
| --- | --- |
| `text_url` | Use the response body as plain text. For `error`, this is the error message. |
| `json_pointer` | Set `pointer` to a [JSON Pointer](#json-pointer) selecting a string. |
| `regex` | Set `pattern` to a nonempty Qt regular expression. Use `group` to select a capture from the first match. Defaults to `1`. Use `0` for the entire match. |
| `header` | Set `name` to an HTTP response header. Matching ignores case. |
| `redirect_url` | Read a 3xx redirect to a different URL. A fragment-only change is ignored. |
| `xml_path` | Set `path` to an [XML element path](#xml-element-paths). |

A regex capture must exist. `group` must be an integer from 0 to 2147483647.
Retained fields for other extractor types must still have the correct types.

### JSON Pointer

Use [RFC 6901](https://www.rfc-editor.org/rfc/rfc6901) syntax without a
leading `#`. Keys are case-sensitive. Escape `~` as `~0` and `/` as `~1`.

| Pointer | Selects |
| --- | --- |
| `""` | The entire response if it is a JSON string. |
| `"/"` | The value of an empty object key. |
| `"/files/0/url"` | The first file’s `url`. |
| `"/a~1b/m~0n"` | Key `m~n` inside key `a/b`. |

Array indexes start at zero. Use unsigned decimal digits without leading
zeroes. Missing values, numbers, objects and arrays yield no string.

### XML element paths

`/files/file[2]/url` selects the first `url` child of the second `file`
under the root `files`. Child indexes start at one and default to the first
match. The root cannot have an index. The result includes descendant text.

Names match `[A-Za-z_][A-Za-z0-9_.:-]*`. Namespace prefixes match literally.
Paths cannot contain `//`, wildcards, attributes, functions or other XPath
predicates.

### Links and errors

Extracted links must be absolute HTTP(S) URLs with a hostname. Surrounding
whitespace is trimmed. Only `redirect_url` resolves relative locations against
the reply URL. When used for `response.url`, it captures the redirect
instead of following it.

A missing share link fails the upload. Missing or empty thumbnail and deletion
links are skipped, but a malformed link in either field fails extraction.
The uploader does not visit links to check availability.

For HTTP errors, `response.error` supplies the message if available. Otherwise
the uploader uses the response body or reports an empty response. An error
extractor can also explain a missing share link on an HTTP success response.
Use [Parse response](configuration-app.md#test-a-target) to check a sample.

## Pre-upload commands

`preUpload` is an array of rules. Only the first rule matching the file’s
MIME type runs. Put a `*/*` fallback last. Files with no match upload unchanged.

Each rule needs a nonempty `mime` array, a `fileHandling` mode and a nonempty
`commands` array. For example, this rule strips metadata from a copy of a PNG.

```json
{
  "mime": ["image/png"],
  "fileHandling": "inplace_copy",
  "commands": [{"argv": ["oxipng", "--strip", "all", "${FILE}"]}]
}
```

| `fileHandling` | Required command arguments |
| --- | --- |
| `inplace_copy` | Each command must use `${FILE}` for the temporary copy. Commands run in order. `${OUT_FILE}` is invalid. |
| `output_file` | Use exactly one command with `${FILE}` for the input and `${OUT_FILE}` for the temporary output. |

Each command’s `argv` is an array of nonempty strings. Start with the
executable and give each argument its own entry. Commands run directly
without a shell. Only the file placeholders above are supported.

Optional `timeoutMs` sets a per-command timeout in milliseconds from 1 to
2147483647. The default is 30000. A timeout, nonzero exit or missing output
stops the upload.

**Review commands before running them.** They run with your permissions.
Install the required programs separately and use **Test → Preview commands**
to inspect the prepared file.
