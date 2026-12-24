#!/bin/bash
# Makes the delta update from the previous release to this one, next to the
# full installer in dist/ (see core/include/ohm/Delta.h). Runs on v* tags, and as
# a check on pull requests that raise the version in CMakeLists.txt.
#   installer/delta/make-delta.sh <windows|macos|linux> <path to ohm_delta> <new install>
# <new install>: the installed folder (Windows), the new disk image (macOS) or the AppImage (Linux).
# Needs GH_TOKEN and GITHUB_REPOSITORY. Without an earlier release there is nothing to do.
set -euo pipefail
platform="$1"; tool="$2"; new="$3"
case "${GITHUB_REF:-}" in
  refs/tags/v*) tag="$GITHUB_REF_NAME" ;;
  *) tag="v$(grep -oE 'project\(OHMPACKS VERSION [0-9.]+' CMakeLists.txt | grep -oE '[0-9.]+$')"
     if gh api "repos/$GITHUB_REPOSITORY/releases/tags/$tag" > /dev/null 2>&1; then
       echo "$tag is already released: nothing to check."; exit 0
     fi ;;
esac
to="${tag#v}"
work="${RUNNER_TEMP:-/tmp}/ohm-delta"
rm -rf "$work"; mkdir -p "$work"

# The newest published release before this tag.
prev=$(gh api "repos/$GITHUB_REPOSITORY/releases?per_page=30" \
  --jq "[.[] | select(.draft == false and .prerelease == false and .tag_name != \"$tag\")][0].tag_name // empty")
if [ -z "$prev" ]; then echo "No earlier release: no delta update."; exit 0; fi
from="${prev#v}"
case "$platform" in
  windows) asset=OHMPACKS-windows-setup.exe ;;
  macos)   asset=OHMPACKS-macos.dmg ;;
  linux)   asset=OHMPACKS-linux-x86_64.AppImage ;;
  *) echo "unknown platform $platform"; exit 1 ;;
esac
if ! gh release download "$prev" --repo "$GITHUB_REPOSITORY" --pattern "$asset" --dir "$work"; then
  echo "$prev has no $asset: no delta update."; exit 0
fi

case "$platform" in
  windows)
    old="$work/old-install"
    MSYS_NO_PATHCONV=1 "$work/$asset" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER "/DIR=$(cygpath -w "$old")"
    ;;
  macos)
    # The apps exactly as people copy them out of the disk images.
    unpack() {
      local dmg="$1" dest="$2" mnt=""
      for i in 1 2 3 4 5; do
        mnt=$(hdiutil attach -nobrowse -readonly "$dmg" | grep -o '/Volumes/.*' | head -1) && break
        sleep 5
      done
      mkdir -p "$(dirname "$dest")"
      ditto "$mnt/OHMPACKS.app" "$dest"
      hdiutil detach "$mnt" -quiet
    }
    old="$work/old/OHMPACKS.app"
    unpack "$work/$asset" "$old"
    unpack "$new" "$work/new/OHMPACKS.app"
    new="$work/new/OHMPACKS.app"
    ;;
  linux)
    old="$work/$asset"
    ;;
esac

out="dist/OHMPACKS-$platform-update-from-$from.ohmdelta"
"$tool" make "$old" "$new" "$out" "$from" "$to" "$platform"
# Check it: build the new version from the old one and compare.
"$tool" apply "$old" "$out" "$work/check"
diff <("$tool" tree "$new") <("$tool" tree "$work/check")
echo "Delta update from $from: $(du -h "$out" | cut -f1) (full installer: $(du -h dist/"$asset" | cut -f1))"
