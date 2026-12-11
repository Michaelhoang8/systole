#!/bin/sh
# Download the MIT-BIH Arrhythmia Database (48 records) from PhysioNet into data/mitdb.
set -e
dir=${1:-data/mitdb}
mkdir -p "$dir"
base=https://physionet.org/files/mitdb/1.0.0
for r in 100 101 102 103 104 105 106 107 108 109 111 112 113 114 115 116 117 118 119 121 122 123 124 \
         200 201 202 203 205 207 208 209 210 212 213 214 215 217 219 220 221 222 223 228 230 231 232 233 234; do
  for ext in hea dat atr; do
    [ -s "$dir/$r.$ext" ] || curl -sSf --retry 3 -o "$dir/$r.$ext" "$base/$r.$ext"
  done
done
echo "48 records in $dir"
