#!/usr/bin/env bash
set -euo pipefail

# One-click Linux build script for U560 T-Phone (Recovery + AP firmware).
# Usage:
#   ./tools/build_linux.sh
#   ./tools/build_linux.sh -p evbv1p3_mod -m t4modv4 -DU560_ENABLE_TPHONE=ON
#   ./tools/build_linux.sh clean

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

PRODUCT="evbv1p3_mod"
MODEL="t4modv4"
JOBS="$(nproc 2>/dev/null || echo 4)"
CMAKE_OPTS=()

if [[ "${1:-}" == "clean" ]]; then
    echo "[build] Cleaning ${ROOT}/build ..."
    rm -rf "${ROOT}/build"
    exit 0
fi

while [[ $# -gt 0 ]]; do
    case "$1" in
        -p|--product)
            PRODUCT="$2"
            shift 2
            ;;
        -m|--model)
            MODEL="$2"
            shift 2
            ;;
        -j|--jobs)
            JOBS="$2"
            shift 2
            ;;
        -D*)
            CMAKE_OPTS+=("$1")
            shift
            ;;
        -h|--help)
            echo "Usage: $0 [clean] [-p product] [-m t4modv2|t4modv4] [-j jobs] [-DOPT=ON|OFF ...]"
            exit 0
            ;;
        *)
            echo "[err] Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

for cmd in arm-none-eabi-gcc cmake make python3; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "[err] Missing required tool in PATH: $cmd" >&2
        exit 1
    fi
done

VARIANT="${PRODUCT}"
if [[ "${MODEL}" != "t4modv2" ]]; then
    VARIANT="${VARIANT}-${MODEL}"
fi
OUT="${ROOT}/build/${VARIANT}"

echo "[build] Product=${PRODUCT} Model=${MODEL} Jobs=${JOBS}"
echo "[build] Output: ${OUT}"

echo "[1/3] Building Recovery..."
make -C "${ROOT}/recovery" -j"${JOBS}" \
    ARM_GCC_BIN= PYTHON=python3 \
    PRODUCT="${PRODUCT}" \
    BUILD_DIR="../build/${VARIANT}/recovery"

echo "[2/3] Generating mod_updater_sha256.h..."
python3 - "${OUT}/recovery/updater_image.bin" "${OUT}/application/generated/mod_updater_sha256.h" << 'PYEOF'
import hashlib, sys
from pathlib import Path
src, dst = Path(sys.argv[1]), Path(sys.argv[2])
digest = hashlib.sha256(src.read_bytes()).digest()
dst.parent.mkdir(parents=True, exist_ok=True)
content = "static const unsigned char ucTrustedUpdaterHash[32] = {" + ", ".join(map(str, digest)) + "};\n"
if not dst.exists() or dst.read_text() != content:
    dst.write_text(content)
print(f"[build] SHA256 header ready: {dst}")
PYEOF

echo "[3/3] Configuring & building AP application..."
cmake -S "${ROOT}/Projects/t4mod" -B "${OUT}/application" -G "Unix Makefiles" \
    -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_TOOLCHAIN_FILE="${ROOT}/CMake/cortex_a7.cmake" \
    -DPRODUCT="${PRODUCT}" \
    -DT4MOD_MODEL="${MODEL}" \
    "${CMAKE_OPTS[@]}"

cmake --build "${OUT}/application" --parallel "${JOBS}"

echo "[ok] Built ELF: ${OUT}/application/u560_p1.elf"
echo "[ok] Built BIN: ${OUT}/application/ap_kernel.bin"
