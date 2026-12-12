# Signing the apps

CI signs the installers only when the matching repository secrets exist
(GitHub: Settings > Secrets and variables > Actions > New repository secret).
Without them every build still works, just unsigned.

## macOS: Developer ID + notarization (no "unidentified developer" warning)

Needs a paid Apple Developer account (99 USD a year).

Required for signing:

| Secret | What to put in it |
| --- | --- |
| `MACOS_CERT_P12_B64` | Your "Developer ID Application" certificate (developer.apple.com > Certificates > +), exported from Keychain Access together with its private key as .p12, then `base64 -i cert.p12 \| pbcopy` |
| `MACOS_CERT_PASS` | The password you gave the .p12 export |

Then, for notarization, **one** of these two sets:

Option A, Apple ID (simplest):

| Secret | What to put in it |
| --- | --- |
| `APPLE_ID` | The Apple ID email of the developer account |
| `APPLE_TEAM_ID` | The 10-character Team ID (developer.apple.com > Account > Membership details) |
| `APPLE_APP_PASSWORD` | An app-specific password from account.apple.com > Sign-In and Security > App-Specific Passwords (not your normal password) |

Option B, App Store Connect API key (no Apple ID password, survives password changes):

| Secret | What to put in it |
| --- | --- |
| `APPLE_API_KEY_P8_B64` | appstoreconnect.apple.com > Users and Access > Integrations > App Store Connect API > + (role Developer), download `AuthKey_XXXX.p8` once, then `base64 -i AuthKey_XXXX.p8 \| pbcopy` |
| `APPLE_API_KEY_ID` | The key's Key ID shown in that list |
| `APPLE_API_ISSUER_ID` | The Issuer ID shown above the list |

If both are set, the API key is used.

What CI does (`installer/macos/sign.sh`):

1. Signs the library in `Contents/Frameworks` (LAME), then the app, with the
   hardened runtime and a secure timestamp. `installer/macos/OHMPACKS.entitlements`
   keeps the microphone working under the hardened runtime.
2. Sends the app to Apple's notary service, waits for the verdict, staples the
   ticket to the app, and checks it with `spctl` (the zip download).
3. Builds the disk image from the stapled app, signs it, notarizes it, staples it,
   then mounts it and runs the app's self-test from it.
4. If Apple rejects a submission, Apple's log is printed and the build fails, so a
   release never ships an app that macOS would block.
5. The run's summary page says, for each file, whether it was ad-hoc signed,
   signed, or signed + notarized + stapled.

Pull request builds are signed but not notarized (about ten minutes saved per run);
builds of `main`, `v*` tags and manual runs (Actions > Build > Run workflow) are
notarized. A manual run is the way to test the secrets before tagging a release.

Without any of these secrets nothing fails: the app gets an ad-hoc signature and
opens after right-click > Open (or System Settings > Privacy & Security > Open Anyway)
the first time. With only the certificate secrets the app is signed but not notarized,
which macOS still warns about.

The in-app updater (File > Check for Updates) only installs a new `OHMPACKS.app`
whose signature verifies, so keep signing on once it is on.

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

## iPhone and iPad: App Store and TestFlight

The `.ipa` on the release page stays unsigned (for AltStore or Sideloadly). With
these secrets CI also signs the app for the App Store (`installer/ios/appstore.sh`),
and on `v*` tags and manual runs uploads it to App Store Connect, where it shows up
in TestFlight after Apple's processing (about 15 to 30 minutes):

| Secret | What to put in it |
| --- | --- |
| `IOS_DIST_CERT_P12_B64` | developer.apple.com > Certificates > + > **Apple Distribution**, exported from Keychain Access with its private key as .p12, then `base64 -i dist.p12 \| pbcopy` |
| `IOS_DIST_CERT_PASS` | The .p12 password |
| `IOS_PROFILE_B64` | developer.apple.com > Profiles > + > **App Store Connect**, App ID `com.ohmpacks.studio`, that certificate; download it, then `base64 -i OHMPACKS.mobileprovision \| pbcopy` |
| `APPLE_API_KEY_P8_B64`, `APPLE_API_KEY_ID`, `APPLE_API_ISSUER_ID` | The same App Store Connect API key as for macOS notarization (role App Manager or Developer) |

Once, by hand: register the App ID `com.ohmpacks.studio` (Identifiers > +), then in
App Store Connect make the app (My Apps > + > New App, bundle ID `com.ohmpacks.studio`).
Each upload gets the run number as its build number, so builds never clash. The
app declares that it only uses standard HTTPS (`ITSAppUsesNonExemptEncryption` =
NO), so no export compliance questions come up. Screenshots, the description, the
privacy answers (no data collected) and the review submission stay in App Store
Connect.

## Android: Google Play

On `v*` tags and manual runs CI also builds the Play bundle (`OHMPACKS-android.aab`,
signed with the `ANDROID_KEYSTORE_*` key above as the upload key, targeting API 36 as
Play requires since August 2026). With one more secret it is uploaded to the
**internal testing** track as a draft release:

| Secret | What to put in it |
| --- | --- |
| `PLAY_SERVICE_ACCOUNT_JSON` | Google Cloud console > IAM > Service accounts > + > Keys > Add key > JSON; paste the whole file. Then Play Console > Users and permissions > Invite new users > that account's email, with "Release apps to testing tracks" for OHMPACKS |

Once, by hand: create the app in the Play Console (package `com.ohmpacks.studio`),
turn on Play App Signing, and upload the first `.aab` yourself (Play takes API
uploads only after that; the bundle is in the run's artifacts as
`OHMPACKS-android-play`). From then on each tag lands in Internal testing as a
draft; review it there and roll it out or promote it to production.

The `ANDROID_KEYSTORE_*` secrets are required for Play: a bundle signed with a
one-off key is never uploaded.

## Update check

The app asks `api.github.com/repos/singpentinkhappy/ohmpacks/releases/latest` at
most once a day (File > Check for Updates Automatically turns it off) and offers
the installer for the running platform when a newer `v*` release is published.
