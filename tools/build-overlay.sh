#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
(cd src/overlay && npm ci --ignore-scripts --no-audit --no-fund && npm run build)
shasum -a 256 src/overlay/audio.js src/overlay/monitor.js src/overlay/package*.json modules/main/bin/ssm-audio.js tools/build-overlay.sh > src/overlay/build.sha256
