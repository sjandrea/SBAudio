#!/bin/bash
# Lager Core ML-modellene til Delta i build/stemmodel/out:
#   DeltaRoformer.mlpackage  BS-RoFormer SW (6 stemmer, macOS 15+), fra sjekkpunktet på Hugging Face
#   Delta6s.mlpackage        Demucs htdemucs_6s (reserve på macOS 13–14)
# Kjøres automatisk av scripts/build.sh før konfigurering. Hopper over det som allerede er laget av
# samme versjon av konverteringsskriptene. Krever python3 (3.9+) og nett første gang
# (PyTorch, coremltools, Demucs-vektene og RoFormer-sjekkpunktet, ~2 GB).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
WORK="$ROOT/build/stemmodel"
OUT="$WORK/out"
ROFO="$WORK/rofo"

# BS-RoFormer SW checkpoint (licence unknown, see plugins/Delta/README.md), pinned by checksum
ROFO_URL="https://huggingface.co/enerjazzer/BS-ROFO-SW-Fixed/resolve/main"
ROFO_CKPT_SHA="24e7d35ee9c64415673d3fd33e06a67cac2c103c5df6267ba1576459c775916e"
ROFO_YAML_SHA="f9fada9f94e5ba2d2e4600196299459294bc5f532b314c209cc156ac63e4329b"

WANT_DEMUCS=$(cat "$HERE/convert_model.py" "$HERE/requirements.txt" | shasum | cut -d' ' -f1)
WANT_ROFO=$(cat "$HERE/convert_roformer.py" "$HERE/requirements.txt" "$HERE"/bsr/*.py | shasum | cut -d' ' -f1)
stamp_ok() { [ -d "$OUT/$1.mlpackage" ] && [ -f "$OUT/.stamp-$1" ] && [ "$(cat "$OUT/.stamp-$1")" = "$2" ]; }

if stamp_ok Delta6s "$WANT_DEMUCS" && stamp_ok DeltaRoformer "$WANT_ROFO"; then
  echo "Delta: modellene er klare ($OUT)"
  exit 0
fi

echo "--- Delta: lager Core ML-modellene (første gang tar det en stund) ---"
mkdir -p "$WORK" "$OUT" "$ROFO"
PY="${DELTA_PYTHON:-python3}"
if [ ! -x "$WORK/venv/bin/python" ]; then
  "$PY" -m venv "$WORK/venv"
fi
"$WORK/venv/bin/pip" install -q --upgrade pip
"$WORK/venv/bin/pip" install -q -r "$HERE/requirements.txt"

if ! stamp_ok Delta6s "$WANT_DEMUCS"; then
  rm -rf "$OUT/Delta6s.mlpackage"
  (cd "$WORK" && "$WORK/venv/bin/python" -I "$HERE/convert_model.py" "$OUT" 2>&1 | grep -v -i "warn" | grep -E "sources|split vs|coreml|saved" || true)
  [ -d "$OUT/Delta6s.mlpackage" ] || { echo "Delta: konverteringen av Demucs feilet"; exit 1; }
  echo "$WANT_DEMUCS" > "$OUT/.stamp-Delta6s"
fi

fetch() {  # fetch <file> <sha256>
  local f="$ROFO/$1"
  if [ ! -f "$f" ] || [ "$(shasum -a 256 "$f" | cut -d' ' -f1)" != "$2" ]; then
    echo "Delta: laster ned $1 …"
    curl -fL --retry 4 -o "$f.part" "$ROFO_URL/$1"
    [ "$(shasum -a 256 "$f.part" | cut -d' ' -f1)" = "$2" ] || { echo "Delta: feil sjekksum for $1"; rm -f "$f.part"; exit 1; }
    mv "$f.part" "$f"
  fi
}

if ! stamp_ok DeltaRoformer "$WANT_ROFO"; then
  fetch BS-Rofo-SW-Fixed.ckpt "$ROFO_CKPT_SHA"
  fetch BS-Rofo-SW-Fixed.yaml "$ROFO_YAML_SHA"
  rm -rf "$OUT/DeltaRoformer.mlpackage"
  (cd "$WORK" && "$WORK/venv/bin/python" -I "$HERE/convert_roformer.py" "$ROFO/BS-Rofo-SW-Fixed.ckpt" \
      "$ROFO/BS-Rofo-SW-Fixed.yaml" "$OUT" 2>&1 | grep -v -i "warn" | grep -E "coreml|saved|Error" || true)
  [ -d "$OUT/DeltaRoformer.mlpackage" ] || { echo "Delta: konverteringen av BS-RoFormer feilet"; exit 1; }
  echo "$WANT_ROFO" > "$OUT/.stamp-DeltaRoformer"
fi
echo "Delta: modellene er klare ($OUT)"
