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

- **Connect your own server or a third-party service.** [Add a target](docs/configuration-app.md#add-and-manage-targets)
  and choose which files it accepts, how to upload them, and where to find
  the share link in the response.
- **Keep credentials in KWallet.** [Store API keys and tokens](docs/configuration-app.md#credentials)
  separately so you can share a target definition without sharing your credentials.
- **Prepare files before uploading.** [Run commands](docs/target-format.md#pre-upload-commands)
  to strip photo metadata or compress images while keeping the originals intact.
- **Test a service before enabling it.** [Try a sample response](docs/configuration-app.md#test-a-target)
  to check link extraction offline, or upload a test file to the service.
- **Find and reuse links.** Turn on [local upload history](docs/configuration-app.md#upload-history)
  to search past uploads and copy several links at once. Exclude private
  services or set a retention limit.

[Settings guide](docs/configuration-app.md) · [Target JSON format](docs/target-format.md) · [Build and test](docs/build.md) · [Changelog](CHANGELOG.md) · [GPL-3.0-or-later](LICENSE)
