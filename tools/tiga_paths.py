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

The live-settings scripts look up variable addresses in meletricks.loaded.elf,
the exact build that is running on the keyboard, so a newer firmware file that
has not been loaded yet can never make them write to the wrong place.
"""
import os
from pathlib import Path

HOME = Path(os.environ.get("TIGA_HOME", Path.home() / "Library/Application Support/Tiga"))
FIRMWARE = HOME / "firmware" / "meletricks.elf"
LOADED_ELF = str(HOME / "firmware" / "meletricks.loaded.elf")
BACKUP = HOME / "backup.txt"
