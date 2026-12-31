#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
 master) target=esp32s3 ;;
 node-c5) target=esp32c5 ;;
 *) echo "Usage: $0 master|node-c5" >&2; exit 2 ;;
esac
: "${IDF_PATH:?Source ESP-IDF export.sh first}"
expected=2c211b236707889e8400c4dc5644dd5c4ee071e0
[[ "$(git -C "$IDF_PATH" rev-parse HEAD)" == "$expected" ]] || { echo 'Wrong ESP-IDF revision' >&2; exit 1; }
idf.py -C "firmware/$1" -DIDF_TARGET="$target" build
