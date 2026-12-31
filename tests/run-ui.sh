#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p tests/build
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ifirmware/common tests/test_ui.c -o tests/build/test_ui
tests/build/test_ui
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ifirmware/common tests/test_solo.c -o tests/build/test_solo
tests/build/test_solo
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ifirmware/common firmware/common/gnss_parse.c tests/test_gnss.c -lm -o tests/build/test_gnss
tests/build/test_gnss
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ifirmware/common firmware/common/observation.c tests/test_observation.c -o tests/build/test_observation
tests/build/test_observation
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ifirmware/common firmware/common/mesh_advert.c tests/test_mesh_advert.c -o tests/build/test_mesh_advert
tests/build/test_mesh_advert
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ifirmware/common firmware/common/mesh_upload.c tests/test_mesh_upload.c -lm -o tests/build/test_mesh_upload
tests/build/test_mesh_upload
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -DUI_PREVIEW -Ifirmware/common firmware/common/display.c firmware/common/gnss_parse.c tests/ui_preview.c -lm -o tests/build/ui_preview
tests/build/ui_preview > tests/build/ui-preview.ppm
tests/build/ui_preview solo > tests/build/solo-preview.ppm
tests/build/ui_preview solo gnss > tests/build/gnss-preview.ppm
