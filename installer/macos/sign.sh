#!/bin/bash
# Signs (and, with Apple credentials, notarizes) a macOS app bundle or disk image.
#
#   installer/macos/sign.sh path/to/OHMPACKS.app
#   installer/macos/sign.sh path/to/OHMPACKS-macos.dmg
#
# With MACOS_SIGN_IDENTITY set (a "Developer ID Application: ..." certificate in the
# keychain) the item gets a real signature with the hardened runtime. With
# APPLE_ID, APPLE_TEAM_ID and APPLE_APP_PASSWORD also set, it is sent to Apple's
# notary service and the ticket is stapled, so Gatekeeper opens it without warnings.
# Without them the app gets an ad-hoc signature (opens with right-click > Open).
set -euo pipefail
item="$1"
here="$(cd "$(dirname "$0")" && pwd)"

if [ -z "${MACOS_SIGN_IDENTITY:-}" ]; then
  if [[ "$item" == *.app ]]; then
    codesign --force --deep -s - "$item"
    echo "Ad-hoc signed $item (no Developer ID certificate configured)"
  fi
  exit 0
fi

if [[ "$item" == *.app ]]; then
  codesign --force --deep --timestamp --options runtime \
    --entitlements "$here/OHMPACKS.entitlements" -s "$MACOS_SIGN_IDENTITY" "$item"
else
  codesign --force --timestamp -s "$MACOS_SIGN_IDENTITY" "$item"
fi
codesign --verify --strict --verbose=2 "$item"

if [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
  upload="$item"
  if [[ "$item" == *.app ]]; then
    upload="$(mktemp -d)/OHMPACKS-notarize.zip"
    ditto -c -k --keepParent "$item" "$upload"
  fi
  xcrun notarytool submit "$upload" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
    --password "$APPLE_APP_PASSWORD" --wait --timeout 30m
  xcrun stapler staple "$item"
  spctl --assess --type "$([[ "$item" == *.app ]] && echo execute || echo open)" \
    $([[ "$item" == *.app ]] || echo "--context context:primary-signature") -vv "$item"
else
  echo "Signed $item; not notarized (APPLE_ID, APPLE_TEAM_ID or APPLE_APP_PASSWORD missing)"
fi
