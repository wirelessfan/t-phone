#!/usr/bin/env bash
set -euo pipefail

# One-click Linux launcher for U560 T-Phone on QEMU u560-t4.
#
# Modes:
#   Default (with $DISPLAY):   Launches GUI virtual panel + interactive QEMU serial console.
#   --headless [prefix]:       Runs QEMU + headless virtual panel capture (auto-used if no $DISPLAY).
#   --daemon:                  Starts QEMU in the background with TCP panel (5560) & TCP CLI (5562).
#   --stop:                    Stops a running --daemon instance.
#
# Environment overrides:
#   QEMU_BIN   Path to qemu-system-arm (default: ../../qemu-ext/build-arm/qemu-system-arm)
#   FW_ELF     Path to u560_p1.elf
#   FWP_HOST   Virtual panel bind host (default: 127.0.0.1)
#   FWP_PORT   Virtual panel TCP port  (default: 5560)
#   CLI_PORT   Daemon UART3 TCP port   (default: 5562)

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TPHONE_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
REPOS_ROOT="$(cd "${TPHONE_ROOT}/.." && pwd)"

QEMU_BIN="${QEMU_BIN:-${REPOS_ROOT}/qemu-ext/build-arm/qemu-system-arm}"
if [[ ! -x "${QEMU_BIN}" ]] && command -v qemu-system-arm >/dev/null 2>&1; then
    QEMU_BIN="$(command -v qemu-system-arm)"
fi

FW_ELF="${FW_ELF:-${TPHONE_ROOT}/build/evbv1p3_mod-t4modv4/application/u560_p1.elf}"
if [[ ! -f "${FW_ELF}" ]]; then
    FW_ELF="${TPHONE_ROOT}/build/evbv1p3_mod/application/u560_p1.elf}"
fi

FWP_HOST="${FWP_HOST:-127.0.0.1}"
FWP_PORT="${FWP_PORT:-5560}"
CLI_PORT="${CLI_PORT:-5562}"
PID_FILE="${TPHONE_ROOT}/build/qemu_tphone.pid"
LOG_FILE="${TPHONE_ROOT}/build/qemu_tphone.log"

MODE="auto"
CAPTURE_PREFIX="${TPHONE_ROOT}/build/tphone_capture"
KEYS=""
TIMEOUT="15"
EXTRA_QEMU_ARGS=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --daemon)
            MODE="daemon"
            shift
            ;;
        --stop)
            MODE="stop"
            shift
            ;;
        --headless)
            MODE="headless"
            if [[ $# -ge 2 && "${2}" != -* ]]; then
                CAPTURE_PREFIX="$2"
                shift 2
            else
                shift
            fi
            ;;
        --gui)
            MODE="gui"
            shift
            ;;
        --keys)
            KEYS="$2"
            shift 2
            ;;
        --timeout)
            TIMEOUT="$2"
            shift 2
            ;;
        --port)
            FWP_PORT="$2"
            shift 2
            ;;
        --cli-port)
            CLI_PORT="$2"
            shift 2
            ;;
        --)
            shift
            EXTRA_QEMU_ARGS+=("$@")
            break
            ;;
        -h|--help)
            sed -n '3,19p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            EXTRA_QEMU_ARGS+=("$1")
            shift
            ;;
    esac
done

if [[ "${MODE}" == "stop" ]]; then
    if [[ -f "${PID_FILE}" ]]; then
        PID="$(cat "${PID_FILE}")"
        if kill -0 "${PID}" 2>/dev/null; then
            kill "${PID}"
            echo "[tphone] Stopped QEMU daemon (pid=${PID})"
        else
            echo "[tphone] Stale PID file (pid=${PID} not running)"
        fi
        rm -f "${PID_FILE}"
    else
        echo "[tphone] No running daemon PID file found."
    fi
    exit 0
fi

if [[ ! -x "${QEMU_BIN}" ]]; then
    echo "[err] qemu-system-arm not found: ${QEMU_BIN}" >&2
    exit 1
fi
if [[ ! -f "${FW_ELF}" ]]; then
    echo "[err] Firmware ELF not found: ${FW_ELF}" >&2
    echo "[hint] Run ./tools/build_linux.sh first." >&2
    exit 1
fi

if [[ "${MODE}" == "auto" ]]; then
    if [[ -n "${DISPLAY:-}" ]] && python3 -c "import tkinter" 2>/dev/null; then
        MODE="gui"
    else
        MODE="headless"
    fi
fi

COMMON_QEMU_ARGS=(
    -M u560-t4
    -accel tcg,thread=single
    -m 32M
    -kernel "${FW_ELF}"
    -global u560-ipc.cp-present=on
    -chardev "socket,id=fwp,host=${FWP_HOST},port=${FWP_PORT},server=on,wait=off,nodelay=on"
    -global u560-fwp-panel.chardev=fwp
)

case "${MODE}" in
    daemon)
        mkdir -p "$(dirname "${PID_FILE}")"
        if [[ -f "${PID_FILE}" ]] && kill -0 "$(cat "${PID_FILE}")" 2>/dev/null; then
            echo "[tphone] QEMU daemon already running (pid=$(cat "${PID_FILE}"))."
            exit 0
        fi
        echo "[tphone] Starting QEMU u560-t4 daemon..."
        echo "  ELF:       ${FW_ELF}"
        echo "  FWP Panel: tcp://${FWP_HOST}:${FWP_PORT}"
        echo "  UART3 CLI: tcp://${FWP_HOST}:${CLI_PORT} (telnet/nc)"
        echo "  Log:       ${LOG_FILE}"
        nohup "${QEMU_BIN}" "${COMMON_QEMU_ARGS[@]}" \
            -display none -monitor none \
            -chardev "socket,id=cli,host=${FWP_HOST},port=${CLI_PORT},server=on,wait=off,nodelay=on,logfile=${LOG_FILE}" \
            -serial chardev:cli \
            "${EXTRA_QEMU_ARGS[@]}" \
            >/dev/null 2>&1 &
        QEMU_PID=$!
        echo "${QEMU_PID}" > "${PID_FILE}"
        sleep 0.6
        if ! kill -0 "${QEMU_PID}" 2>/dev/null; then
            echo "[err] QEMU failed to start. Check ${LOG_FILE}" >&2
            rm -f "${PID_FILE}"
            exit 1
        fi
        echo "[ok] QEMU daemon running (pid=${QEMU_PID})"
        ;;

    headless)
        echo "[tphone] Launching QEMU u560-t4 (headless capture -> ${CAPTURE_PREFIX}_*.png)..."
        "${QEMU_BIN}" "${COMMON_QEMU_ARGS[@]}" \
            -display none -monitor none -serial file:"${LOG_FILE}" \
            "${EXTRA_QEMU_ARGS[@]}" &
        QEMU_PID=$!
        trap 'kill "${QEMU_PID}" 2>/dev/null || true' EXIT
        sleep 0.5
        PANEL_ARGS=(--host "${FWP_HOST}" --port "${FWP_PORT}" --headless-capture "${CAPTURE_PREFIX}" --timeout "${TIMEOUT}")
        if [[ -n "${KEYS}" ]]; then
            PANEL_ARGS+=(--keys "${KEYS}")
        fi
        python3 "${SCRIPT_DIR}/qemu_fwp_panel.py" "${PANEL_ARGS[@]}"
        echo "[ok] Serial log saved to ${LOG_FILE}"
        ;;

    gui)
        echo "[tphone] Launching Python virtual panel on ${FWP_HOST}:${FWP_PORT} ..."
        python3 "${SCRIPT_DIR}/qemu_fwp_panel.py" --host "${FWP_HOST}" --port "${FWP_PORT}" &
        PANEL_PID=$!
        trap 'kill "${PANEL_PID}" 2>/dev/null || true' EXIT
        echo "[tphone] Launching QEMU u560-t4 with ${FW_ELF} ..."
        "${QEMU_BIN}" "${COMMON_QEMU_ARGS[@]}" \
            -nographic -serial mon:stdio \
            "${EXTRA_QEMU_ARGS[@]}"
        ;;
esac
