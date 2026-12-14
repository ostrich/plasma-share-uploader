# Build and install Plasma Share Uploader

Clone the repository, then choose the [Arch Linux package](#arch-linux) or
[build with CMake](#build-with-cmake).

```sh
git clone https://github.com/ostrich/plasma-share-uploader.git
cd plasma-share-uploader
```

## Arch Linux

With `base-devel` installed, run the following command as your regular user.
It installs dependencies, builds the package, and installs it.

```sh
(cd packaging/arch && makepkg -si)
```

The [PKGBUILD](../packaging/arch/PKGBUILD) fetches the latest upstream code.
To build local changes, use CMake instead.

## Build with CMake

Install the build tools and development packages for your distribution.

- C++20 compiler, CMake 3.24+, and Extra CMake Modules
- Qt 6.8+ with Qt Declarative and Quick Controls
- KDE Frameworks 6 with Purpose, CoreAddons, Notifications, Wallet, Kirigami,
  and Syntax Highlighting (including its QML module)

At runtime, the interface uses KDE’s QQC2 desktop style. The bundled image
presets use `exiv2` to strip metadata from copies of JPEG, TIFF, and WebP files.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel
sudo cmake --install build
```

## Check the installation

Restart Dolphin or Gwenview, select an image, and open **Share → Upload To…**.
You should see the upload picker. Close it with **Cancel** to skip uploading.

## Run the tests

You can run the tests without installing the plugin. In addition to the
[CMake build dependencies](#build-with-cmake), install Qt Test, Qt Quick Test,
and Python 3 with `venv` and `pip`.

```sh
python3 -m venv build/test-venv
build/test-venv/bin/python -m pip install -r tests/requirements.txt
cmake -S . -B build/test -DBUILD_TESTING=ON \
  -DPython3_EXECUTABLE="$PWD/build/test-venv/bin/python"
cmake --build build/test --parallel
ctest --test-dir build/test --output-on-failure
cmake --build build/test --target imshare_ui_qmllint
```

[GUI tests](qml-migration-validation.md) run offscreen. Upload tests use a
local HTTP server, and credential tests use an in-memory store.
