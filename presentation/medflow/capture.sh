#!/usr/bin/env bash
# Regenerates every MedFlow screenshot used by presentation.html and the demo video.
# Synthetic cases only (app/tests/vignettes + cas/), in-memory database, offscreen rendering.
set -euo pipefail
cd "$(dirname "$0")"
APP=../../app/build/medflow
V=../../app/tests/vignettes
"$APP" --capture-extras "$V/Q4.json" assets
for c in "$V/Q8.json" "$V/N3.json" "$V/N2.json" cas/mongi_debit_erreur.json; do "$APP" --capture "$c" assets; done
../build/venv/bin/python make_crops.py
