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
  tests/test_usb_report.cpp -o tests/build/test_usb_report
tests/build/test_usb_report
tests/build/test_usb_report --emit > tests/build/usb-report.txt
c++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -Ifirmware/adv-wardriver/src -Icomponents/cluster_protocol/include -Itests/node-writer-host \
  tests/test_writer_start.cpp -o tests/build/test_writer_start
tests/build/test_writer_start

for test in trip_archive trip_session drive_panel drive_alerts wdg_panel settings_store device_settings controls verified_csv; do
  c++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
    -Ifirmware/adv-wardriver/src -Itests/node-writer-host \
    "tests/test_${test}.cpp" -o "tests/build/test_${test}"
  "tests/build/test_${test}"
done

# Link the real node manager and protocol against a clock, inbox and fake peers.
flags=(-Wall -Wextra -Werror -g -fsanitize=address,undefined -Icomponents/cluster_protocol/include)
cc -std=c11 "${flags[@]}" -c components/cluster_protocol/cluster.c \
  -o tests/build/node_manager_protocol.o
c++ -std=c++17 "${flags[@]}" -Ifirmware/adv-wardriver/src -Itests/node-manager-host \
  firmware/adv-wardriver/src/adv_nodes.cpp tests/test_node_manager.cpp \
  tests/build/node_manager_protocol.o -o tests/build/test_node_manager
tests/build/test_node_manager
