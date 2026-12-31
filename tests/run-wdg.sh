#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
# The board SDK provides cJSON. For host tests use the system development package.
flags=()
if [[ "${SANITIZE:-1}" == 1 ]]; then flags=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
c++ -std=c++17 -Wall -Wextra -Werror -g "${flags[@]}" \
    -Ifirmware/adv-wardriver/src tests/test_wdg.cpp \
    $(pkg-config --cflags --libs libcjson) -o tests/build/test_wdg
tests/build/test_wdg
