#!/bin/bash
# Signs (and, with Apple credentials, notarizes and staples) a macOS app bundle or disk image.
#
#   installer/macos/sign.sh path/to/OHMPACKS.app
#   installer/macos/sign.sh path/to/OHMPACKS-macos.dmg
#
# Signing: with MACOS_SIGN_IDENTITY set (a "Developer ID Application: ..." certificate
# in the keychain) the item gets a real signature with the hardened runtime and a
# secure timestamp. Without it an app gets an ad-hoc signature (it then opens with
# right-click > Open the first time) and a disk image is left unsigned.
#
# Notarization: after a real signature the item is sent to Apple's notary service and
# the ticket is stapled, so Gatekeeper opens it with no warning, even offline. Either
#   APPLE_ID + APPLE_TEAM_ID + APPLE_APP_PASSWORD (app-specific password), or
#   APPLE_API_KEY_P8_B64 + APPLE_API_KEY_ID + APPLE_API_ISSUER_ID (App Store Connect API key)
# must be set. OHM_NOTARIZE=0 skips it (CI does that for pull requests).
# A rejected submission prints Apple's log and fails, so a broken build is never shipped.
set -euo pipefail
item="${1%/}"
here="$(cd "$(dirname "$0")" && pwd)"

note() { echo "$*"; [ -n "${GITHUB_STEP_SUMMARY:-}" ] && echo "- $*" >> "$GITHUB_STEP_SUMMARY"; return 0; }
warn() { if [ -n "${GITHUB_ACTIONS:-}" ]; then echo "::warning::$*"; else echo "warning: $*" >&2; fi; }

# ---------------------------------------------------------------- signing
if [ -z "${MACOS_SIGN_IDENTITY:-}" ]; then
  if [[ "$item" == *.app ]]; then
    codesign --force --deep -s - "$item"
    note "$(basename "$item"): ad-hoc signed (no Developer ID certificate configured)"
  else
    note "$(basename "$item"): unsigned (no Developer ID certificate configured)"
  fi
  exit 0
fi

if [[ "$item" == *.app ]]; then
  # Inside out, as Apple asks: every nested library and helper first, then the bundle.
  # (--deep alone does not apply the hardened runtime to nested code reliably.)
  while IFS= read -r -d '' nested; do
    if file -b "$nested" | grep -q 'Mach-O'; then
      codesign --force --timestamp --options runtime -s "$MACOS_SIGN_IDENTITY" "$nested"
    fi
  done < <(find "$item/Contents/Frameworks" "$item/Contents/PlugIns" "$item/Contents/Helpers" \
             -type f \( -name '*.dylib' -o -name '*.so' -o -perm -u+x \) -print0 2>/dev/null || true)
  while IFS= read -r -d '' bundle; do
    codesign --force --timestamp --options runtime -s "$MACOS_SIGN_IDENTITY" "$bundle"
  done < <(find "$item/Contents" -depth -mindepth 2 \
             \( -name '*.framework' -o -name '*.bundle' -o -name '*.app' -o -name '*.appex' \) -print0 2>/dev/null || true)
  codesign --force --timestamp --options runtime \
    --entitlements "$here/OHMPACKS.entitlements" -s "$MACOS_SIGN_IDENTITY" "$item"
  codesign --verify --deep --strict --verbose=2 "$item"
else
  codesign --force --timestamp -s "$MACOS_SIGN_IDENTITY" "$item"
  codesign --verify --strict --verbose=2 "$item"
fi

# ---------------------------------------------------------------- notarization
if [ "${OHM_NOTARIZE:-1}" = 0 ]; then
  note "$(basename "$item"): signed with Developer ID; notarization skipped for this build"
  exit 0
fi

auth=()
if [ -n "${APPLE_API_KEY_P8_B64:-}" ] && [ -n "${APPLE_API_KEY_ID:-}" ] && [ -n "${APPLE_API_ISSUER_ID:-}" ]; then
  keyfile="${RUNNER_TEMP:-$(mktemp -d)}/AuthKey_${APPLE_API_KEY_ID}.p8"
  echo "$APPLE_API_KEY_P8_B64" | base64 --decode > "$keyfile"
  auth=(--key "$keyfile" --key-id "$APPLE_API_KEY_ID" --issuer "$APPLE_API_ISSUER_ID")
elif [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
  auth=(--apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD")
else
  if [ -n "${APPLE_ID:-}${APPLE_TEAM_ID:-}${APPLE_APP_PASSWORD:-}${APPLE_API_KEY_ID:-}" ]; then
    warn "Apple notarization secrets are incomplete: need APPLE_ID, APPLE_TEAM_ID and APPLE_APP_PASSWORD (or the three APPLE_API_* secrets)"
  fi
  note "$(basename "$item"): signed with Developer ID but NOT notarized (Apple notarization secrets missing)"
  exit 0
fi

upload="$item"
if [[ "$item" == *.app ]]; then
  upload="$(mktemp -d)/$(basename "$item" .app)-notarize.zip"
  ditto -c -k --keepParent "$item" "$upload"
fi

work="$(mktemp -d)"
id=""
for attempt in 1 2 3; do
  if xcrun notarytool submit "$upload" "${auth[@]}" --wait --timeout 45m \
       --output-format json > "$work/submit.json" 2> "$work/submit.err"; then :; fi
  cat "$work/submit.err" >&2 || true
  id=$(plutil -extract id raw -o - "$work/submit.json" 2>/dev/null || true)
  [ -n "$id" ] && break
  echo "Upload to the notary service failed (attempt $attempt); retrying in 30 s"
  sleep 30
done
[ -n "$id" ] || { echo "Could not submit $item for notarization"; cat "$work/submit.json" || true; exit 1; }

status=$(plutil -extract status raw -o - "$work/submit.json" 2>/dev/null || echo unknown)
echo "Notarization $id: $status"
if [ "$status" != "Accepted" ]; then
  echo "Apple's notarization log:"
  xcrun notarytool log "$id" "${auth[@]}" || true
  echo "::error::Notarization of $(basename "$item") was $status (submission $id)"
  exit 1
fi

# Stapling can briefly fail while the ticket propagates through Apple's CDN.
for attempt in 1 2 3 4 5; do
  xcrun stapler staple "$item" && break
  [ "$attempt" = 5 ] && exit 1
  sleep 20
done
xcrun stapler validate "$item"
if [[ "$item" == *.app ]]; then
  spctl --assess --type execute -vv "$item"
else
  spctl --assess --type open --context context:primary-signature -vv "$item"
fi
note "$(basename "$item"): signed with Developer ID, notarized and stapled (submission $id)"
