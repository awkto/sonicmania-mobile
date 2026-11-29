#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Build the web version on the build droplet and publish it to both hosts.
# Usage: tools/deploy-web.sh [build-host]   (default root@$BUILD_HOST)
set -euo pipefail
cd "$(dirname "$0")/.."
HOST=${1:-${BUILD_HOST:?set BUILD_HOST=root@<droplet-ip>}}
BUILD=$(git rev-parse --short HEAD)$(git diff --quiet || echo -dirty)
rsync -az --delete --exclude .git --exclude local.properties --exclude 'app/.cxx' --exclude 'app/build' \
  --exclude .gradle --exclude build-web --exclude dist-web ./ "$HOST:/root/sm/"
ssh "$HOST" "source /opt/emsdk/emsdk_env.sh >/dev/null 2>&1; cd /root/sm && BUILD=$BUILD ./tools/build-web.sh > /root/build-web.log 2>&1 || { grep -E 'error|FAILED' /root/build-web.log | head -20; exit 1; }; tail -1 /root/build-web.log"
rsync -az --delete "$HOST:/root/sm/dist-web/" dist-web/
rsync -az --delete --exclude /apk/ dist-web/ /var/www/sonicmania/
rsync -az --delete --exclude /apk/ dist-web/ web-host:/var/www/sonicmania/
echo "deployed $BUILD -> https://example.com https://example.com"
