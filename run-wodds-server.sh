#!/usr/bin/env bash

# Usage:
#   docker build -t wodds-web:latest .
#   ./run-wodds-server.sh <docker-network> <path-to-opendds.ini> [port] [image] [container-name]
#
# Example:
#   ./run-wodds-server.sh cms_network ./config/cms/opendds.ini 6968 wodds-web:latest cms-wodds-server
#
# Each browser tab is its own session and keeps its sections in the browser.

set -euo pipefail

NETWORK="${1:-}"
INI_PATH="${2:-}"
PORT="${3:-6968}"
IMAGE="${4:-wodds-web:latest}"
CONTAINER_NAME="${5:-wodds-server}"

die() { echo "Error: $*" >&2; exit 1; }

[[ -n "${NETWORK}" && -n "${INI_PATH}" ]] || {
    echo "Usage: $0 <docker-network> <path-to-opendds.ini> [port] [image] [container-name]" >&2
    exit 1
}
[[ -f "${INI_PATH}" ]] || die "opendds.ini not found: ${INI_PATH}"
docker network inspect "${NETWORK}" >/dev/null 2>&1 \
    || die "Docker network '${NETWORK}' does not exist (docker network create ${NETWORK})."

echo "WODDS web UI: http://localhost:${PORT}"

exec docker run --rm \
    --name "${CONTAINER_NAME}" \
    --network "${NETWORK}" \
    --user "$(id -u):$(id -g)" \
    -p "${PORT}:6968" \
    -v "$(realpath "${INI_PATH}")":/app/rtps.ini:ro \
    "${IMAGE}"
