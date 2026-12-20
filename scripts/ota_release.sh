#!/usr/bin/env bash
# Build the LVGL firmware at a new version and publish it to the
# "ota" branch (raw.githubusercontent.com/alaminsyd/halo/ota/),
# which is what every HALO now points at for OTA updates.
#
# Usage:  scripts/ota_release.sh 2026.12.21.1
set -euo pipefail
VER="${1:?usage: ota_release.sh <version like 2026.12.21.1>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FW="$ROOT/TFT_LCD_LVGL/T-Display-Long/V1/Firmware"
PY="${PY:-python3}"

cd "$FW"
PLATFORMIO_BUILD_FLAGS="-D HALO_FW_VERSION=\\\"$VER\\\"" "$PY" -m platformio run -e halo-tdisplay-s3-long

WT="$(mktemp -d)"
git -C "$ROOT" worktree prune
git -C "$ROOT" fetch origin ota >/dev/null 2>&1 || true
git -C "$ROOT" worktree add -q --detach "$WT" origin/ota
mkdir -p "$WT/firmware-lvgl"
cp "$FW/.pio/build/halo-tdisplay-s3-long/firmware.bin" "$WT/firmware-lvgl/firmware.bin"
printf '%s\n' "$VER" > "$WT/firmware-lvgl/version.txt"
git -C "$WT" add firmware-lvgl
git -C "$WT" -c user.name="Al Amin" -c user.email="86960015+alaminsyd@users.noreply.github.com" \
  commit -q -m "OTA payload $VER"
git -C "$WT" push -q -f origin HEAD:ota
git -C "$ROOT" worktree remove --force "$WT"
echo "Published OTA $VER to alaminsyd/halo ota branch."

cat <<EON

Next: flash the rest of the fleet?
- A HALO on <= $VER offers the update via its web page (/update) or
  MQTT command halo/<id>/cmd/update/install with payload INSTALL.
- USB (gamingpc COM3, both slots 0x10000 and 0x410000) is still the
  safe path for the office unit.
EON
