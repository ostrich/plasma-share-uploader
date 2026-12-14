# Plasma Share Uploader

Add your own upload targets to the KDE Plasma 6 Share menu. Configure a
service in Settings or import a JSON definition, then upload files directly
from Dolphin, Gwenview, and other KDE apps.

![Gwenview’s Share menu and the Upload To… picker with Catbox and Uguu.se](docs/screenshot.png)

## Share your first image

[Catbox](https://catbox.moe/) and [Uguu](https://uguu.se/) come preconfigured
for image uploads.

1. [Install Plasma Share Uploader](docs/build.md), then restart Dolphin or Gwenview.
2. Select one or more images and choose **Share → Upload To…**.
3. Choose a service. When the upload finishes, the links are on your
   clipboard, ready to paste with **Ctrl+V**.

The picker shows services that accept every file you selected.

## Customize sharing

Open **Plasma Share Uploader Settings** from the application launcher or
choose **Configure…** in the picker.

- **Use another service.** Choose **Add Target…** to [set up a service](docs/configuration-app.md#add-and-manage-targets)
  or [import a JSON file](docs/configuration-app.md#import-and-export). Click
  **Enable**, then **Save**.
- **Copy links as Markdown, BBCode, or HTML.** Choose a format under
  [Preferences → Clipboard](docs/configuration-app.md#clipboard).
- **Find a link later.** Enable **Record successful uploads** under
  [Preferences → History](docs/configuration-app.md#upload-history). Open
  **History…** from the picker or Settings to search past uploads.

[Settings guide](docs/configuration-app.md) · [Target JSON format](docs/target-format.md) · [Build and test](docs/build.md) · [Changelog](CHANGELOG.md) · [GPL-3.0-or-later](LICENSE)
