"""Find the keyboard's display over Bluetooth; shared by all the live tools."""
import os
import sys

from bleak import BleakScanner

_HERE = os.path.dirname(os.path.abspath(__file__))
# boards.py sits next to these scripts once installed, and here in the repository.
sys.path[1:1] = [_HERE, os.path.join(_HERE, "../firmware/tools/TweakLoader")]
from boards import BOARDS, BY_KEY, board_for_name  # noqa: E402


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
    """All visible devices, and the supported keyboards as {board: device}."""
    devices = await BleakScanner.discover(timeout=6.0)
    found = {}
    for d in devices:
        board = board_for_name(d.name)
        if board is not None:
            found.setdefault(board, d)
    return devices, found


async def find_display(board=None):
    """Return (device, board) of the keyboard to talk to, or exit."""
    print("scanning for the display...", flush=True)
    _, found = await scan()
    if board is not None:
        if board not in found:
            sys.exit(f"display of the {board.title} not found over Bluetooth")
        return found[board], board
    if not found:
        names = " or ".join(b.title for b in BOARDS)
        sys.exit(f"display of a {names} not found over Bluetooth")
    if len(found) > 1:
        sys.exit("more than one keyboard is on; add --board "
                 + " or --board ".join(b.key for b in found))
    board, device = next(iter(found.items()))
    return device, board
