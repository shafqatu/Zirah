#!/bin/bash
# The office add-on's own programs (scripts/build-addon.sh runs this inside a
# build root with BUILD_PACKAGES, the repository at /src, read-only, and /out
# for what goes into the add-on): Zirah AI, the C++ LibreOffice extension
# (src/office/ai/extension), as a bundled extension in
# /usr/lib/libreoffice/share/extensions/zirah-ai.
set -euo pipefail
bash /src/src/office/ai/extension/build.sh /src/src/office/ai/extension /out
