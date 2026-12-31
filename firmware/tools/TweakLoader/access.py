"""Ask the keyboard's user before loading over a running Tiga screen.

The Tiga screen only accepts a load after Fn+Enter on the keyboard, or the PIN when
one is set (see firmware/app/load_guard.c); this asks for it and waits for the answer. The
original firmware does not know the question and leaves the answer empty: then
there is nothing to wait for.
"""
import asyncio

CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
CHAR_R = "02f00000-0000-0000-0000-00000000ff00"
TAG = b"TGRD"
CLOSED, ASKING, OPEN, SCREEN_OFF = range(4)
WAIT_S = 35                      # the question on the screen is up for 30 s


async def status(client, ask=False):
    """The state of the check, or None when the running firmware has none."""
    await client.write_gatt_char(CHAR_W, bytes([0x54, 1, 0, 1 if ask else 0]))
    try:
        answer = bytes(await client.read_gatt_char(CHAR_R))
    except Exception:            # some Bluetooth stacks fail on an empty answer
        return None
    return answer[4] if len(answer) >= 5 and answer[:4] == TAG else None


async def active(client):
    """Does the screen that was just loaded ask before the next load? It needs a
    moment to start."""
    for _ in range(6):
        try:
            if await status(client) is not None:
                return True
        except Exception:
            pass
        await asyncio.sleep(0.5)
    return False


async def request(client, log):
    """Get permission for this connection. Returns None when it is given (or not
    needed), else the reason why not."""
    state = await status(client, ask=True)
    if state == ASKING:
        log("Press Fn+Enter on the keyboard to allow this, or type your PIN if its screen asks for one.")
        for _ in range(WAIT_S * 2):
            await asyncio.sleep(0.5)
            state = await status(client)
            if state != ASKING:
                break
        if state == OPEN:
            log("Allowed on the keyboard.")
    if state is None or state == OPEN:
        return None
    if state == SCREEN_OFF:
        return "the keyboard's screen is switched off. Press Fn+Del and try again."
    return ("it was not allowed on the keyboard (Esc, a wrong PIN, or no answer in 30 seconds). "
            "Wait a minute and try again.")
