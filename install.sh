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
#   bash install.sh --uninstall  remove that folder again
#
# The screen runs from the display's RAM only. Nothing is written to the
# keyboard's flash: switching the keyboard off and on brings back the stock
# screen. Run "Load Tiga Screen" (or the Mac app) to load it again.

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
SRC="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || true)"
if [ ! -f "$SRC/prebuilt/meletricks.elf" ]; then
	say "Downloading the project files..."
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

# ---- 4. Tools and firmware ---------------------------------------------------
cp "$SRC"/tools/*.py "$TIGA_HOME/tools/"
rm -f "$TIGA_HOME/tools/set_text.py" "$TIGA_HOME/tools/set_reminder.py"   # tools of older versions
cp "$SRC"/firmware/tools/TweakLoader/tweakloader.py "$SRC"/firmware/tools/TweakLoader/reloc.py \
   "$SRC"/firmware/tools/TweakLoader/thumb_asm.py "$SRC"/firmware/tools/TweakLoader/boards.py "$TIGA_HOME/tools/"
# One build per keyboard: meletricks.elf is for the Zoom75 TIGA.
cp "$SRC/prebuilt/meletricks.elf" "$SRC/prebuilt/meletricks-zoomtkldyna.elf" "$TIGA_HOME/firmware/"

# ---- 5. Bluetooth helper ----------------------------------------------------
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

# ---- 6. "Load Tiga Screen" shortcut -----------------------------------------
LOADER="$TIGA_HOME/Load Tiga Screen.command"
cat >"$LOADER" <<'LOAD'
#!/bin/bash
# Loads the Tiga screen onto the keyboard. Double-click after switching the keyboard on.
# Works out which keyboard is on and gives it its own firmware. With two on, it does both.
TIGA_HOME="$(cd "$(dirname "$0")" && pwd)"
LOG="$HOME/Library/Logs/TigaDisplay/ble-runner.log"
BLE="$TIGA_HOME/Tiga BLE.app"

# Run one of the Python tools with Bluetooth permission; its output lands in $LOG.
tool() {
	: > "$LOG"
	open -W -n "$BLE" --args "$TIGA_HOME/tools/$1" "${@:2}"
}

# load_board KEY: load the screen onto that keyboard.
load_board() {
	local board="$1" suffix title attempt
	# The Zoom75 TIGA has the plain file names (see tools/tiga_paths.py).
	case "$board" in
		zoom75tiga)  suffix="";        title="Zoom75 TIGA" ;;
		zoomtkldyna) suffix="-$board"; title="Zoom TKL Dyna" ;;
		*)           suffix="-$board"; title="$board" ;;
	esac
	local fw="$TIGA_HOME/firmware/meletricks$suffix.elf"
	local loaded="$TIGA_HOME/firmware/meletricks$suffix.loaded.elf"
	echo "Loading the Tiga screen onto your $title (about 2 minutes). Keep it on and near this Mac."
	# Save the settings and typing stats of the screen that is running now (if it
	# is ours) to this keyboard's backup file; they are put back after the load.
	if [ -f "$loaded" ]; then
		tool get_vars.py --board "$board"
		grep -q "^vars g_" "$LOG" && echo "Saved your settings and stats."
	fi
	for attempt in 1 2 3; do
		tool tweakloader.py upload "$fw" --board "$board" --verify
		if grep -q "is LIVE" "$LOG"; then
			cp "$fw" "$loaded"
			if [ -f "$TIGA_HOME/backup$suffix.txt" ]; then
				sleep 3
				tool restore.py --board "$board"
				grep -q "^restored" "$LOG" && echo "Put your settings and stats back." \
					|| echo "Could not put the settings and stats back: $(tail -1 "$LOG")"
			fi
			echo "Done: the Tiga screen is running on your $title."
			return 0
		fi
		echo "Attempt $attempt did not finish: $(tail -1 "$LOG")"
		sleep 4
	done
	echo "Could not load the screen onto your $title. If the keyboard screen froze, switch the"
	echo "keyboard off and on and try again."
	return 1
}

echo "Looking for your keyboard..."
boards=""
for attempt in 1 2 3; do
	tool find_keyboards.py
	boards="$(sed -n 's/^keyboard //p' "$LOG")"
	[ -z "$boards" ] || break
	sleep 2
done
if [ -z "$boards" ]; then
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
status=0
for board in $boards; do
	load_board "$board" || status=1
done
exit $status
LOAD
chmod +x "$LOADER"

say "Installed in $TIGA_HOME"

# ---- 7. Load it --------------------------------------------------------------
if [ "${1:-}" = "--no-load" ]; then
	echo "Load the screen later by double-clicking \"Load Tiga Screen\" in that folder."
	exit 0
fi
say "Now loading the screen onto the keyboard."
echo "The first time, macOS asks whether \"Tiga BLE\" may use Bluetooth: click Allow."
"$LOADER"
