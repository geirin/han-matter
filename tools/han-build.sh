#!/usr/bin/env bash
# Build the HAN reader firmware (here or on a Linux build host), and flash or update it.
#
# Works on one machine as well: leave BUILDER empty to build in firmware/ here, and USB_HOST empty
# to flash over USB here. A separate build host and USB host are optional (see README.md).
#
#   tools/han-build.sh [options] [board]
#
#   board           file in firmware/boards/ without .defaults (default: beetle)
#   -b, --build     sync and build only (default)
#   -u, --usb       build, fetch the image and flash over USB (on this Mac, or on USB_HOST)
#   -o, --ota       build and update over the network (Thread), no USB
#   -l, --logs      show the device log over the network, no build
#   -i, --info      show version, uptime and addresses from the device, no build
#   -d, --device H  device address for --ota/--logs/--info (default: DEVICE_<board> in han-build.local)
#   -f, --force     flash/update even if nothing changed since the last upload
#   -e, --erase     with --usb: erase the whole flash first (wipes the Matter pairing)
#   -p, --port DEV  serial port (default: the only /dev/cu.usbmodem*, or USB_HOST_PORT)
#
# The configuration is sdkconfig.defaults + boards/<board>.defaults + the OTA token, and the
# sdkconfig is regenerated from them when they change: change settings in those files, not in
# menuconfig. Each board has its own build directory (build-<board>) on the build host.
#
# --ota and --usb are skipped when firmware/ and the options are unchanged since the last
# successful upload of the same board (use -f).
#
# --usb writes the bootloader, partition table and app (flash_args). NVS is not touched, so the
# Matter pairing survives; --erase wipes it. The first flash after enabling app rollback must be
# over USB, because OTA does not update the bootloader.
#
# --ota, --logs and --info (token required) talk to the device directly from this Mac over IPv6
# (through the Thread border router). The build host does not need to reach the device.
set -euo pipefail

# --- settings ------------------------------------------------------------------------------
# Defaults. Put your own values in tools/han-build.local (same variable names); that file is
# ignored by git, so host names, addresses and the token stay out of the repository.
BUILDER=""                                            # empty = build here; else e.g. user@buildhost
REMOTE_DIR="han-matter"                               # firmware dir on the build host (relative to ~)
REMOTE_ENV=". ~/esp/esp-idf/export.sh >/dev/null && . ~/esp/esp-matter/export.sh >/dev/null"  # ESP-IDF + esp-matter
LOCAL_DIR="$(cd "$(dirname "$0")/.." && pwd)"         # this repository
LOCAL_OUT="$HOME/build/han-matter"                           # where the images are copied
BAUD=460800
USB_HOST=""                                           # empty = USB on this Mac, else e.g. user@pi.local
USB_HOST_DIR="han-build"                              # on USB_HOST, relative to ~
USB_HOST_PORT="/dev/ttyACM0"
# shellcheck disable=SC2088  # expanded on USB_HOST, not here
USB_HOST_ESPTOOL="~/esptool/bin/esptool"
USB_HOST_TMUX=""                                      # tmux session with a serial log to stop/restart
NET_TOKEN=""                                          # openssl rand -hex 16 (log, /info and /ota)
LOG_PORT=2323
OTA_PORT=8070
LOCAL_SETTINGS="$(dirname "$0")/han-build.local"
# shellcheck source=/dev/null
[[ -f "$LOCAL_SETTINGS" ]] && source "$LOCAL_SETTINGS"
[[ -z "$NET_TOKEN" && -n "${OTA_TOKEN:-}" ]] && NET_TOKEN="$OTA_TOKEN"   # older name
# -------------------------------------------------------------------------------------------

mode=build
erase=0
port=""
device=""
force=0
board="beetle"

while [[ $# -gt 0 ]]; do
  case "$1" in
    -b|--build) mode=build ;;
    -u|--usb)   mode=usb ;;
    -o|--ota)   mode=ota ;;
    -l|--logs)  mode=logs ;;
    -i|--info)  mode=info ;;
    -e|--erase) erase=1 ;;
    -p|--port)  port="$2"; shift ;;
    -d|--device) device="$2"; shift ;;
    -f|--force) force=1 ;;
    -h|--help)  sed -n '2,32p' "$0"; exit 0 ;;
    -*) echo "Unknown option: $1" >&2; exit 1 ;;
    *)  board="${1%.defaults}" ;;
  esac
  shift
done

FW="$LOCAL_DIR/firmware"
[[ -f "$FW/boards/$board.defaults" ]] || { echo "Not found: firmware/boards/$board.defaults" >&2; exit 1; }
OUT="$LOCAL_OUT/$board"
BUILD="build-$board"

if [[ -z "$device" ]]; then
  var="DEVICE_${board//-/_}"
  device="${!var:-}"
fi
url_host() {  # IPv6 literals need brackets in URLs
  if [[ "$device" == *:* ]]; then echo "[$device]"; else echo "$device"; fi
}
need_device() {
  [[ -n "$device" ]] && return
  echo "No device address. Set DEVICE_${board//-/_} in tools/han-build.local or use -d." >&2
  echo "Use the device's fd.. address that is not inside the Thread mesh prefix: from Home Assistant" >&2
  echo "(Matter Server), or from the log line 'Thread address ...' after joining Thread." >&2
  exit 1
}

# --- modes that do not build ------------------------------------------------------------------
if [[ "$mode" == logs ]]; then
  need_device
  [[ -n "$NET_TOKEN" ]] || { echo "NET_TOKEN is not set in tools/han-build.local" >&2; exit 1; }
  echo "==> Log from $device:$LOG_PORT (Ctrl+C to stop; reconnects after a restart)"
  trap 'echo; exit 0' INT
  while true; do
    # A restarting device never closes the old connection, and nc (macOS) waits forever
    # on the dead socket, -w or not. The device logs at least once a minute ("Last
    # minute: ..."), so a small Python client gives up after 90 s of silence instead.
    rc=0
    python3 - "$device" "$LOG_PORT" "$NET_TOKEN" <<'PY' || rc=$?
import socket, sys
host, port, token = sys.argv[1], int(sys.argv[2]), sys.argv[3]
try:
    s = socket.create_connection((host, port), timeout=15)
    s.sendall((token + "\n").encode())
    s.settimeout(90)
    while True:
        data = s.recv(4096)
        if not data:
            break
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()
except KeyboardInterrupt:
    sys.exit(130)
except OSError as e:
    print(f"--- {e} ---")
PY
    [[ $rc -eq 130 ]] && { echo; exit 0; }
    echo "--- disconnected or silent for 90 s, reconnecting in 3 s ---"
    sleep 3
  done
fi
if [[ "$mode" == info ]]; then
  need_device
  curl -sS --max-time 20 -H "X-Token: $NET_TOKEN" "http://$(url_host):$OTA_PORT/info"
  exit 0
fi

# --- skip when nothing changed since the last upload ------------------------------------------
state_file="$LOCAL_OUT/.last-upload-$board"
# Git version of this build, shown in /info as "git". Only net_tools.cpp includes it,
# so a new commit does not rebuild anything else.
if [[ "$mode" == build || "$mode" == ota || "$mode" == usb ]]; then
  git_ver=$(git -C "$LOCAL_DIR" describe --always --tags --dirty 2>/dev/null || echo unknown)
  info_h="$FW/main/build_info.h"
  line="#define HAN_GIT_VERSION \"$git_ver\""
  [[ -f "$info_h" && "$(cat "$info_h")" == "$line" ]] || echo "$line" > "$info_h"
fi
source_hash() {
  {
    printf '%s\n' "$board" "$NET_TOKEN"
    (cd "$FW" && find . -type f -not -path './build*' -not -path './managed_components/*' \
       -not -name 'sdkconfig' -not -name 'sdkconfig.old' -not -name '.DS_Store' | LC_ALL=C sort | xargs shasum)
  } | shasum | cut -d' ' -f1
}
if [[ "$mode" == ota || "$mode" == usb ]]; then
  current_hash=$(source_hash)
  if [[ $force -eq 0 && -f "$state_file" && "$(cat "$state_file")" == "$current_hash" ]]; then
    echo "Nothing changed since the last upload of $board; not building. Use -f to force, -l for logs."
    exit 0
  fi
fi
mark_uploaded() { mkdir -p "$LOCAL_OUT"; echo "$current_hash" > "$state_file"; }

# --- sync and build ---------------------------------------------------------------------------
# Images are signed (firmware/sdkconfig.defaults, "Signed updates"). The key is not in git.
KEY="$FW/keys/ota-signing-key.pem"
if [[ ! -f "$KEY" ]]; then
  echo "Missing signing key $KEY. Restore it from your backup, or for a new device create one:" >&2
  echo "  mkdir -p '$FW/keys' && openssl genrsa -out '$KEY' 3072 && chmod 600 '$KEY'" >&2
  echo "A device running firmware signed with another key only takes updates over USB." >&2
  exit 1
fi
# BUILDER empty (or "local"): build in firmware/ on this machine, no ssh or sync.
if [[ -z "$BUILDER" || "$BUILDER" == local ]]; then
  local_build=1
  BDIR="$FW"
  on_builder() { bash -c "$1"; }
  builder_bash() { bash -s -- "$@"; }
else
  local_build=0
  BDIR="$REMOTE_DIR"
  on_builder() { ssh "$BUILDER" "$1"; }
  builder_bash() { ssh "$BUILDER" bash -s -- "$@"; }
  echo "==> Sync firmware/ to $BUILDER:$REMOTE_DIR"
  rsync -a --exclude '/build*/' --exclude '/managed_components/' --exclude '/sdkconfig' --exclude '/sdkconfig.old' \
    --exclude '.DS_Store' "$FW/" "$BUILDER:$REMOTE_DIR/"
fi

echo "==> Build $board"
# The token goes into a defaults file in the board's build directory on the build host only.
# The sdkconfig is regenerated whenever the defaults (or the token) change.
builder_bash "$BDIR" "$BUILD" "$board" "$NET_TOKEN" <<'REMOTE'
set -euo pipefail
dir=$1; build=$2; board=$3; token=$4
cd ~ && cd "$dir"                 # relative to ~ on a build host, absolute for a local build
mkdir -p "$build"
printf 'CONFIG_HAN_NET_TOKEN="%s"\n' "$token" > "$build/sdkconfig.local"
defaults="sdkconfig.defaults;boards/$board.defaults;$build/sdkconfig.local"
hash=$(cat sdkconfig.defaults "boards/$board.defaults" "$build/sdkconfig.local" | shasum | cut -d' ' -f1)
if [[ ! -f "$build/sdkconfig" || "$(cat "$build/.defaults-hash" 2>/dev/null)" != "$hash" ]]; then
  echo "    (configuration changed: regenerating $build/sdkconfig)"
  rm -f "$build/sdkconfig"
fi
REMOTE
on_builder "$REMOTE_ENV && cd ~ && cd $(printf %q "$BDIR") && idf.py -B $BUILD -D SDKCONFIG=$BUILD/sdkconfig \
  -D SDKCONFIG_DEFAULTS='sdkconfig.defaults;boards/$board.defaults;$BUILD/sdkconfig.local' build && \
  cat sdkconfig.defaults boards/$board.defaults $BUILD/sdkconfig.local | shasum | cut -d' ' -f1 > $BUILD/.defaults-hash"

[[ "$mode" == build ]] && { echo "==> Built $board"; exit 0; }

echo "==> Fetch the image to $OUT"
mkdir -p "$OUT"
if [[ $local_build -eq 1 ]]; then src="$FW/$BUILD/./"; else src="$BUILDER:$REMOTE_DIR/$BUILD/./"; fi
rsync -aR "$src"{flash_args,han-matter.bin,ota_data_initial.bin,bootloader/bootloader.bin,partition_table/partition-table.bin} "$OUT/"

case "$mode" in
  ota)
    need_device
    [[ -n "$NET_TOKEN" ]] || { echo "NET_TOKEN is not set in tools/han-build.local" >&2; exit 1; }
    bin="$OUT/han-matter.bin"
    size=$(wc -c < "$bin" | tr -d ' ')
    # The image's app description (esp_app_desc_t) starts at byte 32 of the file:
    # version at +16, time at +80, date at +96, ELF SHA-256 at +144.
    bin_str() { dd if="$bin" bs=1 skip="$1" count="$2" 2>/dev/null | tr -d '\0'; }
    json_str() { sed -n "s/.*\"$1\":\"\([^\"]*\)\".*/\1/p" <<< "$2"; }
    new_version=$(bin_str 48 32)
    new_built="$(bin_str 128 16) $(bin_str 112 16)"
    new_sha=$(od -An -tx1 -j 176 -N 32 "$bin" | tr -d ' \n')
    old_info=$(curl -sS --fail --max-time 10 -H "X-Token: $NET_TOKEN" "http://$(url_host):$OTA_PORT/info" 2>/dev/null || true)
    old_part=$(json_str partition "$old_info")
    # The build time in the image is only updated when ESP-IDF recompiles esp_app_desc.c,
    # so it is not shown; the ELF SHA-256 identifies the build.
    echo "==> Uploading version $new_version, git $git_ver, image ${new_sha:0:12}"
    if [[ -n "$old_info" ]]; then
      old_sha=$(json_str elf_sha256 "$old_info")
      echo "    device now runs $(json_str version "$old_info"), git $(json_str git "$old_info"), image ${old_sha:0:12}, from ${old_part:-?}"
    fi
    echo "==> Update $device over the network ($((size / 1024)) kB; Thread is slow, this takes minutes)"
    curl --fail-with-body -sS --max-time 1800 -H "X-Token: $NET_TOKEN" \
      -H 'Content-Type: application/octet-stream' --data-binary "@$OUT/han-matter.bin" \
      "http://$(url_host):$OTA_PORT/ota"
    mark_uploaded
    echo "==> Waiting for the device to come back"
    for _ in $(seq 1 40); do
      sleep 5
      if info=$(curl -sS --fail --max-time 5 -H "X-Token: $NET_TOKEN" "http://$(url_host):$OTA_PORT/info" 2>/dev/null); then
        echo "$info"
        sha=$(json_str elf_sha256 "$info")
        part=$(json_str partition "$info")
        if [[ -n "$sha" ]]; then
          ok=0; [[ "$sha" == "$new_sha" ]] && ok=1
        else  # firmware without elf_sha256 in /info
          ok=0; [[ "$(json_str version "$info")" == "$new_version" && "$(json_str built "$info")" == "$new_built" ]] && ok=1
        fi
        if [[ $ok -eq 1 ]]; then
          echo "==> OK: the device runs the uploaded image ($new_version, git $(json_str git "$info"), image ${new_sha:0:12}, ${part:-?})"
          echo "    It is marked valid once it is attached to Thread; otherwise it rolls back after 5 minutes."
          exit 0
        fi
        echo "==> WRONG IMAGE: the device runs $(json_str version "$info"), git $(json_str git "$info"), image ${sha:0:12}, from ${part:-?}." >&2
        [[ -n "$old_part" && "$part" == "$old_part" ]] && echo "    Same partition as before: the new image did not boot and was rolled back. Check the log (-l)." >&2
        exit 1
      fi
    done
    echo "No answer after 200 s. Check the log (-l). A failed new image rolls back after 5 minutes." >&2
    exit 1
    ;;
  usb)
    if [[ -n "$USB_HOST" ]]; then
      [[ -n "$port" ]] || port="$USB_HOST_PORT"
      echo "==> Copy to $USB_HOST:$USB_HOST_DIR/$board"
      rsync -a "$OUT/" "$USB_HOST:$USB_HOST_DIR/$board/"
      has_log=0
      if [[ -n "$USB_HOST_TMUX" ]] && ssh "$USB_HOST" "tmux has-session -t $USB_HOST_TMUX 2>/dev/null"; then
        has_log=1
        ssh "$USB_HOST" "tmux send-keys -t $USB_HOST_TMUX C-c"
      fi
      if [[ $erase -eq 1 ]]; then
        echo "==> Erase flash on $USB_HOST:$port"
        ssh "$USB_HOST" "$USB_HOST_ESPTOOL --chip esp32c6 -p $port erase_flash"
      fi
      echo "==> Flash $USB_HOST:$port"
      ssh "$USB_HOST" "cd $USB_HOST_DIR/$board && $USB_HOST_ESPTOOL --chip esp32c6 -p $port -b $BAUD write_flash @flash_args"
      mark_uploaded
      if [[ $has_log -eq 1 ]]; then
        sleep 2
        # ~/han-log.sh is the timestamped serial log loop (see README); else repeat the last command
        ssh "$USB_HOST" "if [ -x ~/han-log.sh ]; then tmux send-keys -t $USB_HOST_TMUX '~/han-log.sh' Enter; \
          else tmux send-keys -t $USB_HOST_TMUX Up Enter; fi"
        echo "==> Serial log restarted in tmux session '$USB_HOST_TMUX' on $USB_HOST"
      fi
    else
      if [[ -z "$port" ]]; then
        ports=(/dev/cu.usbmodem*)
        [[ -e "${ports[0]}" ]] || { echo "No /dev/cu.usbmodem* found; is the board connected?" >&2; exit 1; }
        [[ ${#ports[@]} -eq 1 ]] || { echo "Several ports: ${ports[*]} - use --port" >&2; exit 1; }
        port="${ports[0]}"
      fi
      if [[ $erase -eq 1 ]]; then
        echo "==> Erase flash on $port"
        python3 -m esptool -p "$port" erase_flash
      fi
      echo "==> Flash $port"
      (cd "$OUT" && python3 -m esptool --chip esp32c6 -p "$port" -b "$BAUD" write_flash @flash_args)
      mark_uploaded
      echo "==> Done. Log over USB: python3 -m serial.tools.miniterm --raw --exit-char 24 $port 115200"
    fi
    ;;
esac
