#!/usr/bin/env bash
# Usage: scripts/ota_testbench.sh [extra pio test args] (OTA_CHAOS_PORT, OTA_CHAOS_SEED, OTA_LOAD_ITERATIONS)
set -euo pipefail
cd "$(dirname "$0")/.."

ready=$(mktemp)
python3 test/ota_common/chaos_server.py --port "${OTA_CHAOS_PORT:-0}" --seed "${OTA_CHAOS_SEED:-1}" --port-file "$ready" &
server_pid=$!
cleanup() {
    kill "$server_pid" 2>/dev/null || true
    wait "$server_pid" || true
    rm -f "$ready"
}
trap cleanup EXIT

# Only our child writes this file, and only after binding the socket.
for _ in {1..50}; do
    kill -0 "$server_pid" 2>/dev/null || break
    if read -r port < "$ready"; then
        url="http://127.0.0.1:$port"
        if python3 -c 'import sys, urllib.request; sys.exit(urllib.request.urlopen(sys.argv[1], timeout=0.5).read() != b"ok")' "$url/control/ping" && kill -0 "$server_pid"; then
            OTA_CHAOS_URL="$url" pio test -e native -f "test_ota_*" "$@"
            exit 0
        fi
    fi
    sleep 0.1
done
echo 'Chaos server failed to start' >&2
exit 1
