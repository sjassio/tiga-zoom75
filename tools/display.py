"""Find the keyboard's display over Bluetooth; shared by all the live tools."""
import os
import sys
from types import SimpleNamespace

from bleak import BleakScanner

_HERE = os.path.dirname(os.path.abspath(__file__))
# boards.py sits next to these scripts once installed, and here in the repository.
sys.path[1:1] = [_HERE, os.path.join(_HERE, "../firmware/tools/TweakLoader")]
from boards import BY_KEY, board_for_name, is_push  # noqa: E402,F401
from tiga_paths import own_address  # noqa: E402


def take_board_arg():
    """Remove "--board KEY" from the command line and return that board, or
    None when it is not given (then the one keyboard that is on is used)."""
    if "--board" not in sys.argv:
        return None
    i = sys.argv.index("--board")
    key = sys.argv[i + 1] if i + 1 < len(sys.argv) else ""
    if key not in BY_KEY:
        sys.exit(f"--board must be one of: {', '.join(BY_KEY)}")
    del sys.argv[i:i + 2]
    return BY_KEY[key]


async def scan():
    """(name, address, signal in dBm) of every visible device, strongest first."""
    seen = await BleakScanner.discover(timeout=6.0, return_adv=True)
    return sorted((((d.name or "").strip(), d.address, adv.rssi if adv.rssi is not None else -999)
                   for d, adv in seen.values()), key=lambda x: -x[2])


async def find_display(board=None):
    """Return (device, board) of the user's own keyboard, or exit. Only a
    keyboard confirmed in "Load Tiga Screen" is ever used."""
    boards = [board] if board else list(BY_KEY.values())
    own = {own_address(b): b for b in boards if own_address(b)}
    if not own:
        sys.exit("no keyboard chosen yet: run Load Tiga Screen first")
    print("scanning for the display...", flush=True)
    found = [(SimpleNamespace(name=name, address=addr), own[addr]) for name, addr, _ in await scan()
             if addr in own and board_for_name(name) == own[addr]]
    if not found:
        sys.exit(f"display of your {' or '.join(b.title for b in own.values())} not found over Bluetooth")
    if len(found) > 1:
        sys.exit("more than one keyboard is on; add --board "
                 + " or --board ".join(b.key for _, b in found))
    print(f"using {found[0][0].name} [{found[0][0].address}]", flush=True)
    return found[0]
