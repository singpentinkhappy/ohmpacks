#!/bin/bash
# Signs a Windows .exe with the code signing certificate CI loaded from the
# repository secrets (WINDOWS_CERT_FILE + WINDOWS_CERT_PASS). Without a
# certificate it does nothing, and Windows SmartScreen shows "More info > Run anyway".
set -euo pipefail
exe="$1"
if [ -z "${WINDOWS_CERT_FILE:-}" ]; then
  echo "Not signing $exe (no certificate configured)"
  exit 0
fi
signtool=$(ls "/c/Program Files (x86)/Windows Kits/10/bin/"*/x64/signtool.exe | sort -V | tail -1)
MSYS_NO_PATHCONV=1 "$signtool" sign /f "$(cygpath -w "$WINDOWS_CERT_FILE")" /p "$WINDOWS_CERT_PASS" \
  /fd sha256 /tr http://timestamp.digicert.com /td sha256 /d OHMPACKS "$(cygpath -w "$exe")"
MSYS_NO_PATHCONV=1 "$signtool" verify /pa "$(cygpath -w "$exe")"
