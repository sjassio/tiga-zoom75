"""Talk to the running screen firmware over BLE; shared by the live tools.

Addresses come from the .loaded.elf, the build that was last loaded. After a
power-off the keyboard runs its original firmware again and those addresses
mean something else, so every tool checks with running() before it writes.
"""
import struct
import sys
from datetime import date

from elftools.elf.elffile import ELFFile

from tiga_paths import loaded_elf

CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
CHAR_R = "02f00000-0000-0000-0000-00000000ff00"
MAGIC = 0x54494741               # g_vars_magic in settings.c
STATS_MAGIC = 0x53544154
STATS_MIN = 72                   # sizeof(stats_t) before the average WPM was added
STATS_CHUNK = 24
GOAL_DAY, STREAK, STREAK_RULE = 172, 178, 198     # offsets in stats_t


def symbols(board):
    """name -> (address, size) for every symbol of the loaded build."""
    try:
        with open(loaded_elf(board), "rb") as f:
            return {s.name: (s["st_value"], s["st_size"])
                    for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()}
    except FileNotFoundError:
        sys.exit("the Tiga screen was never loaded onto this keyboard: load it first")


async def write(client, addr, data):
    n = len(data)
    await client.write_gatt_char(
        CHAR_W, b"\x07" + struct.pack("<HIH", n + 6, addr, n) + data)


async def read16(client, addr):
    await client.write_gatt_char(CHAR_W, b"\x08\x00\x06" + struct.pack("<IH", addr, 16))
    return bytes(await client.read_gatt_char(CHAR_R))[:16]


async def running(client, syms):
    """Is the build these symbols belong to the one running now?"""
    if "g_vars_magic" not in syms:
        return False
    return (await read16(client, syms["g_vars_magic"][0]))[:4] == struct.pack("<I", MAGIC)


async def require_running(client, syms):
    if not await running(client, syms):
        sys.exit("the Tiga screen is not running on the keyboard: load it first")


async def redraw(client, syms):
    if "s_last_drawn" in syms:
        await write(client, syms["s_last_drawn"][0], b"\x00" * 4)


def current_streak(blob):
    """The block with its streak as the current firmware keeps it.

    Older builds left a broken streak standing (streak_rule 0). The firmware corrects
    that itself, but during a restore it could look when only half the block is in
    place. The same rule as streak_from_older_build() in firmware/app/stats.c."""
    if len(blob) < STREAK_RULE + 2 or struct.unpack_from("<H", blob, STREAK_RULE)[0]:
        return blob
    out = bytearray(blob)
    struct.pack_into("<H", out, STREAK_RULE, 1)
    year, month, day = struct.unpack_from("<HBB", blob, 4)
    if year:
        try:
            today = (date(year, month, day) - date(1970, 1, 1)).days
        except ValueError:
            today = 0
        reached = struct.unpack_from("<I", blob, GOAL_DAY)[0]
        between = range(reached + 1, today)
        if not (reached and 0 <= today - reached <= 3
                and all((d + 3) % 7 >= 5 for d in between)):       # only Sat and Sun
            struct.pack_into("<H", out, STREAK, 0)
    return bytes(out)


def stats_writes(blob, syms):
    """[(address, data)] that put a saved statistics block back.

    Fields are only ever added at the end of stats_t: an older, shorter block
    leaves the new fields at 0 ("no data"), a newer, longer one is cut.

    The first part holds the date and goes last. The firmware checks the date
    every second, also between two writes: with an older date in place too
    early it would start a new day halfway, and count the rest as today's."""
    addr, size = syms["g_stats"]
    blob = current_streak(blob)[:size or STATS_MIN]
    return [(addr + off, blob[off:off + STATS_CHUNK])
            for off in reversed(range(0, len(blob), STATS_CHUNK))]


async def flash_is_newer(client, blob, syms):
    """Did the screen find stats in its own flash that are at least as new as blob?

    g_save_info (firmware/app/stats_save.h) says what it loaded at start-up. Not in
    older builds, and empty when nothing was loaded."""
    if "g_save_info" not in syms:
        return False
    info = await read16(client, syms["g_save_info"][0])
    # date, then the keys of that day: a later save has a higher one
    found = struct.unpack_from("<HBBI", info, 8)
    ours = struct.unpack_from("<HBB48xI", blob, 4)
    return found[0] != 0 and found >= ours


async def page_from_flash(client, syms):
    """Did the screen open the page it kept in its own flash? Not in older builds."""
    if "g_page_loaded" not in syms:
        return False
    return (await read16(client, syms["g_page_loaded"][0]))[0] == 1


async def bluetooth_notes(client, syms):
    """What the screen had to do to stay findable (g_ble_info, firmware/app/ble_keep.h)
    since it was loaded, as one line for the log. None for a build without it."""
    if "g_ble_info" not in syms:
        return None
    state, last, started, closed, resets, at, now = struct.unpack(
        "<BBHHHII", await read16(client, syms["g_ble_info"][0]))
    if state != 1:
        return "bluetooth check: not available on this keyboard"
    line = (f"bluetooth check: on, {now} min; started again {started}x, "
            f"idle connection closed {closed}x, Fn+Del {resets}x")
    if last:
        line += f"; last: {'started again' if last == 1 else 'closed'}, {now - at} min ago"
    return line


def is_stats(blob):
    return len(blob) >= STATS_MIN and struct.unpack_from("<I", blob)[0] == STATS_MAGIC
