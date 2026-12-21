#!/usr/bin/env bash
# Build the LVGL firmware at a new version and publish it to an orphan
# OTA branch on the fork (raw.githubusercontent.com/alaminsyd/halo/<branch>/),
# which is what the units point at for OTA updates.
#
# Usage:  scripts/ota_release.sh <version> [ota-branch] [pio-env]
#   scripts/ota_release.sh 2026.12.21.18 ota halo-home       # home fleet
#   scripts/ota_release.sh 2026.12.21.18 ota-office halo-office  # office unit
set -euo pipefail
VER="${1:?usage: ota_release.sh <version like 2026.12.21.1> [ota-branch] [pio-env]}"
BRANCH="${2:-ota}"
PIO_ENV="${3:-halo-tdisplay-s3-long}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FW="$ROOT/TFT_LCD_LVGL/T-Display-Long/V1/Firmware"
PY="${PY:-python3}"

cd "$FW"
PLATFORMIO_BUILD_FLAGS="-D HALO_FW_VERSION=\\\"$VER\\\"" "$PY" -m platformio run -e "$PIO_ENV"

WT="$(mktemp -d)"
git -C "$ROOT" worktree prune
if [ -n "$(git -C "$ROOT" ls-remote --heads origin "$BRANCH")" ]; then
  git -C "$ROOT" fetch origin "$BRANCH" >/dev/null 2>&1 || true
  git -C "$ROOT" worktree add -q --detach "$WT" "origin/$BRANCH"
else
  # First publish to this branch (e.g. ota-office): seed from HEAD, then
  # overwrite the payload. raw URLs work the same as the orphan layout.
  git -C "$ROOT" worktree add -q --detach "$WT" HEAD
fi
mkdir -p "$WT/firmware-lvgl"
cp "$FW/.pio/build/$PIO_ENV/firmware.bin" "$WT/firmware-lvgl/firmware.bin"
printf '%s\n' "$VER" > "$WT/firmware-lvgl/version.txt"
git -C "$WT" add firmware-lvgl
git -C "$WT" -c user.name="Al Amin" -c user.email="86960015+alaminsyd@users.noreply.github.com" \
  commit -q -m "OTA payload $VER ($BRANCH, $PIO_ENV)"
git -C "$WT" push -q -f origin HEAD:refs/heads/"$BRANCH"
git -C "$ROOT" worktree remove --force "$WT"
echo "Published OTA $VER ($PIO_ENV) to alaminsyd/halo $BRANCH."

cat <<EON
Next: flash the rest of the fleet?
- A HALO on <= $VER offers the update via its web page (/update) or
  MQTT command halo/<id>/cmd/update/install with payload INSTALL.
- USB (gamingpc COM3, both slots 0x10000 and 0x410000) is still the
  safe path for the office unit.
EON
