#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
c++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -Icomponents/cluster_protocol/include -Itests/node-writer-host \
  tests/test_node_writer.cpp -o tests/build/test_node_writer
tmpdir=$(mktemp -d "${TMPDIR:-/tmp}/durin-node-writer.XXXXXX")
trap 'rm -rf "$tmpdir"' EXIT
TEST_TMPDIR="$tmpdir" tests/build/test_node_writer
python3 tests/test_delivery_timing.py
