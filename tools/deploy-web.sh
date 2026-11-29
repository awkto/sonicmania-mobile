#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Build the web version on a build host and publish it to your own web servers.
# Usage: tools/deploy-web.sh [build-host]   (default $BUILD_HOST, e.g. root@<build-box>)
# Settings come from the environment or an untracked tools/deploy.env:
#   BUILD_HOST     ssh target that has emsdk at /opt/emsdk and the repo synced to /root/sm
#   DEPLOY_TARGETS space-separated rsync destinations (local dir or host:/path)
#   DATA_URL       where the page downloads Data.rsdk from (empty = players pick their own file)
set -euo pipefail
cd "$(dirname "$0")/.."
[ -f tools/deploy.env ] && . tools/deploy.env
: "${DEPLOY_TARGETS:?set DEPLOY_TARGETS (rsync destinations)}"
HOST=${1:-${BUILD_HOST:?set BUILD_HOST=root@<droplet-ip>}}
BUILD=$(git rev-parse --short HEAD)$(git diff --quiet || echo -dirty)
rsync -az --delete --exclude .git --exclude local.properties --exclude 'app/.cxx' --exclude 'app/build' \
  --exclude .gradle --exclude build-web --exclude dist-web ./ "$HOST:/root/sm/"
ssh "$HOST" "source /opt/emsdk/emsdk_env.sh >/dev/null 2>&1; cd /root/sm && BUILD=$BUILD DATA_URL='${DATA_URL-}' ./tools/build-web.sh > /root/build-web.log 2>&1 || { grep -E 'error|FAILED' /root/build-web.log | head -20; exit 1; }; tail -1 /root/build-web.log"
rsync -az --delete "$HOST:/root/sm/dist-web/" dist-web/
for t in $DEPLOY_TARGETS; do
  rsync -az --delete --exclude /apk/ --exclude /data/ dist-web/ "$t"
done
echo "deployed $BUILD -> $DEPLOY_TARGETS"
