#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Icomponents/cluster_protocol/include -Ifirmware/common components/cluster_protocol/cluster.c \
  tests/test_node_observations.c -o tests/build/test_node_observations
tests/build/test_node_observations
