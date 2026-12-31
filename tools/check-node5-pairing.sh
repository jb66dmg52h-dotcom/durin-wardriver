#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
peer=artifacts/pairing/durin-node5-peer.bin
node=artifacts/pairing/durin-node5-c6-config.bin
test "$(wc -c < "$peer" | tr -d ' ')" = 23
test "$(wc -c < "$node" | tr -d ' ')" = 47
test "$(xxd -p -l 6 "$peer")" = acebe63ecd74
test "$(xxd -p -s 8 -l 6 "$node")" = 9ccc01e0e1f0
test "$(xxd -p -s 22 -l 1 "$peer")" = 05
test "$(xxd -p -s 46 -l 1 "$node")" = 05
cmp -s <(dd if="$peer" bs=1 skip=6 count=16 status=none) \
       <(dd if="$node" bs=1 skip=30 count=16 status=none)
echo "PASS Node 5 pairing artifacts match"
