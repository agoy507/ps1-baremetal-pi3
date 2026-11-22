#!/usr/bin/env bash
# ==============================================================================
# build.sh - Automated Build Script for Raspberry Pi 3 PS1 Bare-Metal Firmware
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(dirname "$SCRIPT_DIR")"

echo "=========================================================="
echo " Building Raspberry Pi 3 Bare-Metal PS1 Firmware..."
echo "=========================================================="

cd "$ROOT_DIR"
make clean
make -j$(nproc)

echo "[+] Copying kernel7.img to sdcard/ folder..."
cp -v kernel7.img sdcard/kernel7.img

echo "=========================================================="
echo " Build Complete! Distribution files ready in sdcard/"
echo "=========================================================="
