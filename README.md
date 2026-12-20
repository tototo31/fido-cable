<div align="center">
    <h1>Fido CaBLE</h1>
</div>

<div align="center">
  <p>Cardputer Zero hybrid passkey bridge: scan browser FIDO QR codes and proxy CTAP2 to a USB security key over hidraw.</p>
</div>

<p align="center" style="margin: 20px 0; display: flex; justify-content: center; flex-wrap: wrap; gap: 12px;">
  <img src="https://img.shields.io/badge/SDL2-173B73?style=flat-square&logo=sdl&logoColor=white" alt="SDL2" />
  <img src="https://img.shields.io/badge/CMake-064F8C?style=flat-square&logo=cmake&logoColor=white" alt="CMake" />
  <img src="https://img.shields.io/badge/LVGL-2A9FD6?style=flat-square&logo=lvgl&logoColor=white" alt="LVGL" />
  <img src="https://img.shields.io/badge/Raspberry%20Pi-A22846?style=flat-square&logo=raspberrypi&logoColor=white" alt="Raspberry Pi" />
</p>

<p align="center">
  <a href="https://discord.gg/ysQAWBUE9Q">
    <img
      src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=flat-square&logo=discord&logoColor=white"
      alt="Join Discord"
    />
  </a>
</p>
Desktop builds use an SDL simulator for UI preview. Device builds use Linux framebuffer/DRM plus the Cardputer Zero camera and USB host port.

## Project Overview

Architecture A: Cardputer is the hybrid **authenticator / CMHD** side.

1. Enumerate FIDO USB keys via `/dev/hidraw*` (usage page `0xF1D0`) and run CTAPHID `getInfo`.
2. Scan a browser `FIDO:/…` QR with the camera (desktop emits a sample URI).
3. Start a caBLE/PXP session that proxies CTAP2 CBOR to the selected key.

MVVM layout matches the Cardputer Zero Template (`src/app`, `model`, `viewmodel`, `view`, `platform`, plus `src/fido`).

Screens:

- **Keys**: USB hidraw FIDO keys. A present or mute PC/SC card is an extra row on the same list. `F`/`X` move the selection. `Enter`, `S`, or key `6` starts the QR scanner. Key `8` opens Key Info for the selected key, or reads the selected card. Hold `4` or `ESC` to exit. `Fn+H` opens keyboard help.
- **Readers**: key `5`, when `pcscd` is available, replaces the key list with the CCID reader list. Key `5` returns to the USB keys. Key `8` reads a card. `R` refreshes.
- **Card**: ATR and T=0 or T=1 protocol for the selected card. `F`/`X` scroll. `Enter` or `R` reads again. `ESC` returns to Keys.
- **Key Info**: CTAPHID `getInfo` for the selected key. `F`/`X` scroll. `Enter` probes again. `R` retries. `S` starts set or change PIN. `ESC` returns to Keys.
- **Scan QR**: camera preview and `FIDO:/` decode. `ESC` cancels. Desktop builds emit a sample URI.
- **Hybrid**: caBLE session status. `Enter` proxies `getInfo` through the USB key. `R` restarts. The session asks for the USB key PIN only when the CTAP request asks for user verification. During PIN entry, `Enter` submits and backspace deletes a digit.

### Key Info PIN

On Key Info, `S` starts set or change. If a PIN is already set, enter the current PIN, then the new PIN, then repeat the new PIN. If no PIN is set, enter the new PIN, then repeat it. Each PIN is 4 to 63 characters. `Enter` advances, backspace deletes, and `ESC` cancels. Touch the key when asked. Desktop mock keys cannot set a PIN.

### Device notes

- Enable USB host (`extport_usb`) before plugging in a security key.
- Device builds list only real hidraw FIDO keys. The desktop mock key is not shown.
- When `pcscd` is running, card rows join the Keys list, and key `5` opens the reader list. That button stays empty while the daemon is down. Desktop builds never offer the toggle. A virtual NFC bridge row is labeled from the reader and the card name.
- `/dev/hidraw*` may require `udev` rules or membership in a group that can open hidraw.
- The live caBLE path is the packaged Python helper at `/usr/share/fido-cable/cable-auth/main.py`. It handles BLE advertisement, the tunnel, and USB CTAP. Desktop builds still use the local mock `getInfo` path.

## Repository Layout

```text
.
├── assets/                 # Runtime assets used by the app
│   ├── applications/       # Desktop/app launcher metadata
│   ├── audio/              # Audio resources
│   ├── fonts/              # TTF fonts loaded through FreeType
│   └── images/             # Image resources, including fido-cable.png, fido-cable_80.png, and fido-cable_100.png
├── config/                 # Theme defaults in fido-cable.conf
├── screenshot/             # Old Template Hello World captures; they still show the template UI and are not store-ready
├── src/
│   ├── app/                # Application lifecycle, asset loading, screen management
│   ├── config/             # LVGL config headers for desktop and device builds
│   ├── fido/               # CTAP, hidraw enumeration, QR parse, and the caBLE session
│   ├── logger/             # Project logging wrapper
│   ├── model/              # Base application data model
│   ├── platform/           # Platform input/hardware integration
│   ├── reactive/           # LVGL observer subjects and binding helpers
│   ├── view/               # Theme, UI constants, screens, and widgets
│   │   ├── screens/        # Page-level LVGL screens
│   │   └── widgets/        # Reusable LVGL widgets such as nav bar and icon button
│   ├── viewmodel/          # BaseViewModel and UI-facing actions/state subjects
│   └── main.cpp            # Program entry point
├── tools/
│   └── cable-auth/         # Packaged Python helper for live BLE advert, tunnel, and USB CTAP
├── CMakeLists.txt          # Build graph, dependencies, options, targets
├── CMakePresets.json       # Desktop/device configure and build presets
└── README.md
```

### Modules

- `src/app/asset_manager.*`: resolves runtime assets from the optional CMake asset root, source tree `assets/`, and installed `/usr/share/<APP_NAME>/` path.
- `src/app/screen_namager.cpp`: switches LVGL screens when the current page subject changes.
- `src/app/desktop_simulator_frame.*`: owns the desktop SDL window, renderer, high-resolution shell textures, input, and LVGL texture composition.
- `src/config/lv_conf_desktop.h`: desktop LVGL rendering settings.
- `src/config/lv_conf_cm0.h`: embedded Linux/CardputerZero LVGL settings.
- `src/platform/linux_input.*`: Linux evdev keypad support and desktop SDL keyboard routing for nav buttons.
- `src/reactive/subjects.*`: typed wrappers around LVGL subjects.
- `src/reactive/bindings.*`: helper bindings for labels, theme, widget values, flags, states, and events.
- `src/view/widgets/navbar.*`: bottom navigation bar and icon-button action mapping.
- `src/view/widgets/icon_button.*`: transparent icon button with font/color/theme support.
- `tools/cable-auth/main.py`: live caBLE helper installed to `/usr/share/fido-cable/cable-auth/main.py`.

## Build Options

Common CMake cache options:

| Option | Default | Description |
| --- | --- | --- |
| `USE_DESKTOP` | `ON` | Build SDL desktop simulator when `ON`; build embedded Linux target when `OFF`. |
| `APP_NAME` | `fido-cable` | Application name used by installed asset lookup. |
| `APP_ASSETS_ROOT` | empty | Optional runtime asset root. Expected layout includes `fonts/`, `images/`, etc. |
| `APP_CONFIG_FILE` | platform default | Optional config path. Defaults to `config/fido-cable.conf` for desktop builds and `/etc/fido-cable.conf` for device builds. |
| `APP_KEY_INPUT_DEVICE` | empty | Optional Linux evdev device path, e.g. `/dev/input/event0`. Empty means auto-scan `/dev/input/event*`. |
| `APP_FRAMEBUFFER_DEVICE` | `/dev/fb0` | Linux framebuffer device used by embedded builds when `APP_USE_DRM=OFF`. |
| `APP_USE_DRM` | `OFF` | Use LVGL's Linux DRM/KMS backend instead of fbdev for embedded builds. |
| `APP_DRM_DEVICE` | `/dev/dri/card0` | DRM device path used when `APP_USE_DRM=ON`. |
| `APP_DRM_CONNECTOR_ID` | `-1` | DRM connector id used when `APP_USE_DRM=ON`; `-1` auto-selects. |

Asset lookup order:

1. `APP_ASSETS_ROOT` when provided by CMake
2. source-tree `assets/` for development
3. `/usr/share/<APP_NAME>/` for installed deployments

Theme and highlight color are configured in `config/fido-cable.conf`:

```ini
[application]
dark_mode=no
accent=0
```

`dark_mode` accepts `yes`/`no`, `true`/`false`, and `1`/`0`. `accent` selects the highlight color: `0` green, `1` blue, `2` violet, `3` orange, `4` teal, `5` pink. Other values wrap into that range.

On the Keys page, key `7` is the sun/moon button. A tap cycles the accent. Holding it switches light and dark mode and does not also change the accent. The icon, the selected row, and the help labels use the current accent.

Installed device builds load `/etc/fido-cable.conf` when no user file exists. Changing the theme writes `$XDG_CONFIG_HOME/fido-cable/fido-cable.conf`, or `~/.config/fido-cable/fido-cable.conf` when `XDG_CONFIG_HOME` is not set. That user file takes precedence on the next launch. Desktop builds read and write `config/fido-cable.conf`.

## Desktop Builds

Desktop builds are intended for fast UI development. LVGL renders at the device-native `320x170` resolution, while SDL composites that texture into a hardware-accelerated, high-DPI simulator window with the full-resolution device shell.

Current dependencies info:

| Dependency | Version | Source | Notes |
| --- | --- | --- | --- |
| LVGL | `v9.5.0` | `CMakeLists.txt` FetchContent | Main GUI framework. |
| fmt | `12.1.0` | System package manager or `vcpkg.json` override | Logging and formatted strings. |
| libpng | `1.6.48` | System package manager or `vcpkg.json` override | PNG image decoding support for LVGL. |
| libjpeg-turbo | `3.1.3` | System package manager or `vcpkg.json` override | JPEG image decoding support for LVGL. |
| zlib | `1.3.1` | System package manager or `vcpkg.json` override | Compression dependency used by image libraries. |
| SDL2 | `2.32.54` | System package manager or `vcpkg.json` override | Desktop simulator display and input backend. |
| FreeType | `2.13.3` | System package manager or `vcpkg.json` override | Runtime TTF font rendering. |

> Windows vcpkg installs use the versions above through manifest mode, with the registry baseline pinned in `vcpkg-configuration.json`.

### Linux Desktop

Debian/Ubuntu dependencies:

```shell
sudo apt update
sudo apt install -y \
  build-essential \
  cmake \
  ninja-build \
  libpng-dev \
  libjpeg-dev \
  libfmt-dev \
  libsdl2-dev \
  libfreetype-dev \
  zlib1g-dev
```

> [!NOTE]
> Minimal CMake version is 3.31.0 (in coordinate with Debian 13 trixie), for Ubuntu user you can install latest cmake via `snap`
> and run following cmake command with `/snap/bin/cmake`.


Configure:

```shell
cmake --preset linux-x86-64
```

Build:

```shell
cmake --build --preset linux-x86-64-dbg
# alternatively, you can run release build
# cmake --build --preset linux-x86-64-rel
```

Run:

```shell
./build/linux-x86-64/Debug/fido-cable
# or launch release build
# ./build/linux-x86-64/Release/fido-cable
```

### macOS Desktop

Install the Apple command-line tools:

```shell
xcode-select --install
```

Install dependencies with Homebrew:

```shell
brew install \
  cmake \
  ninja \
  libpng \
  jpeg \
  fmt \
  sdl2 \
  freetype \
  dpkg \
  zlib
```

Configure for Apple Silicon:

```shell
cmake --preset darwin-arm64
```

Build:

```shell
cmake --build --preset darwin-arm64-dbg
# alternatively, you can run release build
# cmake --build --preset darwin-arm64-rel
```

Run:

```shell
./build/darwin-arm64/Debug/fido-cable
# or launch release build
# ./build/darwin-arm64/Release/fido-cable
```

For Intel macOS, use the `darwin-x86-64` configure preset and matching build preset:

```shell
cmake --preset darwin-x86-64
cmake --build --preset darwin-x86-64-dbg
# alternatively, you can run release build
# cmake --build --preset darwin-x86-64-rel
./build/darwin-x86-64/Debug/fido-cable
# or launch release build
# ./build/darwin-x86-64/Release/fido-cable
```

### Windows Desktop

Install CMake and Ninja:

```powershell
winget install Kitware.CMake
winget install Ninja-build.Ninja
```

Install a C++ toolchain. Choose one of the following.

MSVC Build Tools:

```powershell
winget install Microsoft.VisualStudio.BuildTools
```

In the Visual Studio installer, enable **Desktop development with C++** and make sure MSVC and a Windows SDK are selected.

MinGW-w64:

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```
Alternatively, you can download from [`winlibs`](https://winlibs.com/). 

Install vcpkg:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

Configure environmental variables for current terminal:

```
$env:VCPKG_ROOT="C:\vcpkg"
$env:PATH="$env:VCPKG_ROOT;$env:PATH"
```

> [!TIP]
> Change `VCPKG_ROOT` to your vcpkg installation directory if it is located elsewhere.
>
> These environment variables are **session-scoped**, meaning they only apply to the current terminal session.
> Once the terminal is closed, the variables will be lost and need to be set again in a new session.
> If you want to a persist environment variable
> ```powershell
> setx VCPKG_ROOT "C:\vcpkg"
> ```


Configure and build with MSVC:

> [!IMPORTANT]
> These steps require launching CMake from a **Developer Command Prompt** or **Developer PowerShell** provided by Visual Studio.
>
> This ensures that the MSVC environment (compiler, linker, and Windows SDK paths) is properly initialized.
>
> Without this environment setup, CMake may fail to detect or correctly configure the MSVC toolchain.

```powershell
cmake --preset win32-msvc
cmake --build --preset win32-msvc-dbg
.\build\msvc\Debug\fido-cable.exe

# alternatively for release build
# cmake --build --preset win32-msvc-rel
# .\build\msvc\Release\fido-cable.exe
```

Configure and build with MinGW-w64:

> [!IMPORTANT]
> These steps require a properly configured MinGW-w64 toolchain in your system PATH.
>
> Please ensure the following compilers are available in the current terminal session:
> - gcc
> - g++
> - ld
> - ar
>
> You can verify the setup by running:
> ```powershell
> gcc --version
> g++ --version
> ```
>
> If these commands are not recognized, you must add MinGW-w64 `bin` directory to your PATH before configuring CMake.

```powershell
cmake --preset win32-mingw64
cmake --build --preset win32-mingw64-dbg
.\build\mingw64\Debug\fido-cable.exe

# alternatively for release build
# cmake --build --preset win32-mingw64-rel
#.\build\mingw64\Release\fido-cable.exe
```
> [!NOTE]
> `VCPKG` will handle the dependencies during CMake configuration process automatically, 
> this may take several minutes depend on you network connection.

## CardputerZero Cross Build

This preset builds an aarch64 Linux target from a host machine with an `aarch64-linux-gnu-gcc/g++` toolchain.
The BSP at `.cache/sdk_bsp-src` is treated as a sysroot: headers, libraries, startup objects, and pkg-config metadata are resolved from that directory first.
If that directory does not exist on the first configure, the toolchain downloads and extracts `sdk_bsp.tar.gz` automatically before CMake runs compiler checks.

Install a cross compile toolchain:

+ Debian

```shell
sudo apt install crossbuild-essential-arm64
```
+ MacOS

```shell
brew install aarch64-unknown-linux-gnu
```

> [!NOTE]
> On Windows, it's recommended to use WSL for cross build
> or you can download [cross compile tools](https://sysprogs.com/getfile/2542/raspberry64-gcc14.2.0.exe) and configure the `PATH` yourself

Configure:

```shell
cmake --preset cp0-cross
```

Build:

```shell
cmake --build --preset cp0-cross-dbg
# or release build
# cmake --build --preset cp0-cross-rel
```

Deploy the release package to your device after filling in your device user and IP:

```shell
REMOTE_USER=<user> REMOTE_HOST=<device-ip> ./deploy.sh
```

By default, the debian package is copied to '$HOME' folder, normally it's under '/home/\<user\>'.

On your device, check the runtime packages first, then install the copied package with `apt` and replace the package file name with the one you copied:

```shell
sudo apt install --no-install-recommends "./Fido CaBLE_0.5.0_rev1_arm64.deb"
```

The filename contains a space, so keep the quotes. Replacing a copy of the same version needs `--reinstall`:

```shell
sudo apt-get install --reinstall --no-install-recommends -y "./Fido CaBLE_0.5.0_rev1_arm64.deb"
```

## Check device runtime packages

On the Cardputer, after copying the `.deb`, check the runtime packages **before** installing. The best method is to query the Debian dependencies of the package on the device.

```shell
apt-cache policy python3-fido2 python3-cbor2 python3-cryptography python3-dbus python3-gi python3-websockets bluez libcamera0.8 libzbar0t64 libpcsclite1
```

Or simulate the install and read which of those packages would be pulled in:

```shell
sudo apt-get install --no-install-recommends -s "./Fido CaBLE_0.5.0_rev1_arm64.deb"
```

Each listed package should show a candidate version. `pcscd` is optional and is not a hard `Depends`. The Readers key stays empty while that daemon is down.

## Development Guide

### Navigation Keys

On the Keys page, the bottom bar maps keys `4` through `8` from left to right:

| Key | Action |
| --- | --- |
| `4` / `ESC` | Hold to exit. A short `ESC` on any other page goes back. |
| `5` | Toggle the USB key list and the PC/SC reader list, when PC/SC is available. |
| `6` / `Enter` / `S` | Scan a browser QR code. |
| `7` | Tap to cycle the highlight color. Hold to switch light and dark mode. |
| `8` | Open Key Info, or read the selected card. |
| `F` / `X` | Select the previous or next row. On Key Info and Card, these scroll. |
| `R` | Refresh the list, retry a probe or card read, or restart a hybrid session. |
| `Fn+H` | Open or close keyboard help. `ESC` closes it. |

Other pages replace the icon bar with the shortcuts for that page. Scan uses `ESC` to cancel. Hybrid uses `Enter` to proxy `getInfo`. On Key Info, `S` starts set or change PIN.

### Adding a Screen

1. Add a new page enum value in `src/model/base_model.h`.
2. Add the page transition/state logic in `BaseModel` and `BaseViewModel`.
3. Create a screen under `src/view/screens/` deriving from `BaseScreen`.
4. Extend `ScreenManager` to load the new screen when the page subject changes.
5. Update `NavBar` icons and callbacks as needed.

### Adding a Widget

1. Derive from `BaseWidgets`.
2. Implement `build()` and create LVGL objects under `parent_`.
3. Use `reactive::bind_*` helpers for text, style, state, or event bindings.
4. Keep LVGL observer lifetimes object-bound whenever possible with `lv_subject_add_observer_obj` or `reactive::observe_obj`.

### Fonts and Assets

Device builds use Noto Sans CJK Medium for the default bold text and Noto Sans CJK Regular for regular-weight text. They are loaded through FreeType from:

```text
/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc
/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc
```

When either system font is unavailable, the UI falls back to LVGL's built-in Montserrat fonts. Desktop builds always use the fallback fonts. Runtime icon and other asset fonts remain under:

```text
assets/fonts/
/usr/share/<APP_NAME>/fonts/
```

You can also provide an asset root at configure time:

```shell
cmake --preset darwin-arm64 -DAPP_ASSETS_ROOT=/path/to/assets
```


## Debian Package

Debian packages are produced with CPack and written to `dist/`. The package file name follows:

```text
<AppName>_<Version>_<Revision>_arm64.deb
```

Default example:

```text
dist/Fido CaBLE_0.5.0_rev1_arm64.deb
```

The Debian package name is `fido-cable`. It replaces the earlier `fido-scanner` package. The CMake project, executable, config, and share directory are also `fido-cable`.

Package layout:

| Path | Content |
| --- | --- |
| `/usr/bin/fido-cable` | Application executable. |
| `/etc/fido-cable.conf` | System-default settings: startup theme and highlight accent. |
| `/usr/share/fido-cable/` | Runtime assets: fonts, images, audio, and the caBLE helper. |
| `/usr/share/fido-cable/cable-auth/main.py` | Live caBLE helper: BLE advertisement, tunnel, and USB CTAP. |
| `/usr/share/APPLaunch/applications/fido-cable.desktop` | APPLaunch launcher entry. |
| `/usr/share/APPLaunch/share/images/fido-cable.png` | APPLaunch launcher icon. |
| `/usr/share/APPLaunch/share/images/fido-cable_80.png` | APPLaunch 80 px icon. |
| `/usr/share/APPLaunch/share/images/fido-cable_100.png` | APPLaunch 100 px icon. |
| `/usr/share/doc/fido-cable/` | README and third-party asset license notes. |

Build and package:

```shell
cmake --preset cp0-cross
cmake --build --preset cp0-cross-rel
cpack --preset cp0-cross-deb
```

Or run the full configure, release build, and package flow with one workflow preset:

```shell
cmake --workflow --preset cp0-cross-package
```

> [!NOTE]
> Use Debian based Linux host with CPack generator 
> as other OS may not resolve the dependencies correctly
> no full dpkg, dpkg-shlibdeps, objdump and readelf support

# Contributing

If you have better framework designs on Embedded Linux or build system practice, feel free to let us know.

# License

Project released under MIT license. More license information can be found in assets folder. 
