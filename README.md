# Fido CaBLE

Fido CaBLE turns a Cardputer Zero into the authenticator side of a hybrid passkey login. Plug in a USB FIDO key or present an NFC FIDO card, scan the browser `FIDO:/` QR code, and the app proxies CTAP2 to that key. PC/SC smart-card readers and the Cap CC1101 ST25R NFC reader are part of the same Keys screen.

Source: [https://github.com/tototo31/fido-cable](https://github.com/tototo31/fido-cable)

## What it does

1. Lists FIDO USB keys from `/dev/hidraw*` (usage page `0xF1D0`) and can run CTAPHID `getInfo`.
2. Scans a browser hybrid QR code with the Cardputer camera.
3. Starts a caBLE/PXP session and proxies CTAP2 CBOR to the selected key.
4. Lists PC/SC readers and cards through `pcscd`. Key `5` opens the reader list. A present or mute card also appears as a row on the Keys list.
5. Speaks CTAP over PC/SC to a present card that answers the FIDO applet. That card is a key on the Keys list.
6. Speaks CTAP to a present FIDO card on the Cap CC1101 ST25R reader. That card is a key on the Keys list.

The live caBLE path is the packaged Python helper at `/usr/share/fido-cable/cable-auth/main.py`. It handles BLE advertisement, the tunnel, USB CTAP, CTAP over PC/SC, and CTAP through the ST25R cap proxy. A PIN is requested only when the CTAP request asks for user verification.

## Requirements

Device package `fido-cable` depends on:

- USB host and a FIDO hidraw key, a PC/SC reader with an NFC FIDO card, or a FIDO card on the Cap CC1101 ST25R reader
- Camera, `libcamera0.8`, and `libzbar0t64`
- Bluetooth (`bluez`) and the Python caBLE helper dependencies
- PC/SC: `libpcsclite1`, `pcscd`, and `libccid`
- Cap NFC: `libgpiod3`, `/dev/spidev0.2`, and the `spi0-spidev2-gpio22-overlay` overlay

PC/SC is required. Installing the package pulls in `pcscd` and `libccid`. Key `5` opens the reader list. If the daemon is stopped, that list reports `PC/SC daemon down`.

A present PC/SC card that answers the FIDO applet is a key on the Keys list. Key `8` opens Key Info and `getInfo`. PIN set and change work. A hybrid session can use that card if it stays in the reader field. A present non-FIDO card still opens the Card screen with ATR and protocol.

A present FIDO card on the ST25R cap is also a key on the Keys list. Key `8` opens Key Info and `getInfo`. PIN set and change work. A hybrid session can use that card if it stays on the cap. A non-FIDO tag on the cap is not added as a reader. When the ST25R SPI reader is detected and ready, Keys shows `Cap NFC` on the status row. If `/dev/spidev0.2` is missing, add `dtoverlay=spi0-spidev2-gpio22-overlay` to `config.txt` and reboot. Close the official Cap-CC1101-NFC app before using the cap in Fido CaBLE.

Enable USB host (`extport_usb`) before plugging in a security key. `/dev/hidraw*` may need udev rules or membership in a group that can open hidraw.

## Use

On the Keys page, the bottom bar maps keys `4` through `8` from left to right. The line above the icons says `Fn+H Help`.

| Key | Action |
| --- | --- |
| `4` / `ESC` | Hold to exit. A short `ESC` on any other page goes back. |
| `5` | Switch between the USB key list and the PC/SC reader list. |
| `6` / `Enter` / `S` | Scan a browser QR code. |
| `7` | Tap to cycle the highlight color. Hold to switch light and dark mode. |
| `8` | Open Key Info, or read the selected card. |
| `F` / `X` | Select the previous or next row. On Key Info and Card, these scroll. |
| `R` | Refresh the list, retry a probe or card read, or restart a hybrid session. |
| `Fn+H` | Open or close keyboard help. `ESC` closes it. |

Screens:

- **Keys**: USB hidraw FIDO keys, a present PC/SC card that answers the FIDO applet, a present ST25R cap FIDO card, and a present or mute non-FIDO PC/SC card as an extra row. When the ST25R SPI reader is detected and ready, the Keys status row shows `Cap NFC`.
- **Readers**: CCID reader list. Key `5` returns to the USB keys. Key `8` reads a card.
- **Card**: ATR and T=0 or T=1 protocol for the selected non-FIDO card.
- **Key Info**: `getInfo` for the selected USB key, PC/SC FIDO card, or ST25R cap FIDO card. `S` starts set or change PIN.
- **Scan QR**: camera preview and `FIDO:/` decode.
- **Hybrid**: caBLE session status. `Enter` proxies `getInfo`. The session asks for the key PIN only when the request requires it. An NFC FIDO card must stay in the reader field or on the ST25R cap.

A YubiKey is listed once from its USB hidraw interface. Its CCID reader stays off the Keys list while the hidraw interface is present. A separate NFC reader still appears.

### Key Info PIN

On Key Info, `S` starts set or change. If a PIN is already set, enter the current PIN, then the new PIN, then repeat the new PIN. If no PIN is set, enter the new PIN, then repeat it. Each PIN is 4 to 63 characters. `Enter` advances, backspace deletes, and `ESC` cancels. Touch the key when asked.

## Install

Build the ARM64 package, copy it to the Cardputer, then install it with `apt`. The filename contains a space, so keep the quotes:

```shell
sudo apt install --no-install-recommends "./Fido CaBLE_0.5.0_rev1_arm64.deb"
```

Replacing a copy of the same version needs `--reinstall`:

```shell
sudo apt-get install --reinstall --no-install-recommends -y "./Fido CaBLE_0.5.0_rev1_arm64.deb"
```

To confirm the runtime packages, including PC/SC:

```shell
apt-cache policy python3-fido2 python3-cbor2 python3-cryptography python3-dbus python3-gi python3-websockets bluez libcamera0.8 libzbar0t64 libpcsclite1 pcscd libccid libgpiod3
```

Or simulate the install:

```shell
sudo apt-get install --no-install-recommends -s "./Fido CaBLE_0.5.0_rev1_arm64.deb"
```

## Build

The Cardputer package is an aarch64 Debian build. The BSP at `.cache/sdk_bsp-src` is the sysroot. Device builds require `libpcsclite.so.1` in that sysroot.

```shell
sudo apt install crossbuild-essential-arm64
cmake --workflow --preset cp0-cross-package
```

That writes `dist/Fido CaBLE_0.5.0_rev1_arm64.deb`.

To copy the package after setting the device user and address:

```shell
REMOTE_USER=<user> REMOTE_HOST=<device-ip> ./deploy.sh
```

`deploy.sh` copies the `.deb`. Install it on the device with `apt` as shown above.

A Linux desktop simulator is available for UI work. It uses a mock key, emits a sample QR URI, and does not offer PC/SC or the ST25R cap:

```shell
sudo apt install -y build-essential cmake ninja-build libpng-dev libjpeg-dev libfmt-dev libsdl2-dev libfreetype-dev zlib1g-dev
cmake --preset linux-x86-64
cmake --build --preset linux-x86-64-rel
./build/linux-x86-64/Release/fido-cable
```

CMake needs 3.31 or newer.

## Package layout

| Path | Content |
| --- | --- |
| `/usr/bin/fido-cable` | Application executable. |
| `/etc/fido-cable.conf` | System-default theme and highlight accent. |
| `/usr/share/fido-cable/` | Runtime assets and the caBLE helper. |
| `/usr/share/fido-cable/cable-auth/main.py` | Live caBLE helper. |
| `/usr/share/APPLaunch/applications/fido-cable.desktop` | APPLaunch launcher entry. |

The Debian package name is `fido-cable`. It replaces the earlier `fido-scanner` package.

Theme defaults live in `config/fido-cable.conf`. Installed device builds load `/etc/fido-cable.conf`, then a user file at `$XDG_CONFIG_HOME/fido-cable/fido-cable.conf` or `~/.config/fido-cable/fido-cable.conf`.

```ini
[application]
dark_mode=no
accent=0
```

`accent` selects the highlight color: `0` green, `1` blue, `2` violet, `3` orange, `4` teal, `5` pink.

## License

Fido CaBLE is MIT. See `LICENSE`. Third-party asset notes are in `assets/fonts/LICENSE.txt`.
