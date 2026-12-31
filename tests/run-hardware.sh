#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
c++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -Ifirmware/adv-wardriver/src -Icomponents/cluster_protocol/include -Itests/node-writer-host \
  tests/test_hardware.cpp -o tests/build/test_hardware
tests/build/test_hardware
c++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -Ifirmware/adv-wardriver/src -Icomponents/cluster_protocol/include -Itests/node-writer-host \
  tests/test_writer_start.cpp -o tests/build/test_writer_start
tests/build/test_writer_start
