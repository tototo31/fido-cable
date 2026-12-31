# Application Store Publish Record

Keep this file in the application project root. Update it when package
metadata, listing copy, assets, privacy choices, or submission status changes.

Portal: <https://dev.cardputer.cc/#/upload>

## Package

- Debian package path: `dist/Fido CaBLE_0.5.0_rev1_arm64.deb`
- Package: `fido-cable`
- Version: `0.5.0`
- Architecture: `arm64`
- Maintainer: `tototo31 <3696325+tototo31@users.noreply.github.com>`
- Replaces: `fido-scanner`
- APPLaunch desktop path: `/usr/share/APPLaunch/applications/fido-cable.desktop`
- Executable path: `/usr/bin/fido-cable`
- Config path: `/etc/fido-cable.conf`
- Share directory: `/usr/share/fido-cable/`

## Source and Ownership

- Public source repository: https://github.com/tototo31/fido-cable
- Expected GitHub uploader/owner: tototo31
- Hide uploader email: `true`

## Listing

- Application name: `Fido CaBLE`
- One-line summary (maximum 80 characters): `Hybrid passkey QR scanner for USB keys and NFC FIDO cards`
- Description: `Turns Cardputer Zero into the authenticator side of a hybrid passkey login. Scan the browser QR with the camera, then proxy CTAP2 to a USB FIDO key or an NFC FIDO card over PC/SC. A PIN is requested only when the login asks for user verification.`
- Categories (maximum 6): `Hardware & IoT`, `Security`
- Share code: `FIDO`

## Assets

- 256 x 256 source icon: `assets/images/fido-cable.png`
- Additional source icons: `assets/images/fido-cable_80.png`, `assets/images/fido-cable_100.png`
- Icon packaged in `.deb`: `share/images/fido-cable.png`
- Screenshot 1 (320 x 170): `screenshot/01-keys.png` — FIDO Keys, 1 key(s), ACS AFD FIDO 072FB308, Fn+H Help
- Screenshot 2 (320 x 170): `screenshot/02-scan-qr.png` — Scan QR camera view
- Screenshot 3 (320 x 170): `screenshot/03-hybrid-pin.png` — Hybrid Register, Enter key PIN
- Screenshot 4 (320 x 170): `screenshot/04-key-info.png` — Key Info, getInfo OK, S PIN
- Optional screenshot 5 (portal supports up to 6): unused
- Optional screenshot 6 (portal supports up to 6): unused

`app-builder.json` lists the four device captures above. Older Template Hello World and simulator images remain in `screenshot/` and are not used by the store listing.

## Preflight

- [x] `.deb` exists and can be parsed.
- [x] Control fields contain Package, Version, Architecture, and Maintainer.
- [x] Architecture is appropriate for the package (`arm64` for native binaries).
- [x] APPLaunch `.desktop`, executable, and PNG icon exist inside the package.
- [x] Package name ownership and update version are valid.
- [x] Listing copy and categories have been reviewed.
- [x] Four clean 320 x 170 baseline screenshots exist.
- [x] No credentials, tokens, or private server details are embedded.
- [x] The user explicitly approved external submission.

## Submission Result

- Status: `submitted`
- Submitted at: `2026-12-31 16:11:09 -0600`
- Portal message: `Submitted, the server is doing final verification; after passing, a release PR will be automatically generated.`
- Actions URL: https://github.com/CardputerZero/packages/actions/runs/53046435141
- Tracking or pull-request URL: https://github.com/CardputerZero/packages/pull/2165

Process Web Submission completed successfully. This is the first release of `fido-cable`, so the packages PR stays open until a real-device demo video is posted in the PR comments and a maintainer merges it. Validate Package PR is awaiting maintainer approval: https://github.com/CardputerZero/packages/actions/runs/53046474612
