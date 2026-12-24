"""Where the installed Tiga files live on this Mac.

Everything the installer sets up goes into one folder (override it with the
TIGA_HOME environment variable):

    ~/Library/Application Support/Tiga/
        venv/                         Python with the Bluetooth libraries
        tools/                        these scripts
        firmware/meletricks.elf       the screen firmware to load
        firmware/meletricks.loaded.elf  copy of the firmware that is running
        Tiga BLE.app                  runs the scripts with Bluetooth permission
        backup.txt                    last settings + typing stats read from
                                      the keyboard (get_vars.py), put back by
                                      restore.py after every load

Every keyboard has its own firmware, loaded copy and backup. The names above
are those of the Zoom75 TIGA; other boards add their key, for example
meletricks-zoomtkldyna.elf, meletricks-zoomtkldyna.loaded.elf and
backup-zoomtkldyna.txt.

device.txt (device-zoomtkldyna.txt) holds the Bluetooth address of the user's
own keyboard, saved when they confirm it in "Load Tiga Screen". A name alone is
not enough: a neighbour's keyboard advertises the same one.

The live-settings scripts look up variable addresses in the .loaded.elf, the
exact build that is running on the keyboard, so a newer firmware file that has
not been loaded yet can never make them write to the wrong place.
"""
import os
from pathlib import Path

HOME = Path(os.environ.get("TIGA_HOME", Path.home() / "Library/Application Support/Tiga"))


def _suffix(board):
    return "" if board.key == "zoom75tiga" else f"-{board.key}"


def loaded_elf(board):
    return HOME / "firmware" / f"meletricks{_suffix(board)}.loaded.elf"


def backup(board):
    return HOME / f"backup{_suffix(board)}.txt"


def own_address(board):
    """Bluetooth address of the user's own keyboard, or None if not confirmed yet."""
    try:
        return (HOME / f"device{_suffix(board)}.txt").read_text().strip() or None
    except OSError:
        return None
