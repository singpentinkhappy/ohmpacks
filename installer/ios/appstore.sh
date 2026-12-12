#!/bin/bash
# Signs the iPhone/iPad app for the App Store and, when asked, uploads it to
# App Store Connect (it then shows up in TestFlight). Does nothing without the
# secrets (see docs/signing.md):
#   IOS_DIST_CERT_P12_B64, IOS_DIST_CERT_PASS   "Apple Distribution" certificate + key (.p12)
#   IOS_PROFILE_B64                             App Store provisioning profile for com.ohmpacks.studio
#   APPLE_API_KEY_P8_B64, APPLE_API_KEY_ID, APPLE_API_ISSUER_ID   for the upload
# Usage: installer/ios/appstore.sh <OHMPACKS.app> <out.ipa> <build number> <upload: 0|1>
set -euo pipefail
app="$1"; out="$2"; build="$3"; upload="$4"
if [ -z "${IOS_DIST_CERT_P12_B64:-}" ] || [ -z "${IOS_DIST_CERT_PASS:-}" ] || [ -z "${IOS_PROFILE_B64:-}" ]; then
  echo "No App Store signing secrets: the .ipa stays unsigned."
  echo "- iPhone/iPad: unsigned (no App Store secrets)" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  exit 0
fi
work="${RUNNER_TEMP:-/tmp}/ohm-appstore"
rm -rf "$work"; mkdir -p "$work/Payload"

# A keychain of its own for the certificate.
keychain="$work/signing.keychain-db"; kpass=$(openssl rand -hex 16)
security create-keychain -p "$kpass" "$keychain"
security set-keychain-settings -lut 3600 "$keychain"
security unlock-keychain -p "$kpass" "$keychain"
echo "$IOS_DIST_CERT_P12_B64" | base64 --decode > "$work/dist.p12"
security import "$work/dist.p12" -k "$keychain" -P "$IOS_DIST_CERT_PASS" -T /usr/bin/codesign -T /usr/bin/security
security set-key-partition-list -S apple-tool:,apple: -s -k "$kpass" "$keychain" > /dev/null
security list-keychains -d user -s "$keychain" $(security list-keychains -d user | tr -d '"')
identity=$(security find-identity -v -p codesigning "$keychain" | grep -oE '"(Apple|iPhone) Distribution[^"]*"' | head -1 | tr -d '"')
[ -n "$identity" ] || { echo "The .p12 holds no Apple Distribution certificate."; exit 1; }

# The profile, and the entitlements it grants.
echo "$IOS_PROFILE_B64" | base64 --decode > "$work/profile.mobileprovision"
security cms -D -i "$work/profile.mobileprovision" > "$work/profile.plist"
/usr/libexec/PlistBuddy -x -c 'Print :Entitlements' "$work/profile.plist" > "$work/entitlements.plist"
appid=$(/usr/libexec/PlistBuddy -c 'Print :Entitlements:application-identifier' "$work/profile.plist")
case "$appid" in *.com.ohmpacks.studio) ;; *) echo "The profile is for $appid, not com.ohmpacks.studio."; exit 1 ;; esac
if /usr/libexec/PlistBuddy -c 'Print :ProvisionedDevices' "$work/profile.plist" > /dev/null 2>&1; then
  echo "The profile lists devices: use an App Store profile (Distribution > App Store Connect)."; exit 1
fi

# Sign a copy: the build number App Store Connect needs to be new for each upload.
ditto "$app" "$work/Payload/OHMPACKS.app"
a="$work/Payload/OHMPACKS.app"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $build" "$a/Info.plist"
cp "$work/profile.mobileprovision" "$a/embedded.mobileprovision"
find "$a" -name '*.framework' -maxdepth 2 -print0 | while IFS= read -r -d '' fw; do
  codesign --force --timestamp --sign "$identity" --keychain "$keychain" "$fw"
done
codesign --force --timestamp --sign "$identity" --keychain "$keychain" --entitlements "$work/entitlements.plist" "$a"
codesign --verify --deep --strict "$a"
(cd "$work" && zip -qry ipa.zip Payload)
mkdir -p "$(dirname "$out")"; mv "$work/ipa.zip" "$out"
echo "- iPhone/iPad: signed for the App Store ($identity), build $build" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"

if [ "$upload" = 1 ]; then
  if [ -z "${APPLE_API_KEY_P8_B64:-}" ] || [ -z "${APPLE_API_KEY_ID:-}" ] || [ -z "${APPLE_API_ISSUER_ID:-}" ]; then
    echo "No App Store Connect API key: signed, not uploaded."
  else
    mkdir -p ~/.appstoreconnect/private_keys
    echo "$APPLE_API_KEY_P8_B64" | base64 --decode > ~/.appstoreconnect/private_keys/AuthKey_$APPLE_API_KEY_ID.p8
    xcrun altool --upload-app --type ios --file "$out" --apiKey "$APPLE_API_KEY_ID" --apiIssuer "$APPLE_API_ISSUER_ID"
    echo "- iPhone/iPad: uploaded to App Store Connect (TestFlight)" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  fi
fi
security delete-keychain "$keychain" || true
