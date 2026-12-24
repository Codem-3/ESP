#!/bin/zsh
# Usage: esp32.sh upload <file.ino>  |  esp32.sh monitor
CLI="/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
BOARD="esp32:esp32:esp32:UploadSpeed=115200"
# Use the first USB board found (the port name differs between boards).
ports=(/dev/cu.(usbserial|wchusbserial|SLAB_USBtoUART|usbmodem)*(N))
PORT="${ESP_PORT:-$ports[1]}"

[[ -e "$PORT" ]] || { echo "Board not found. Check the USB cable."; exit 1; }

if [[ "$1" == upload ]]; then
  [[ "$2" == *.ino ]] || { echo "Open your .ino file first, then press Cmd+Shift+B again."; exit 1; }
  # arduino-cli needs a folder named like the sketch, so build from a temp copy.
  name="${2:t:r}"
  tmp="${TMPDIR:-/tmp}/esp32-build/$name"
  rm -rf "$tmp" && mkdir -p "$tmp" || exit 1
  cp "$2" "${2:h}"/*.(h|hpp|c|cpp)(N) "$tmp/" || exit 1
  "$CLI" compile --upload -p "$PORT" --fqbn "$BOARD" "$tmp" || exit 1
fi
exec "$CLI" monitor -p "$PORT" --config baudrate=115200
