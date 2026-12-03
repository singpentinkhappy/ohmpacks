# Signing the apps

CI signs the installers only when the matching repository secrets exist
(GitHub: Settings > Secrets and variables > Actions > New repository secret).
Without them every build still works, just unsigned.

## macOS: Developer ID + notarization (no "unidentified developer" warning)

Needs a paid Apple Developer account.

| Secret | What to put in it |
| --- | --- |
| `MACOS_CERT_P12_B64` | Your "Developer ID Application" certificate exported from Keychain Access as .p12, then `base64 -i cert.p12` |
| `MACOS_CERT_PASS` | The password you gave the .p12 export |
| `APPLE_ID` | The Apple ID email of the developer account |
| `APPLE_TEAM_ID` | The 10-character Team ID (developer.apple.com > Membership) |
| `APPLE_APP_PASSWORD` | An app-specific password from appleid.apple.com > Sign-In and Security |

The app is signed with the hardened runtime (`installer/macos/OHMPACKS.entitlements`
keeps the microphone working), notarized, and the ticket is stapled to both the
app and the disk image. With only the first two secrets the app is signed but not
notarized.

## Windows: code signing (fewer SmartScreen warnings)

| Secret | What to put in it |
| --- | --- |
| `WINDOWS_CERT_PFX_B64` | A code signing certificate as .pfx, then `base64 -w0 cert.pfx` |
| `WINDOWS_CERT_PASS` | The .pfx password |

Both `OHMPACKS.exe` and `OHMPACKS-windows-setup.exe` are signed and timestamped.
An EV certificate removes the SmartScreen prompt at once; a standard one builds
reputation over the first downloads.

## Android: one signing key for every build

| Secret | What to put in it |
| --- | --- |
| `ANDROID_KEYSTORE_B64` | A keystore with a key named `ohmpacks`, then `base64 -w0 ohmpacks.keystore` |
| `ANDROID_KEYSTORE_PASS` | The keystore and key password |

Create one with
`keytool -genkeypair -keystore ohmpacks.keystore -alias ohmpacks -keyalg RSA -keysize 2048 -validity 10000`
and keep a backup: Android only installs an update signed with the same key.
Without it each build gets a one-off key, so the old app must be uninstalled first.

## iPhone and iPad

The `.ipa` is unsigned. App Store or TestFlight distribution needs an Apple
Developer account, a distribution certificate and a provisioning profile; until
then install it with AltStore or Sideloadly.

## Update check

The app asks `api.github.com/repos/singpentinkhappy/ohmpacks/releases/latest` at
most once a day (File > Check for Updates Automatically turns it off) and offers
the installer for the running platform when a newer `v*` release is published.
