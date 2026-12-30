#!/bin/sh
# Offline packager for Shanling M0 Pro Route A TF-card trial bundle.
# Safety: NEVER writes to /Volumes/* or flashes any device.
# Only outputs into build/m0pro-bundle/ (or prints plan in --dry-run mode).

set -eu

MODE="build"
if [ "${1:-}" = "--dry-run" ]; then
    MODE="dryrun"
fi

REPO_DIR="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
OUT_DIR="${REPO_DIR}/build/m0pro-bundle"
BIN_PATH="${REPO_DIR}/build/m0pro-ui-mipsel"

if [ "${MODE}" = "dryrun" ]; then
    echo "[package-m0pro] DRY-RUN plan (no files flashed, no SD card touched):"
    echo "  Output dir     : ${OUT_DIR}"
    echo "  Binary source  : ${BIN_PATH} (present: $( [ -f "${BIN_PATH}" ] && echo yes || echo no ))"
    echo "  Includes       : m0pro-ui.marker (empty opt-in flag)"
    echo "                   S90play.route-a.sample (auto-falls back to /usr/bin/shanling-play if marker removed)"
    echo "                   README-SAFE-ROLLBACK.txt"
    exit 0
fi

if [ ! -f "${BIN_PATH}" ]; then
    echo "ERROR: ${BIN_PATH} missing. Run 'make mipsel' first." >&2
    exit 1
fi

rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}"

cp "${BIN_PATH}" "${OUT_DIR}/m0pro-ui"
chmod 755 "${OUT_DIR}/m0pro-ui"
: > "${OUT_DIR}/m0pro-ui.marker"

cat > "${OUT_DIR}/S90play.route-a.sample" <<'EOF'
#!/bin/sh
# Safe Route A launcher sample for /etc/init.d/S90play.
# Keep stock /usr/bin/shanling-play untouched!
# Remove /mnt/mmc/m0pro-ui.marker (or eject TF card) to fall back to stock UI on reboot.

if [ ! -d /tmp/dbus ]; then
    /bin/mkdir -p /tmp/dbus
fi
/usr/bin/dbus-daemon --config-file=/etc/dbus-1/system.conf

case "$1" in
  start)
    if [ -f /update-ing ]; then
        /usr/bin/update-app &
    elif [ -f /mnt/mmc/m0pro-ui.marker ] && [ -x /mnt/mmc/m0pro-ui ]; then
        echo "Starting custom m0pro-ui (Route A, socket server first)..."
        /mnt/mmc/m0pro-ui &
        sleep 1
        nice -n -10 /usr/bin/hciplayer -ao alsa &
    else
        echo "Starting stock shanling-play..."
        /usr/bin/shanling-play &
    fi
    ;;
  stop|restart|reload)
    ;;
  *)
    echo "Usage: $0 {start|stop|restart}"
    exit 1
    ;;
esac
exit 0
EOF
chmod 755 "${OUT_DIR}/S90play.route-a.sample"

cat > "${OUT_DIR}/README-SAFE-ROLLBACK.txt" <<'EOF'
Shanling M0 Pro — Route A Safe Trial Bundle
1. ALWAYS back up mtd0..6 first (put empty create_backup.txt on TF card root and boot once).
2. Copy m0pro-ui and m0pro-ui.marker to TF card root (/mnt/mmc/).
3. Only test S90play.route-a.sample after verifying serial console (ttyS2 115200) or recovery path.
4. Rollback: delete m0pro-ui.marker from TF card (or boot without TF card) to return to stock UI.
EOF

echo "[package-m0pro] Bundle created at ${OUT_DIR}"
ls -lh "${OUT_DIR}"
