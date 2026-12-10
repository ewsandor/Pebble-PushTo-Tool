#!/usr/bin/env bash
# Install the dev toolchain: pebble-tool, the Pebble SDK, npm dependencies.
# Single source of truth for CI, the GitHub Copilot agent, sandboxes and humans.
# Idempotent. Needs outbound HTTPS (see README "Quick start for coding agents").
set -euo pipefail

PEBBLE_TOOL_VERSION="${PEBBLE_TOOL_VERSION:-5.2.0}"
PEBBLE_SDK_VERSION="${PEBBLE_SDK_VERSION:-4.44}"

case "${1:-}" in
  --print-sdk-version) echo "$PEBBLE_SDK_VERSION"; exit 0 ;;
  -h|--help) echo "Usage: $0 [--print-sdk-version]"
    echo "Installs pebble-tool $PEBBLE_TOOL_VERSION, SDK $PEBBLE_SDK_VERSION and npm deps."
    echo "Override with PEBBLE_TOOL_VERSION / PEBBLE_SDK_VERSION."; exit 0 ;;
  "") ;;
  *) echo "Unknown option: $1" >&2; exit 2 ;;
esac

cd "$(dirname "${BASH_SOURCE[0]}")/.."
export PATH="$HOME/.local/bin:$PATH"

if ! command -v uv >/dev/null; then
  python3 -m pip install --user uv >/dev/null 2>&1 || {
    echo "uv is missing and pip could not install it." >&2
    echo "Install uv (https://docs.astral.sh/uv/) and rerun." >&2; exit 1; }
fi

installed=$(uv tool list 2>/dev/null | sed -n 's/^pebble-tool v\([^ ]*\).*/\1/p')
if [ "$installed" != "$PEBBLE_TOOL_VERSION" ] || ! command -v pebble >/dev/null; then
  uv tool install --force "pebble-tool==$PEBBLE_TOOL_VERSION"
fi

sdk_dir="$HOME/.local/share/pebble-sdk/SDKs/$PEBBLE_SDK_VERSION"
[ -f "$sdk_dir/sdk-core/manifest.json" ] || { yes || true; } | pebble sdk install "$PEBBLE_SDK_VERSION"
pebble sdk activate "$PEBBLE_SDK_VERSION"

# IPv4-only containers: gevent picks IPv6 for pypkjs's wildcard listener and the
# emulator phone simulator fails with "Connection refused". Reinstalling
# pebble-tool removes the shim, so rewrite it whenever it is needed.
PY=$(head -1 "$(command -v pebble)" | sed 's/^#!//')
shim="not needed (IPv6 available)"
if ! "$PY" -c 'import socket; socket.socket(socket.AF_INET6).close()' 2>/dev/null; then
  SP=$("$PY" -c 'import sysconfig; print(sysconfig.get_paths()["purelib"])')
  cat > "$SP/pebble_ipv4_shim.py" <<'PYEOF'
import socket
try:
    import gevent.baseserver as _bs
except ImportError:
    _bs = None
if _bs is not None:
    _orig = _bs._parse_address
    def _parse_address(address):
        family, parsed = _orig(address)
        if family == socket.AF_INET6 and not parsed[0]:
            return socket.AF_INET, ("0.0.0.0", parsed[1])
        return family, parsed
    _bs._parse_address = _parse_address
PYEOF
  echo "import pebble_ipv4_shim" > "$SP/pebble_ipv4_shim.pth"
  shim="installed in $SP (run 'pebble kill' if an emulator is running)"
fi

for lib in libSDL2-2.0 libpixman-1; do
  ldconfig -p 2>/dev/null | grep -q "$lib" || missing=1
done
if [ "${missing:-0}" = 1 ]; then
  echo "WARNING: emulator libraries look missing. On Debian/Ubuntu run:" >&2
  echo "  sudo apt-get install libsdl2-2.0-0 libglib2.0-0 libpixman-1-0 zlib1g libsndio7.0" >&2
fi

npm ci

echo "== Toolchain ready =="
pebble --version
echo "IPv4 shim: $shim"
