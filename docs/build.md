# Install, build, and test Plasma Share Uploader

[Clone the repository](https://github.com/ostrich/plasma-share-uploader) and
choose either the Arch Linux package or a build from source.

```sh
git clone https://github.com/ostrich/plasma-share-uploader.git
cd plasma-share-uploader
```

After installation, restart any open apps that use the Share menu, such as
Dolphin or Gwenview.
Then [try sharing an image](../README.md#share-your-first-image).

## Arch Linux

With Git and `base-devel` installed, run the following command as your regular
user from the repository root. The [PKGBUILD](../packaging/arch/PKGBUILD) fetches
the latest upstream code, so local edits are excluded.

```sh
(cd packaging/arch && makepkg -si)
```

## Build from source

Install the following tools and development packages.

- A C++20 compiler, CMake 3.24 or newer, and Extra CMake Modules
- Qt 6.8 or newer with Qt Declarative and Quick Controls
- KDE Frameworks 6 Purpose, CoreAddons, Notifications, Wallet, Kirigami,
  and Syntax Highlighting, including its QML module

Install KDE’s QQC2 desktop style for the interface. The bundled image services
use `exiv2` to strip metadata from temporary copies of JPEG, TIFF, and WebP
files. Install it or remove those rules in **Before Upload**.

From the repository root, build and install the plugin, Settings app, desktop
launcher, presets, and JSON Schema together.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel
sudo cmake --install build
```

The installation prefix follows KDE’s installation, usually `/usr`. Presets go
under `${CMAKE_INSTALL_PREFIX}/share/plasma-share-uploader/targets/`. The plugin
goes under `kf6/purpose` in Qt’s plugin directory.

For a custom prefix, set `CMAKE_INSTALL_PREFIX` when configuring CMake.
To relocate the plugin too, set `KDE_INSTALL_QTPLUGINDIR` and add that
directory to the host application’s `QT_PLUGIN_PATH`.

## Upgrade from 0.3.0

Upgrade the plugin, Settings app, and presets together. Linked presets update
with the package. [Convert custom targets manually](target-format.md#updating-older-targets)
before using them with the new version.

## Run the tests

Install Qt Test, Qt Quick Test, and Python 3 with venv support in addition
to the build dependencies. From the repository root, run the following
commands to create a separate test build and install `jsonschema` locally.

```sh
python3 -m venv build/test-venv
build/test-venv/bin/python -m pip install -r tests/requirements.txt
cmake -S . -B build/test -DBUILD_TESTING=ON \
  -DPython3_EXECUTABLE="$PWD/build/test-venv/bin/python"
cmake --build build/test --parallel
ctest --test-dir build/test --output-on-failure
cmake --build build/test --target imshare_ui_qmllint
```

The suite covers the schema and parser, target management, uploads, Qt Quick
controls, and the plugin through Purpose. Automated uploads use a local HTTP
server, credential tests use an in-memory store, and GUI tests run offscreen.
See the [UI validation](qml-migration-validation.md) and
[format validation](target-format-validation.md) reports for coverage and limits.

## Try Settings with temporary targets

After building the tests, launch Settings with a fresh target directory and
the presets from this checkout.

```sh
build/test/src/plasma-share-uploader-config --targets-dir "$(mktemp -d)" \
  --presets-dir "$PWD/targets"
```

The empty directory starts with no enabled targets. These options redirect
only target definitions. Preferences, history, the icon cache, and KWallet
still use your desktop account.

To use the checkout’s presets by default in a development build, configure
CMake with `-DPLASMA_SHARE_UPLOADER_USE_SOURCE_DATA=ON`. Existing target links
keep their current destinations.
