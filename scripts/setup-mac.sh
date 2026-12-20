#!/usr/bin/env bash
# One-time setup of the Mac mini for this repo: ESP-IDF for the firmware, Node.js for the API.
# Safe to run again. Usage: ./scripts/setup-mac.sh
set -euo pipefail

IDF_BRANCH="release/v5.5"      # ESP32-P4 + Tab5 BSP need ESP-IDF >= 5.5
IDF_DIR="$HOME/esp/esp-idf"

if ! command -v brew >/dev/null; then
  echo "Homebrew is required: https://brew.sh" >&2
  exit 1
fi

echo "==> Build tools (ESP-IDF prerequisites) and Node.js"
brew install cmake ninja dfu-util python3 node

if [ ! -d "$IDF_DIR" ]; then
  echo "==> Cloning ESP-IDF ($IDF_BRANCH) into $IDF_DIR"
  mkdir -p "$(dirname "$IDF_DIR")"
  git clone --branch "$IDF_BRANCH" --recursive https://github.com/espressif/esp-idf.git "$IDF_DIR"
else
  echo "==> Updating ESP-IDF in $IDF_DIR"
  git -C "$IDF_DIR" fetch origin "$IDF_BRANCH"
  git -C "$IDF_DIR" checkout "$IDF_BRANCH"
  git -C "$IDF_DIR" pull --ff-only
  git -C "$IDF_DIR" submodule update --init --recursive
fi

echo "==> Installing the ESP32-P4 toolchain"
"$IDF_DIR/install.sh" esp32p4

echo "==> API dependencies"
(cd "$(dirname "$0")/../api" && npm install)

cat <<EOF

Done. In each new shell, before building the firmware:

  . $IDF_DIR/export.sh

Then:

  cd firmware
  idf.py build
  idf.py -p /dev/cu.usbmodem* flash monitor     # Tab5 plugged into the Mac mini by USB-C

Node: $(node --version) (the API needs 24 or newer)
EOF
