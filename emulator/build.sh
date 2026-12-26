#!/bin/bash
# Builds emulator/tiga-emulator.html: the screen firmware compiled to WebAssembly,
# packed with page.html into one file that opens in any browser.
#
# Needs clang with wasm support and wasm-ld (Ubuntu: apt install clang lld; Mac:
# brew install llvm lld, and put $(brew --prefix llvm)/bin in front in PATH), and
# python3. Run it again after changing the firmware.
set -euo pipefail
cd "$(dirname "$0")"

FW=../firmware
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

# shim.c contains load_guard.c and the SDK's kbd_event.c.
SOURCES=(shim.c)
for f in "$FW"/app/*.c "$FW"/app/widgets/*.c "$FW"/app/screens/*.c \
         "$FW"/src/*.c "$FW"/src/widgets/*.c "$FW"/fonts/*.c; do
	[ "$(basename "$f")" = load_guard.c ] || SOURCES+=("$f")
done

# Settings and stats the page saves and puts back, like tools/get_vars.py.
EXPORTS=()
for v in g_kbd_layout g_clock_fg g_clock_bg g_clock_12h g_type_hold_ms g_type_fade_ms \
         g_sleep_idx g_focus_min g_type_echo g_wpm_avg_hours g_saver g_pet g_pages_off g_stats; do
	EXPORTS+=("-Wl,--export=$v")
done

clang --target=wasm32 -O2 -ffreestanding -fno-builtin -nostdlib -mbulk-memory \
	-DSDK_EMU_BUILD -Wall -Wno-unknown-attributes -Wno-bitwise-instead-of-logical \
	-Iinclude -I"$FW/tools/emu" -I"$FW/sdk/include" -I"$FW/include" -I"$FW/app" -I"$FW/app/widgets" \
	"${SOURCES[@]}" -Wl,--no-entry -Wl,--strip-all -Wl,--stack-first -Wl,-z,stack-size=1048576 "${EXPORTS[@]}" -o "$OUT/screen.wasm"

python3 - "$OUT/screen.wasm" <<'PY'
import base64, sys
wasm = base64.b64encode(open(sys.argv[1], "rb").read()).decode()
page = open("page.html", encoding="utf-8").read()
assert page.count("@WASM@") == 1
open("tiga-emulator.html", "w", encoding="utf-8").write(page.replace("@WASM@", wasm))
PY
echo "Built emulator/tiga-emulator.html ($(($(wc -c < tiga-emulator.html) / 1024)) KB)"
