#!/usr/bin/env bash
# Download the MIT-BIH Arrhythmia Database (48 records) into data/mitdb, eight files at a time.
#
# Sources, tried in order: PhysioNet's open-data bucket on AWS, then physionet.org.
# `python tools/mitdb.py verify` afterwards checks every signal against the
# checksum in its header, so a damaged or altered download cannot slip through.
set -e
dir=${1:-data/mitdb}
mkdir -p "$dir"
export dir
records="100 101 102 103 104 105 106 107 108 109 111 112 113 114 115 116 117 118 119 121 122 123 124
         200 201 202 203 205 207 208 209 210 212 213 214 215 217 219 220 221 222 223 228 230 231 232 233 234"

fetch() {
  for base in https://physionet-open.s3.amazonaws.com/mitdb/1.0.0 https://physionet.org/files/mitdb/1.0.0; do
    if curl -sSf --connect-timeout 15 --retry 2 -o "$dir/$1.part" "$base/$1"; then
      mv "$dir/$1.part" "$dir/$1"
      return 0
    fi
  done
  echo "could not download $1" >&2
  return 1
}
export -f fetch

for r in $records; do
  for ext in hea dat atr; do
    [ -s "$dir/$r.$ext" ] || echo "$r.$ext"
  done
done | xargs -r -P 8 -I{} bash -c 'fetch "$@"' _ {}
echo "48 records in $dir"
