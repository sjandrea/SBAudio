#!/bin/bash
# Bygger én eller flere SB Audio-plugins som AU + VST3, installerer i
# ~/Library/Audio/Plug-Ins, signerer (Developer ID hvis den finnes i nøkkelringen, ellers ad-hoc,
# se scripts/signing.sh), validerer med auval og kopierer til dist/.
#
#   scripts/build.sh VoxPilot            # én plugin (Release)
#   scripts/build.sh VoxPilot Debug      # Debug-bygg
#   scripts/build.sh --all               # alle plugins i plugins/
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
source scripts/signing.sh

# CMake installert med «pip install --user cmake» ligger ikke i PATH som standard
if ! command -v cmake >/dev/null; then
  for d in "$HOME"/Library/Python/*/bin; do [ -x "$d/cmake" ] && PATH="$d:$PATH"; done
fi
command -v cmake >/dev/null || { echo "Fant ikke cmake. Installer med: python3 -m pip install --user cmake"; exit 1; }

if [ $# -lt 1 ]; then
  echo "Bruk: scripts/build.sh <PluginNavn|--all> [Release|Debug]"; exit 1
fi

if [ "$1" = "--all" ]; then
  NAMES=()
  for d in plugins/*/; do
    n="$(basename "$d")"
    [[ "$n" == _* ]] && continue
    [ -f "$d/CMakeLists.txt" ] && NAMES+=("$n")
  done
else
  NAMES=("$1")
fi
CONFIG="${2:-Release}"

# Plugins can prepare generated resources before configuring (e.g. Delta's Core ML model):
# plugins/<Navn>/tools/prepare.sh is run if it exists.
for n in "${NAMES[@]}"; do
  if [ -x "plugins/$n/tools/prepare.sh" ]; then
    "plugins/$n/tools/prepare.sh"
  fi
done

cmake -S . -B build -DCMAKE_BUILD_TYPE="$CONFIG" -DSBAUDIO_ONLY=

TARGETS=()
for n in "${NAMES[@]}"; do
  [ -f "plugins/$n/CMakeLists.txt" ] || { echo "Fant ikke plugins/$n"; exit 1; }
  TARGETS+=("${n}_AU" "${n}_VST3")
done
cmake --build build --config "$CONFIG" --target "${TARGETS[@]}" -j "$(sysctl -n hw.ncpu)"

# Tester: plugins med en tests/-mappe får <Navn>Tests. Bygget stopper hvis en test feiler.
# Hopp over med SBAUDIO_NO_TESTS=1.
if [ -z "${SBAUDIO_NO_TESTS:-}" ]; then
  for n in "${NAMES[@]}"; do
    [ -f "plugins/$n/tests/CMakeLists.txt" ] || continue
    echo "--- Tester: $n ---"
    cmake --build build --config "$CONFIG" --target "${n}Tests" -j "$(sysctl -n hw.ncpu)"
    BIN=$(find build -type f -perm -u+x -path "*${n}Tests_artefacts/*" -name "${n}Tests" | head -1)
    [ -n "$BIN" ] || { echo "Fant ikke ${n}Tests"; exit 1; }
    "$BIN" || { echo "Testene for $n feilet – pluginen er ikke installert på nytt."; exit 1; }
    # optional ARA end-to-end test (<Navn>AraTests): loads the built plugin in a minimal ARA host
    if grep -q "${n}AraTests" "plugins/$n/tests/CMakeLists.txt"; then
      echo "--- ARA-test: $n ---"
      cmake --build build --config "$CONFIG" --target "${n}AraTests" -j "$(sysctl -n hw.ncpu)"
      ABIN=$(find build -type f -perm -u+x -path "*${n}AraTests_artefacts/*" -name "${n}AraTests" | head -1)
      [ -n "$ABIN" ] || { echo "Fant ikke ${n}AraTests"; exit 1; }
      "$ABIN" || { echo "ARA-testen for $n feilet – pluginen er ikke installert på nytt."; exit 1; }
    fi
  done
fi

mkdir -p dist
killall -9 AudioComponentRegistrar 2>/dev/null || true

for n in "${NAMES[@]}"; do
  CM="plugins/$n/CMakeLists.txt"
  PRODUCT=$(sed -n 's/.*PRODUCT_NAME *"\(.*\)".*/\1/p' "$CM" | head -1)
  CODE=$(awk '$1=="PLUGIN_CODE"{print $2; exit}' "$CM")
  case "$(awk '$1=="AU_MAIN_TYPE"{print $2; exit}' "$CM")" in
    kAudioUnitType_MusicDevice) AUTYPE=aumu ;;
    kAudioUnitType_MusicEffect) AUTYPE=aumf ;;
    kAudioUnitType_MIDIProcessor) AUTYPE=aumi ;;
    *) AUTYPE=aufx ;;
  esac

  COMP="$HOME/Library/Audio/Plug-Ins/Components/$PRODUCT.component"
  VST3="$HOME/Library/Audio/Plug-Ins/VST3/$PRODUCT.vst3"
  sbaudio_sign "$COMP" --deep                   # kreves for arm64 / Logic
  [ -d "$VST3" ] && sbaudio_sign "$VST3" --deep

  echo "--- auval $AUTYPE $CODE Sbau ($PRODUCT) ---"
  auval -v "$AUTYPE" "$CODE" Sbau | tail -n 5

  rm -rf "dist/$PRODUCT.component" "dist/$PRODUCT.vst3"
  cp -R "$COMP" dist/
  [ -d "$VST3" ] && cp -R "$VST3" dist/
  echo "Ferdig: $PRODUCT"
done

# Lag installasjonsfilene på nytt, så nye plugins kommer med automatisk.
# Hopp over med SBAUDIO_NO_INSTALLER=1.
if [ -z "${SBAUDIO_NO_INSTALLER:-}" ]; then
  echo "--- Installasjonsfiler (alle plugins i dist/) ---"
  scripts/make-installer-app.sh
  scripts/make-installer.sh
fi
