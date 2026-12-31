#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
crypto=(-lc)
if [[ "$(uname -s)" != Darwin ]]; then crypto=(-lcrypto); fi
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-omit-frame-pointer -Icomponents/cluster_protocol/include components/cluster_protocol/cluster.c tests/test_protocol.c "${crypto[@]}" -o tests/build/test_protocol
tests/build/test_protocol
bash tests/run-node-writer.sh
