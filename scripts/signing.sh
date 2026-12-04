#!/bin/bash
# Felles signering og notarisering for build.sh og installasjonsskriptene (source denne fila).
#
# Identiteter (Developer ID fra Apple Developer Program, team FHP3W28FT6):
#   SBAUDIO_APP_IDENTITY        «Developer ID Application: …» – plugins og installasjonsappen
#   SBAUDIO_INSTALLER_IDENTITY  «Developer ID Installer: …»   – .pkg
# Uten variablene brukes identitetene i nøkkelringen hvis de finnes, ellers ad-hoc («-»)
# for plugins/appen og usignert .pkg.
#
# Notarisering (SBAUDIO_NOTARIZE=1, satt av GitHub ved release-tagger):
#   lokalt:  nøkkelringprofilen «SLOWHAND» (xcrun notarytool store-credentials SLOWHAND …)
#   GitHub:  APPLE_ID, APPLE_TEAM_ID og APPLE_APP_PASSWORD (hemmeligheter i repoet)

sbaudio_find_identity() { # <«Developer ID Application»|«Developer ID Installer»>
  security find-identity -v ${2:+-p "$2"} 2>/dev/null | sed -n "s/.*\"\($1: .*\)\"/\1/p" | head -1
}

if [ -z "${SBAUDIO_APP_IDENTITY:-}" ]; then
  SBAUDIO_APP_IDENTITY="$(sbaudio_find_identity "Developer ID Application" codesigning)"
  SBAUDIO_APP_IDENTITY="${SBAUDIO_APP_IDENTITY:--}"
fi
if [ -z "${SBAUDIO_INSTALLER_IDENTITY:-}" ]; then
  SBAUDIO_INSTALLER_IDENTITY="$(sbaudio_find_identity "Developer ID Installer")"
fi
export SBAUDIO_APP_IDENTITY SBAUDIO_INSTALLER_IDENTITY

# Signerer en plugin-bundle eller app. Developer ID: hardened runtime + tidsstempel (kreves av notarisering).
sbaudio_sign() { # <bundle> [--deep]
  local target="$1"; shift
  if [ "$SBAUDIO_APP_IDENTITY" = "-" ]; then
    codesign --force "$@" -s - "$target"
  else
    codesign --force "$@" --options runtime --timestamp -s "$SBAUDIO_APP_IDENTITY" "$target"
  fi
}

sbaudio_notary_args() {
  if [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
    NOTARY_ARGS=(--apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD")
  else
    NOTARY_ARGS=(--keychain-profile "${SBAUDIO_NOTARY_PROFILE:-SLOWHAND}")
  fi
}

# Sender en .dmg/.pkg til Apple, venter på svar og stifter godkjenningen på fila.
# Gjør ingenting uten SBAUDIO_NOTARIZE=1. Avvisning stopper skriptet, med Apples logg.
sbaudio_notarize() { # <fil>
  [ "${SBAUDIO_NOTARIZE:-0}" = 1 ] || return 0
  local file="$1" out id status
  [ "$SBAUDIO_APP_IDENTITY" != "-" ] || { echo "Notarisering krever en Developer ID-identitet."; return 1; }
  sbaudio_notary_args
  echo "--- Notariserer $(basename "$file") (kan ta noen minutter) ---"
  out=$(xcrun notarytool submit "$file" "${NOTARY_ARGS[@]}" --wait --timeout 2h --output-format plist) || true
  id=$(plutil -extract id raw -o - - <<< "$out" 2>/dev/null || true)
  status=$(plutil -extract status raw -o - - <<< "$out" 2>/dev/null || true)
  if [ "$status" != "Accepted" ]; then
    echo "Notarisering feilet for $file (status: ${status:-ukjent})"
    echo "$out"
    [ -n "$id" ] && xcrun notarytool log "$id" "${NOTARY_ARGS[@]}" || true
    return 1
  fi
  xcrun stapler staple "$file"
  echo "Notarisert og stiftet: $file"
}
