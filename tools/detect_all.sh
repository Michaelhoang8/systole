#!/bin/sh
# Run a detector binary over every exported record: tools/detect_all.sh DETECTOR OUT_DIR
set -e
det=$1; out=$2; mkdir -p "$out"
for f in data/raw/*.ecg; do r=$(basename "$f" .ecg); "$det" "$f" > "$out/$r.det" & done; wait
