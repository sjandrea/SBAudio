#!/bin/bash
# Legger Developer ID-sertifikatene og notariseringsinnloggingen inn som hemmeligheter i
# GitHub-repoet, så releaser bygget der blir signert og notarisert (se scripts/signing.sh).
# Kjøres én gang (og igjen når sertifikatene fornyes, januar 2028). Krever gh (innlogget).
#
#   scripts/setup-ci-signing.sh
#
# Spør etter Mac-passordet (macOS: lov til å eksportere nøklene) og det app-spesifikke passordet.
# Ingenting lagres på disk utenom en midlertidig .p12 som slettes igjen.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
source scripts/signing.sh

[ "$SBAUDIO_APP_IDENTITY" != "-" ] || { echo "Fant ikke «Developer ID Application» i nøkkelringen."; exit 1; }
[ -n "$SBAUDIO_INSTALLER_IDENTITY" ] || { echo "Fant ikke «Developer ID Installer» i nøkkelringen."; exit 1; }
TEAM_ID=$(echo "$SBAUDIO_APP_IDENTITY" | sed -n 's/.*(\(.*\))$/\1/p')
gh auth status >/dev/null 2>&1 || { echo "Logg inn med: gh auth login"; exit 1; }

TMP=$(mktemp -d)
trap 'rm -rf "${TMP:?}"' EXIT
P12_PASSWORD=$(openssl rand -base64 24)

# Eksporter bare de to Developer ID-identitetene (sertifikat + privatnøkkel) i en midlertidig nøkkelring.
echo "Eksporterer sertifikatene (macOS kan be om Mac-passordet ditt – trykk «Tillat»)…"
security export -k "$HOME/Library/Keychains/login.keychain-db" -t identities -f pkcs12 \
  -P "$P12_PASSWORD" -o "$TMP/all.p12"
security create-keychain -p tmp "$TMP/ci.keychain-db"
security import "$TMP/all.p12" -k "$TMP/ci.keychain-db" -P "$P12_PASSWORD" -A >/dev/null
# andre identiteter (f.eks. Apple Development) skal ikke til GitHub
security find-identity "$TMP/ci.keychain-db" | sed -n 's/^ *[0-9]*) \([0-9A-F]\{40\}\) "\(.*\)"$/\1 \2/p' |
  while read -r hash name; do
    case "$name" in "Developer ID Application: "*"($TEAM_ID)"|"Developer ID Installer: "*"($TEAM_ID)") ;;
      *) security delete-identity -Z "$hash" "$TMP/ci.keychain-db" >/dev/null ;; esac
  done
security find-identity -v "$TMP/ci.keychain-db" | grep -E "Developer ID (Application|Installer): .*\($TEAM_ID\)" >/dev/null \
  || { echo "Eksporten manglet Developer ID-identitetene."; exit 1; }
# Lag en p12 med bare Developer ID-identitetene
security export -k "$TMP/ci.keychain-db" -t identities -f pkcs12 -P "$P12_PASSWORD" -o "$TMP/devid.p12"
security delete-keychain "$TMP/ci.keychain-db"

read -r -p "Apple-ID (e-post) for notarisering: " APPLE_ID
read -r -s -p "App-spesifikt passord (vises ikke): " APP_PASSWORD; echo

base64 -i "$TMP/devid.p12" | gh secret set DEVELOPER_ID_P12
printf '%s' "$P12_PASSWORD" | gh secret set DEVELOPER_ID_P12_PASSWORD
printf '%s' "$APPLE_ID"     | gh secret set APPLE_ID
printf '%s' "$TEAM_ID"      | gh secret set APPLE_TEAM_ID
printf '%s' "$APP_PASSWORD" | gh secret set APPLE_APP_PASSWORD
echo "Ferdig: hemmelighetene er lagt inn i $(gh repo view --json nameWithOwner -q .nameWithOwner)."
gh secret list
