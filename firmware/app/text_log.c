#include "text_log.h"

char text_buf[TEXT_BUF_SIZE];
static u32 s_pos;

/* Which legends the pressed keys carry. meletricks only sees raw HID scancodes
 * (no OS layout, no modifier byte), so the layout is a setting: the host app
 * pokes g_kbd_layout over BLE and the on-screen settings page cycles it.
 *   0 = QWERTY US, 1 = QWERTY UK, 2 = QWERTZ DE, 3 = AZERTY BE, 4 = AZERTY FR
 * Each layout has two tables: the key's first legend and its second one (what
 * Shift gives). Characters are Latin-1 bytes; the typing font has a glyph for
 * every one used here (tools/gen_type_rle.py). */
#define KBD_LAYOUT_COUNT 5
volatile u8 g_kbd_layout __attribute__((used)) = 0;

/* QWERTY US */
static const char HID_US[256] = {
    [0x04] = 'a', [0x05] = 'b', [0x06] = 'c', [0x07] = 'd',
    [0x08] = 'e', [0x09] = 'f', [0x0A] = 'g', [0x0B] = 'h',
    [0x0C] = 'i', [0x0D] = 'j', [0x0E] = 'k', [0x0F] = 'l',
    [0x10] = 'm', [0x11] = 'n', [0x12] = 'o', [0x13] = 'p',
    [0x14] = 'q', [0x15] = 'r', [0x16] = 's', [0x17] = 't',
    [0x18] = 'u', [0x19] = 'v', [0x1A] = 'w', [0x1B] = 'x',
    [0x1C] = 'y', [0x1D] = 'z', [0x1E] = '1', [0x1F] = '2',
    [0x20] = '3', [0x21] = '4', [0x22] = '5', [0x23] = '6',
    [0x24] = '7', [0x25] = '8', [0x26] = '9', [0x27] = '0',
    [0x2C] = ' ', [0x2D] = '-', [0x2E] = '=', [0x2F] = '[',
    [0x30] = ']', [0x31] = '\\', [0x33] = ';', [0x34] = '\'',
    [0x35] = '`', [0x36] = ',', [0x37] = '.', [0x38] = '/',
};
static const char ALT_US[256] = {
    [0x1E] = '!', [0x1F] = '@', [0x20] = '#', [0x21] = '$',
    [0x22] = '%', [0x23] = '^', [0x24] = '&', [0x25] = '*',
    [0x26] = '(', [0x27] = ')', [0x2D] = '_', [0x2E] = '+',
    [0x2F] = '{', [0x30] = '}', [0x31] = '|', [0x33] = ':',
    [0x34] = '"', [0x35] = '~', [0x36] = '<', [0x37] = '>',
    [0x38] = '?',
};

/* QWERTY UK */
static const char HID_UK[256] = {
    [0x04] = 'a', [0x05] = 'b', [0x06] = 'c', [0x07] = 'd',
    [0x08] = 'e', [0x09] = 'f', [0x0A] = 'g', [0x0B] = 'h',
    [0x0C] = 'i', [0x0D] = 'j', [0x0E] = 'k', [0x0F] = 'l',
    [0x10] = 'm', [0x11] = 'n', [0x12] = 'o', [0x13] = 'p',
    [0x14] = 'q', [0x15] = 'r', [0x16] = 's', [0x17] = 't',
    [0x18] = 'u', [0x19] = 'v', [0x1A] = 'w', [0x1B] = 'x',
    [0x1C] = 'y', [0x1D] = 'z', [0x1E] = '1', [0x1F] = '2',
    [0x20] = '3', [0x21] = '4', [0x22] = '5', [0x23] = '6',
    [0x24] = '7', [0x25] = '8', [0x26] = '9', [0x27] = '0',
    [0x2C] = ' ', [0x2D] = '-', [0x2E] = '=', [0x2F] = '[',
    [0x30] = ']', [0x31] = '#', [0x32] = '#', [0x33] = ';',
    [0x34] = '\'', [0x35] = '`', [0x36] = ',', [0x37] = '.',
    [0x38] = '/', [0x64] = '\\',
};
static const char ALT_UK[256] = {
    [0x1E] = '!', [0x1F] = '"', [0x20] = '\xA3', [0x21] = '$',
    [0x22] = '%', [0x23] = '^', [0x24] = '&', [0x25] = '*',
    [0x26] = '(', [0x27] = ')', [0x2D] = '_', [0x2E] = '+',
    [0x2F] = '{', [0x30] = '}', [0x31] = '~', [0x32] = '~',
    [0x33] = ':', [0x34] = '@', [0x35] = '\xAC', [0x36] = '<',
    [0x37] = '>', [0x38] = '?', [0x64] = '|',
};

/* QWERTZ DE */
static const char HID_DE[256] = {
    [0x04] = 'a', [0x05] = 'b', [0x06] = 'c', [0x07] = 'd',
    [0x08] = 'e', [0x09] = 'f', [0x0A] = 'g', [0x0B] = 'h',
    [0x0C] = 'i', [0x0D] = 'j', [0x0E] = 'k', [0x0F] = 'l',
    [0x10] = 'm', [0x11] = 'n', [0x12] = 'o', [0x13] = 'p',
    [0x14] = 'q', [0x15] = 'r', [0x16] = 's', [0x17] = 't',
    [0x18] = 'u', [0x19] = 'v', [0x1A] = 'w', [0x1B] = 'x',
    [0x1C] = 'z', [0x1D] = 'y', [0x1E] = '1', [0x1F] = '2',
    [0x20] = '3', [0x21] = '4', [0x22] = '5', [0x23] = '6',
    [0x24] = '7', [0x25] = '8', [0x26] = '9', [0x27] = '0',
    [0x2C] = ' ', [0x2D] = '\xDF', [0x2E] = '\xB4', [0x2F] = '\xDC',
    [0x30] = '+', [0x31] = '#', [0x32] = '#', [0x33] = '\xD6',
    [0x34] = '\xC4', [0x35] = '^', [0x36] = ',', [0x37] = '.',
    [0x38] = '-', [0x64] = '<',
};
static const char ALT_DE[256] = {
    [0x1E] = '!', [0x1F] = '"', [0x20] = '\xA7', [0x21] = '$',
    [0x22] = '%', [0x23] = '&', [0x24] = '/', [0x25] = '(',
    [0x26] = ')', [0x27] = '=', [0x2D] = '?', [0x2E] = '`',
    [0x30] = '*', [0x31] = '\'', [0x32] = '\'', [0x35] = '\xB0',
    [0x36] = ';', [0x37] = ':', [0x38] = '_', [0x64] = '>',
};

/* AZERTY BE */
static const char HID_BE[256] = {
    [0x04] = 'q', [0x05] = 'b', [0x06] = 'c', [0x07] = 'd',
    [0x08] = 'e', [0x09] = 'f', [0x0A] = 'g', [0x0B] = 'h',
    [0x0C] = 'i', [0x0D] = 'j', [0x0E] = 'k', [0x0F] = 'l',
    [0x10] = ',', [0x11] = 'n', [0x12] = 'o', [0x13] = 'p',
    [0x14] = 'a', [0x15] = 'r', [0x16] = 's', [0x17] = 't',
    [0x18] = 'u', [0x19] = 'v', [0x1A] = 'z', [0x1B] = 'x',
    [0x1C] = 'y', [0x1D] = 'w', [0x1E] = '&', [0x1F] = '\xE9',
    [0x20] = '"', [0x21] = '\'', [0x22] = '(', [0x23] = '\xA7',
    [0x24] = '\xE8', [0x25] = '!', [0x26] = '\xE7', [0x27] = '\xE0',
    [0x2C] = ' ', [0x2D] = ')', [0x2E] = '-', [0x2F] = '^',
    [0x30] = '$', [0x31] = '\xB5', [0x32] = '\xB5', [0x33] = 'm',
    [0x34] = '\xF9', [0x35] = '\xB2', [0x36] = ';', [0x37] = ':',
    [0x38] = '=', [0x64] = '<',
};
static const char ALT_BE[256] = {
    [0x10] = '?', [0x1E] = '1', [0x1F] = '2', [0x20] = '3',
    [0x21] = '4', [0x22] = '5', [0x23] = '6', [0x24] = '7',
    [0x25] = '8', [0x26] = '9', [0x27] = '0', [0x2D] = '\xB0',
    [0x2E] = '_', [0x2F] = '\xA8', [0x30] = '*', [0x31] = '\xA3',
    [0x32] = '\xA3', [0x34] = '%', [0x35] = '\xB3', [0x36] = '.',
    [0x37] = '/', [0x38] = '+', [0x64] = '>',
};

/* AZERTY FR */
static const char HID_FR[256] = {
    [0x04] = 'q', [0x05] = 'b', [0x06] = 'c', [0x07] = 'd',
    [0x08] = 'e', [0x09] = 'f', [0x0A] = 'g', [0x0B] = 'h',
    [0x0C] = 'i', [0x0D] = 'j', [0x0E] = 'k', [0x0F] = 'l',
    [0x10] = ',', [0x11] = 'n', [0x12] = 'o', [0x13] = 'p',
    [0x14] = 'a', [0x15] = 'r', [0x16] = 's', [0x17] = 't',
    [0x18] = 'u', [0x19] = 'v', [0x1A] = 'z', [0x1B] = 'x',
    [0x1C] = 'y', [0x1D] = 'w', [0x1E] = '&', [0x1F] = '\xE9',
    [0x20] = '"', [0x21] = '\'', [0x22] = '(', [0x23] = '-',
    [0x24] = '\xE8', [0x25] = '_', [0x26] = '\xE7', [0x27] = '\xE0',
    [0x2C] = ' ', [0x2D] = ')', [0x2E] = '=', [0x2F] = '^',
    [0x30] = '$', [0x31] = '*', [0x32] = '*', [0x33] = 'm',
    [0x34] = '\xF9', [0x35] = '\xB2', [0x36] = ';', [0x37] = ':',
    [0x38] = '!', [0x64] = '<',
};
static const char ALT_FR[256] = {
    [0x10] = '?', [0x1E] = '1', [0x1F] = '2', [0x20] = '3',
    [0x21] = '4', [0x22] = '5', [0x23] = '6', [0x24] = '7',
    [0x25] = '8', [0x26] = '9', [0x27] = '0', [0x2D] = '\xB0',
    [0x2E] = '+', [0x2F] = '\xA8', [0x30] = '\xA3', [0x31] = '\xB5',
    [0x32] = '\xB5', [0x34] = '%', [0x36] = '.', [0x37] = '/',
    [0x38] = '\xA7', [0x64] = '>',
};

static const char *const HID_TABLES[KBD_LAYOUT_COUNT] = { HID_US, HID_UK, HID_DE, HID_BE, HID_FR };
static const char *const ALT_TABLES[KBD_LAYOUT_COUNT] = { ALT_US, ALT_UK, ALT_DE, ALT_BE, ALT_FR };

static inline char hid_char(u8 code)
{
    u8 l = g_kbd_layout;
    return HID_TABLES[l < KBD_LAYOUT_COUNT ? l : 0][code];
}

static void text_append(const char *s)
{
    while (*s) {
        if (s_pos >= TEXT_BUF_SIZE - 1) {
            /* Roll: keep the most recent half, discard the rest. */
            u32 keep = TEXT_BUF_SIZE / 2;
            for (u32 i = 0; i < keep; i++) text_buf[i] = text_buf[s_pos - keep + i];
            s_pos = keep;
        }
        text_buf[s_pos++] = *s++;
    }
    text_buf[s_pos] = 0;
}

char text_log_char(u8 code)
{
    return hid_char(code);
}

char text_log_char_alt(u8 code)
{
    u8 l = g_kbd_layout;
    return ALT_TABLES[l < KBD_LAYOUT_COUNT ? l : 0][code];
}

/* Short label for non-character keys (USB HID usage IDs), shown on the typing
 * screen so these keys aren't blank. Uppercase + digits only, so they render in
 * the caps-only typing font. Returns NULL for keys that produce a character. */
const char *text_log_label(u8 code)
{
    static const char *const F[] = {
        "F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12",
    };
    if (code >= 0x3A && code <= 0x45) return F[code - 0x3A];   /* F1..F12 */
    switch (code) {
    case 0x28: return "ENTER";
    case 0x29: return "ESC";
    case 0x2A: return "BACK";   /* Backspace */
    case 0x2B: return "TAB";
    case 0x2C: return "SPACE";    /* Space */
    case 0x39: return "CAPS";
    case 0x46: return "PRTSC";
    case 0x47: return "SCRLK";
    case 0x48: return "PAUSE";
    case 0x49: return "INS";
    case 0x4A: return "HOME";
    case 0x4B: return "PGUP";
    case 0x4C: return "DEL";    /* Delete Forward */
    case 0x4D: return "END";
    case 0x4E: return "PGDN";
    case 0x4F: return "RGHT";
    case 0x50: return "LEFT";
    case 0x51: return "DOWN";
    case 0x52: return "UP";
    case 0x53: return "NUM";
    case 0x58: return "ENTER";  /* Keypad Enter */
    case 0x65: return "MENU";
    case 0xE0: case 0xE4: return "CTRL";
    case 0xE1: case 0xE5: return "SHIFT";
    case 0xE2: return "OPT";      /* Left Alt (Option on a Mac) */
    case 0xE6: return "ALT";      /* Right Alt */
    case 0xE3: case 0xE7: return "CMD";
    default:   return (const char *)0;
    }
}

void text_log_hid(u8 code)
{
    static const char hex[] = "0123456789ABCDEF";
    char line[16];
    char g = hid_char(code);
    int  n = 0;
    if (g) {
        line[n++] = '\'';
        line[n++] = (g == ' ') ? '_' : g;
        line[n++] = '\'';
        line[n++] = ' ';
    }
    line[n++] = '0'; line[n++] = 'x';
    line[n++] = hex[code >> 4];
    line[n++] = hex[code & 0xF];
    line[n++] = '\n';
    line[n]   = 0;
    text_append(line);
}
