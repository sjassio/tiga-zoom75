#!/bin/bash
# Tiga Zoom75 screen installer for macOS.
#
# Sets up everything needed to load the custom screen onto the display of a
# Meletrix Zoom75 TIGA or Zoom TKL Dyna, then loads it. No Homebrew, no Xcode: it uses "uv"
# (a single small program from astral.sh) to fetch Python and the Bluetooth
# libraries into one folder:
#
#     ~/Library/Application Support/Tiga
#
# Usage:
#   bash install.sh            install (or update) and load the screen
#   bash install.sh --no-load  install only
#   bash install.sh --check    install, then only read from the keyboard to see which
#                              firmware fits it (nothing is loaded)
#   bash install.sh --forget-pin  install, load, and switch off the PIN that the screen
#                              asks for (switch the keyboard off and on first)
#   bash install.sh --uninstall  remove that folder again
#
# The screen runs from the display's RAM only: switching the keyboard off and on
# brings back the stock screen. Only the typing stats, the page and the PIN are kept in
# the display's flash, in an empty part of it. Run "Load Tiga Screen" (or the Mac app) to
# load it again.

set -euo pipefail

REPO="sjassio/tiga-zoom75"
TIGA_HOME="${TIGA_HOME:-$HOME/Library/Application Support/Tiga}"
LOG="$HOME/Library/Logs/TigaDisplay/ble-runner.log"
# No Keystone: the loader has its own small assembler (thumb_asm.py), because
# keystone-engine has no Apple Silicon build and failed to load there.
PY_PACKAGES=(bleak pyelftools capstone pillow)

say()  { printf '\n\033[1m%s\033[0m\n' "$*"; }
fail() { printf '\n\033[31mError:\033[0m %s\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = "Darwin" ] || fail "this installer is for macOS."

if [ "${1:-}" = "--uninstall" ]; then
	rm -rf "$TIGA_HOME"
	say "Removed $TIGA_HOME"
	exit 0
fi

# ---- 1. The project files ---------------------------------------------------
# Run from a downloaded copy of the repository, or fetch one.
FETCHED=""
SRC="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || true)"
if [ ! -f "$SRC/prebuilt/meletricks.elf" ]; then
	say "Downloading the project files..."
	FETCHED=1
	TMP="$(mktemp -d)"
	trap 'rm -rf "$TMP"' EXIT
	curl -fsSL "https://github.com/$REPO/archive/refs/heads/main.tar.gz" | tar -xz -C "$TMP"
	SRC="$(echo "$TMP"/*)"
	[ -f "$SRC/prebuilt/meletricks.elf" ] || fail "download did not contain the firmware."
fi

# ---- 2. uv (fetches Python) -------------------------------------------------
UV="$(command -v uv || true)"
[ -n "$UV" ] || [ ! -x "$HOME/.local/bin/uv" ] || UV="$HOME/.local/bin/uv"
if [ -z "$UV" ]; then
	say "Installing uv (from astral.sh) into ~/.local/bin..."
	curl -LsSf https://astral.sh/uv/install.sh | env UV_NO_MODIFY_PATH=1 sh
	UV="$HOME/.local/bin/uv"
fi
[ -x "$UV" ] || fail "uv could not be installed."

# ---- 3. Python with the Bluetooth libraries --------------------------------
say "Setting up Python in $TIGA_HOME/venv (first time: a minute or two)..."
mkdir -p "$TIGA_HOME/tools" "$TIGA_HOME/firmware" "$(dirname "$LOG")"
[ -x "$TIGA_HOME/venv/bin/python" ] || "$UV" venv --quiet --python 3.12 "$TIGA_HOME/venv"
"$UV" pip install --quiet --python "$TIGA_HOME/venv/bin/python" "${PY_PACKAGES[@]}"

# ---- 4. Your own screensaver (optional) --------------------------------------
# With a custom-saver folder in $TIGA_HOME (a logo.png, or .c files) the firmware is
# built here, with that added, instead of using the prebuilt one. See the README. In a
# temporary folder, so it never ends up in the project. Before anything is replaced:
# when it fails, what was installed stays.
CUSTOM="$TIGA_HOME/custom-saver"
PREBUILT="$SRC/prebuilt"
if [ -d "$CUSTOM" ]; then
	say "Found your own screensaver: building the screen with it..."
	BUILD="$(mktemp -d)"
	trap 'rm -rf "$BUILD"; [ -z "$FETCHED" ] || rm -rf "$TMP"' EXIT
	mkdir "$BUILD/saver" "$BUILD/firmware" "$BUILD/prebuilt"
	if ls "$CUSTOM"/*.c >/dev/null 2>&1; then
		cp "$CUSTOM"/*.c "$BUILD/saver/"
		cp "$CUSTOM"/*.h "$BUILD/saver/" 2>/dev/null || true
	elif [ -f "$CUSTOM/logo.png" ]; then
		"$TIGA_HOME/venv/bin/python" "$SRC/tools/make_custom_saver.py" "$CUSTOM/logo.png" "$BUILD/saver" \
			|| fail "your logo cannot be used (see above). Nothing was changed."
	else
		fail "there is no logo.png in $CUSTOM. Put one there, or remove that folder for the penguin only. Nothing was changed."
	fi
	PATH="$PATH:/opt/homebrew/bin:/usr/local/bin"
	command -v arm-none-eabi-gcc >/dev/null && make --version >/dev/null 2>&1 \
		|| fail "building with your own screensaver needs two free tools. Install them with
  xcode-select --install
  brew install arm-none-eabi-gcc     (Homebrew: https://brew.sh)
and run this again. Nothing was changed."
	(cd "$SRC/firmware" && tar -cf - --exclude ./build .) | tar -xf - -C "$BUILD/firmware"
	if ! make -C "$BUILD/firmware" -j4 CUSTOM_SAVER="$BUILD/saver" >"$BUILD/log" 2>&1; then
		cp "$BUILD/log" "$(dirname "$LOG")/build.log"
		grep -iE "error|too big" "$BUILD/log" | head -5 >&2 || true
		fail "the build with your own screensaver failed. Nothing was changed. Details: $(dirname "$LOG")/build.log"
	fi
	PREBUILT="$BUILD/prebuilt"
	strip_to() { arm-none-eabi-objcopy --strip-debug "$BUILD/firmware/build/$1-custom/meletricks.elf" "$PREBUILT/$2"; }
	strip_to zoom75tiga meletricks.elf
	strip_to zoomtkldyna meletricks-zoomtkldyna.elf
	strip_to zoomtkldyna2 meletricks-zoomtkldyna2.elf
fi

# ---- 5. Tools and firmware ---------------------------------------------------
cp "$SRC"/tools/*.py "$TIGA_HOME/tools/"
rm -f "$TIGA_HOME/tools/set_text.py" "$TIGA_HOME/tools/set_reminder.py"   # tools of older versions
cp "$SRC"/firmware/tools/TweakLoader/tweakloader.py "$SRC"/firmware/tools/TweakLoader/reloc.py \
   "$SRC"/firmware/tools/TweakLoader/thumb_asm.py "$SRC"/firmware/tools/TweakLoader/boards.py \
   "$SRC"/firmware/tools/TweakLoader/access.py "$TIGA_HOME/tools/"
# meletricks.elf is for the Zoom75 TIGA. The Dyna comes with two versions of its own
# firmware, so it has two builds; the loader picks the one that fits.
cp "$PREBUILT/meletricks.elf" "$PREBUILT/meletricks-zoomtkldyna.elf" \
   "$PREBUILT/meletricks-zoomtkldyna2.elf" "$TIGA_HOME/firmware/"

# ---- 6. Bluetooth helper ----------------------------------------------------
# macOS only lets an app with a Bluetooth usage description use Bluetooth, and
# asks the user once. This tiny app runs the Python tools under that permission.
BLE="$TIGA_HOME/Tiga BLE.app"
rm -rf "$BLE"
mkdir -p "$BLE/Contents/MacOS"
cat >"$BLE/Contents/MacOS/runner" <<'RUNNER'
#!/bin/sh
# Runs a Tiga Python tool with this app's Bluetooth permission; output goes to the log.
HERE="$(cd "$(dirname "$0")/../../.." && pwd)"
mkdir -p "$HOME/Library/Logs/TigaDisplay"
exec "$HERE/venv/bin/python" -u "$@" > "$HOME/Library/Logs/TigaDisplay/ble-runner.log" 2>&1
RUNNER
chmod +x "$BLE/Contents/MacOS/runner"
cat >"$BLE/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleName</key><string>Tiga BLE</string>
	<key>CFBundleIdentifier</key><string>local.tiga-ble</string>
	<key>CFBundleExecutable</key><string>runner</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleVersion</key><string>1</string>
	<key>LSUIElement</key><true/>
	<key>NSBluetoothAlwaysUsageDescription</key>
	<string>Tiga BLE loads and updates the screen of your Zoom keyboard over Bluetooth.</string>
</dict>
</plist>
PLIST
codesign --force --sign - "$BLE" >/dev/null 2>&1 || true

# ---- 7. "Load Tiga Screen" shortcut -----------------------------------------
LOADER="$TIGA_HOME/Load Tiga Screen.command"
cat >"$LOADER" <<'LOAD'
#!/bin/bash
# Loads the Tiga screen onto the keyboard. Double-click after switching the keyboard on.
# Works out which keyboard is on and gives it its own firmware. With two on, it does both.
# Asks once whether a keyboard it finds is yours; "--choose" forgets that answer.
# "--forget-pin" also switches off the PIN the screen asks for.
TIGA_HOME="$(cd "$(dirname "$0")" && pwd)"
LOG="$HOME/Library/Logs/TigaDisplay/ble-runner.log"
HISTORY="$HOME/Library/Logs/TigaDisplay/history.log"   # every run; $LOG has only the last
BLE="$TIGA_HOME/Tiga BLE.app"
if [ -f "$HISTORY" ] && [ "$(wc -c < "$HISTORY")" -gt 2000000 ]; then
	tail -c 1000000 "$HISTORY" > "$HISTORY.new" && mv "$HISTORY.new" "$HISTORY"
fi

# Run one of the Python tools with Bluetooth permission; its output lands in $LOG.
tool() {
	: > "$LOG"
	open -W -n "$BLE" --args "$TIGA_HOME/tools/$1" "${@:2}"
	{ echo "=== $(date '+%Y-%m-%d %H:%M:%S') $*"; cat "$LOG"; } >> "$HISTORY"
}

# Set $suffix, $title and $builds for a board key.
# The Zoom75 TIGA has the plain file names (see tools/tiga_paths.py).
describe() {
	case "$1" in
		zoom75tiga)  suffix="";        title="Zoom75 TIGA";   builds=(meletricks.elf) ;;
		zoomtkldyna) suffix="-$1"; title="Zoom TKL Dyna"
		             builds=(meletricks-zoomtkldyna2.elf meletricks-zoomtkldyna.elf) ;;
	esac
}

# What you type on the keyboard for its screen, such as the PIN, arrives here as well:
# do not show it, and throw it away afterwards.
typing_hide() { { stty -echo < /dev/tty; } 2>/dev/null && hidden=1; }
typing_show() {
	[ -n "${hidden:-}" ] || return 0
	"$TIGA_HOME/venv/bin/python" -c 'import termios; termios.tcflush(open("/dev/tty"), termios.TCIFLUSH)' 2>/dev/null
	{ stty echo < /dev/tty; } 2>/dev/null
	hidden=""
}

# Show how far the upload is while the tool runs: it takes minutes, and the
# keyboard keeps its original screen until the end. Stops when killed.
progress() {
	local now last="" asked=""
	while :; do
		if [ -z "$asked" ] && grep -q "^Press Fn+Enter" "$LOG"; then
			grep "^Press Fn+Enter" "$LOG"
			asked=1
		fi
		now="$(sed -n '/Uploading .text/,/Uploading .fr/s/^ *\([0-9]*%\)\.\.\..*/\1/p' "$LOG" | tail -1)"
		if [ -n "$now" ] && [ "$now" != "$last" ]; then
			echo "  $now"
			last="$now"
		fi
		sleep 1
	done
}

# load_board KEY ADDRESS: load the screen onto that keyboard.
load_board() {
	local board="$1" address="$2" attempt suffix title builds watcher
	describe "$board"
	builds=("${builds[@]/#/$TIGA_HOME/firmware/}")
	local loaded="$TIGA_HOME/firmware/meletricks$suffix.loaded.elf"
	echo "Loading the Tiga screen onto your $title (2 to 4 minutes). Keep it on and near this Mac."
	echo "The original screen stays until the load is complete."
	# Save the settings and typing stats of the screen that is running now (if it
	# is ours) to this keyboard's backup file; they are put back after the load.
	if [ -f "$loaded" ]; then
		tool get_vars.py --board "$board"
		grep -q "^vars g_" "$LOG" && echo "Saved your settings and stats."
	fi
	for attempt in 1 2 3; do
		: > "$LOG"
		progress &
		watcher=$!
		typing_hide
		tool tweakloader.py upload "${builds[@]}" --device "$address" \
			--verify --loaded-copy "$loaded" ${forget:+"$forget"}
		typing_show
		kill "$watcher" 2>/dev/null
		wait "$watcher" 2>/dev/null
		if grep -q "is LIVE" "$LOG"; then
			grep "^Load check: " "$LOG" || true
			if [ -f "$TIGA_HOME/backup$suffix.txt" ]; then
				sleep 3
				tool restore.py --board "$board"
				grep -q "^restored" "$LOG" && echo "Put your settings and stats back." \
					|| echo "Could not put the settings and stats back: $(tail -1 "$LOG")"
			fi
			echo "Done: the Tiga screen is running on your $title."
			return 0
		fi
		if grep -q "Refused, nothing was written" "$LOG"; then
			grep "Refused, nothing was written" "$LOG"
			return 1
		fi
		echo "Attempt $attempt did not finish: $(tail -1 "$LOG")"
		sleep 4
	done
	echo "Could not load the screen onto your $title. If the keyboard screen froze, switch the"
	echo "keyboard off and on and try again."
	return 1
}

trap 'kill $(jobs -p) 2>/dev/null; typing_show' EXIT

# confirm TITLE ADDRESS SIGNAL: is this the user's own keyboard?
confirm() {
	echo
	echo "Found a $1:"
	echo "    Bluetooth address  $2"
	echo "    signal             $3 dBm (closer to 0 is nearer)"
	[ "$3" -ge -70 ] || echo "    That signal is weak for a keyboard next to this Mac: it may be someone else's."
	echo "Not sure? Answer n, switch your keyboard off and run this again. If the same address"
	echo "still shows up, it is not yours."
	local answer=""
	# Not stdin: that is the script itself with "curl ... | bash".
	printf 'Is this your keyboard? [y/N] '
	{ read -r answer < /dev/tty; } 2>/dev/null || true
	case "$answer" in y|Y|yes|Yes|YES) return 0 ;; *) return 1 ;; esac
}

mode="${1:-}"   # --choose, --check or --forget-pin
forget=""
[ "$mode" != "--forget-pin" ] || forget="$mode"
[ "$mode" != "--choose" ] || rm -f "$TIGA_HOME"/device.txt "$TIGA_HOME"/device-*.txt

echo "Looking for your keyboard..."
found=""
for attempt in 1 2 3; do
	tool find_keyboards.py
	found="$(sed -n 's/^keyboard //p' "$LOG")"
	[ -z "$found" ] || break
	sleep 2
done
if [ -z "$found" ]; then
	if ! grep -q "no supported keyboard found" "$LOG"; then
		echo "Could not search over Bluetooth: $(tail -1 "$LOG")"
		echo "Is Bluetooth on, and did you allow \"Tiga BLE\" to use it"
		echo "(System Settings > Privacy & Security > Bluetooth)?"
		exit 1
	fi
	echo "Your Mac could not find the screen of a Zoom75 TIGA or Zoom TKL Dyna. The screen is a"
	echo "Bluetooth device of its own, and it is probably hidden because something else is"
	echo "connected to it."
	echo "  1. Quit or disconnect everything that may use the screen: the Tiga Display app, a web"
	echo "     tool in Chrome, an app on your phone."
	echo "  2. Switch the keyboard off and on."
	echo "  3. Double-click \"Load Tiga Screen\" again right away. It is in this folder:"
	echo "     $TIGA_HOME"
	exit 1
fi
# Decide first, then load. A keyboard confirmed before is not asked about again;
# one with the same name but another address is.
todo=""
for board in $(echo "$found" | cut -d' ' -f1 | sort -u); do
	describe "$board"
	chosen="$TIGA_HOME/device$suffix.txt"
	own="$(cat "$chosen" 2>/dev/null || true)"
	if [ -n "$own" ] && echo "$found" | grep -q "^$board $own "; then
		todo="$todo $board/$own"
		continue
	fi
	while read -r _ address signal <&3; do
		if confirm "$title" "$address" "$signal"; then
			echo "$address" > "$chosen"
			todo="$todo $board/$address"
			break
		fi
	done 3<<< "$(echo "$found" | grep "^$board ")"
done
if [ -z "$todo" ]; then
	echo
	echo "Nothing was loaded."
	exit 1
fi
if [ "$mode" = "--check" ]; then
	for item in $todo; do
		describe "${item%%/*}"
		report="$TIGA_HOME/check-${item%%/*}.txt"
		echo "Reading from your $title. Nothing is loaded or changed. This takes a minute or two."
		progress &
		watcher=$!
		tool check_layout.py --device "${item#*/}"
		kill "$watcher" 2>/dev/null
		wait "$watcher" 2>/dev/null
		cp "$LOG" "$report"
		sed -n 's/^result /  /p' "$LOG"
		grep -q "^complete" "$LOG" || echo "The check did not finish: $(tail -1 "$LOG")"
		echo "Full report: $report"
	done
	exit 0
fi
status=0
for item in $todo; do
	load_board "${item%%/*}" "${item#*/}" || status=1
done
exit $status
LOAD
chmod +x "$LOADER"

say "Installed in $TIGA_HOME"

# ---- 8. Load it --------------------------------------------------------------
if [ "${1:-}" = "--no-load" ]; then
	echo "Load the screen later by double-clicking \"Load Tiga Screen\" in that folder."
	exit 0
fi
if [ "${1:-}" = "--check" ]; then
	rm -f "$TIGA_HOME"/check-*.txt
	"$LOADER" --check
	# Next to the project files too, when run from a copy of the repository.
	[ -n "$FETCHED" ] || cp "$TIGA_HOME"/check-*.txt "$SRC/" 2>/dev/null || true
	exit 0
fi
say "Now loading the screen onto the keyboard."
echo "The first time, macOS asks whether \"Tiga BLE\" may use Bluetooth: click Allow."
if [ "${1:-}" = "--forget-pin" ]; then "$LOADER" --forget-pin; else "$LOADER"; fi
