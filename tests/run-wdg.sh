#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
# Host tests use cJSON and OpenSSL. The ADV uses SDK cJSON and mbedTLS.
flags=()
if [[ "${SANITIZE:-1}" == 1 ]]; then flags=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
c++ -std=c++17 -Wall -Wextra -Werror -g "${flags[@]}" \
    -DWDG_HOST_TEST -Itests/node-writer-host -Ifirmware/adv-wardriver/src tests/test_wdg.cpp \
    $(pkg-config --cflags --libs libcjson libcrypto) -o tests/build/test_wdg
tests/build/test_wdg
c++ -std=c++17 -Wall -Wextra -Werror -g "${flags[@]}" \
    -Ifirmware/adv-wardriver/src tests/test_history.cpp \
    $(pkg-config --cflags --libs libcjson) -o tests/build/test_history
tests/build/test_history
c++ -std=c++17 -Wall -Wextra -Werror -g "${flags[@]}" \
    -DWDG_HOST_TEST -Itests/node-writer-host -Ifirmware/adv-wardriver/src tests/test_journal.cpp \
    $(pkg-config --cflags --libs libcjson libcrypto) -o tests/build/test_journal
tests/build/test_journal
