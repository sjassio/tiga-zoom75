# tiga-zoom75

## TL;DR

The Zoom75 TIGA has a nice little screen, and the stock firmware mostly fills it
with animations and pictures. This replaces it with a screen that is actually
**useful while you work**:

- ⌨️ **Your keys, in your layout.** Every key you press shows up big on the
  screen, matching what is printed on your keycaps: QWERTY US/UK, QWERTZ DE,
  AZERTY BE and AZERTY FR, accents included (`é è ç à ù`). The stock screen
  does not know your layout.
- ⏱️ **A focus timer on the keyboard.** Pick 5 to 90 minutes, start, pause and
  stop with one key. It wakes the screen when it is time for a break, and needs
  no app or Mac.
- 📊 **Typing stats.** Keys today, the last 60 minutes, your average WPM
  over the last hour or day (typing time only), live WPM, a chart of your day, and a **NEW RECORD** when you beat your best hour or day. It
  counts key presses only, never which keys: no keylogger.
- 🔠 **CAPS, FN and connection indicators** (Bluetooth 1-3, 2.4 GHz, cable), and a big
  clean **clock** synced to your Mac.
- 🐕 **Something fun, one page each**: a dog, cat, penguin or Maltese that runs while you
  type, a combo counter, a dinosaur jumping game, a daily goal with a streak, and
  a penguin screensaver.
- ⚙️ **Set everything on the keyboard itself**: colours, layout, time format,
  type screen on/off, sleep. A Mac menu bar app is included but optional.
- 🔒 **The original firmware is not touched.** Switch the keyboard off and on and
  it is back. Only your typing stats are saved in the display's own memory.

> **The original firmware is not touched.** The screen is loaded into the display's RAM over
> Bluetooth. Switch the keyboard off and on and the original screen is back,
> exactly as it was. You load it again whenever you want it.

It works on two keyboards: the **Zoom75 TIGA** and the **Zoom TKL Dyna**. Each
has its own build of the same screen; the installer sees which keyboard is on
and loads the right one. The Dyna comes with at least two versions of its own
firmware, so it has two builds, and the installer picks the one that fits. One
of them (`zoomtkldyna2`) runs on a real Dyna; the other (`zoomtkldyna`) has not
been tried on a real keyboard yet.

The firmware is built on [meletricks](https://github.com/athdesk/meletricks) by
athdesk, which does the hard part: running custom code on the display's
FR8000 chip. This project adds the screens, the settings, the keyboard layouts,
the Mac app and the installer.

---

## Screenshots

| | |
|---|---|
| ![Clock with connection and today's keys](docs/screens/clock.png) | ![Clock with a running focus timer and Caps Lock on](docs/screens/clock-focus.png) |
| **Clock**: connection, today's keys, battery | **Clock** with a focus timer running and Caps Lock on |
| ![Typing echo](docs/screens/typing.png) | ![Focus timer](docs/screens/focus.png) |
| **Typing echo**: every key, big, in your layout | **Focus timer** with its own controls |
| ![Settings](docs/screens/settings.png) | ![Typing stats](docs/screens/stats.png) |
| **Settings** on the keyboard itself | **Typing stats**: today, per hour, records |
| ![New record](docs/screens/record.png) | ![Colour picker](docs/screens/colour-grid.png) |
| **NEW RECORD** when you beat your best | **Your own colours**, picked with the arrow keys |
| ![Daily goal](docs/screens/goal.png) | ![Typing pet](docs/screens/pet.png) |
| **Daily goal** and the days in a row you reached it | **Typing pet**: runs as fast as you type |
| ![Daily goal reached](docs/screens/goal-reached.png) | |
| **Goal reached**: a flame for a minute, and the count goes on | |
| ![Combo](docs/screens/combo.png) | ![Dino jump](docs/screens/game.png) |
| **Combo**: how long can you keep typing? | **Dino jump**, a game with one button |
| ![Screensaver](docs/screens/saver-walk.png) | ![Screensaver](docs/screens/saver-slide.png) |
| **Screensaver**: a penguin walks in... | ...and slides off again |
| ![Screensaver: mountain](docs/screens/saver-mountain.png) | ![Screensaver: sea](docs/screens/saver-floe.png) |
| It also climbs a mountain... | ...and goes for a swim |

These are rendered on a Mac from the firmware's own drawing code, with sample
numbers; on the keyboard they look the same.

## Contents

- [Screenshots](#screenshots)
- [What you get](#what-you-get)
- [Try it without a keyboard](#try-it-without-a-keyboard)
- [Install (first time)](#install-first-time)
- [Using it](#using-it)
  - [The pages](#the-pages)
  - [Keys at a glance](#keys-at-a-glance)
  - [Settings on the keyboard](#settings-on-the-keyboard)
  - [Your own logo as screensaver](#your-own-logo-as-screensaver)
  - [The Mac app (optional)](#the-mac-app-optional)
  - [Confirm a new load on the keyboard](#confirm-a-new-load-on-the-keyboard)
  - [After switching the keyboard off](#after-switching-the-keyboard-off)
- [Troubleshooting](#troubleshooting)
- [Uninstall](#uninstall)
- [For developers](#for-developers)
- [Credits and license](#credits-and-license)

---

## What you get

- **Clock**: large time, date at the top left, battery at the top right.
  24-hour or 12-hour (AM/PM). Your own text and background colours, any colour,
  chosen on the keyboard.
  **CAPS** and **FN** light up at the bottom centre while Caps Lock is on or Fn
  is held, and **WIN LOCK** at the top while the Cmd / Win key is locked (unlock it with
  Fn and that key); the bottom left shows the connection (Bluetooth 1, 2 or 3,
  2.4 GHz or USB cable). The time is set from your Mac on every load, and the app keeps it
  right in between.
- **Typing echo**: every key you press appears full screen for a moment and
  fades out (or just disappears, with **Key fade** on None). The same key twice in a
  row blinks in between. Letters show in capitals; symbol keys show both their legends
  (for example `, <`); special keys show a short label such as `SPACE`,
  `ENTER`, `BACK` or `F5`.
- **Five keyboard layouts**, so the echo matches what is printed on your keys:
  QWERTY US, QWERTY UK, QWERTZ DE, AZERTY BE and AZERTY FR, including accented
  characters such as `é è ç à ù ü ö ä ß`. Show it on the clock page only, on
  all pages, or switch it off (**Show keys** in the settings).
- **Focus timer**: its own page. Choose the length with ← and →, start, pause
  and resume with Fn+Enter, stop with Esc. The clock page shows the minutes
  left; when the time is up the screen wakes and says it is time for a break.
- **Typing stats**: keys typed today (big), your average words per minute
  over the last hour or the last 24 hours (see [Average WPM](#average-wpm)),
  live words per minute, a bar chart
  of your keys per hour, the last 60 minutes, your best 60 minutes, yesterday
  and your best day. Beat a record and the clock page celebrates it with
  **NEW RECORD** (straight away, or as soon as you are back on the clock
  page). Only the number of key presses is counted, never which keys.
- **Daily goal**: a ring that fills up to your goal, and how many days in a row you
  reached it. The goal is your own average over the last 7 days you typed (days
  under 500 keys are left out; 5.000 until there is one), or a number you choose:
  press Fn+Enter on this page and use the arrows (hold one to go faster), or change
  it in the settings.
  A day only breaks the streak when you press 200 keys or more and still miss the
  goal. Days with fewer keys, and every Saturday and Sunday, never break it.
  After a miss the page shows your longest streak next to the new one, as the
  number to beat.
  Only a number you choose has a streak: with your average as the goal, about half
  of all days fall below it, so the page shows none and the count stands still.
  Reach the goal and a flame takes the screen (on the clock, stats or daily goal
  page) and stays there until you press Esc. The percentage goes on past 100, and
  the ring starts a second round in orange.
- **Typing pet**: a dog, cat, penguin or Maltese (choose in the settings) that
  runs while you type, faster when you type faster (the dogs walk, trot from
  about 22 WPM, canter from 50 and gallop from 78, and take a moment to get there),
  sits down when you stop, falls asleep after 20 seconds and jumps when you
  beat a record. The time stays on top.
- **Combo**: every typing key adds one, a pause of 2 seconds ends it. The count
  fills the screen, with light rays that get brighter as it grows, and a big moment
  at 25, 50, 100 and every 100 after that.
- **Dino jump**: an endless run through the desert that never stops getting faster.
  Jump over the cacti. From 250 points on there are flying reptiles too: jump over
  the low ones and run under the high ones. Day and night change places every 500 points. Space starts it and
  jumps. The keyboard sends that Space to your computer as well, so click somewhere
  harmless first, or use Fn+Enter, which types nothing.
- **Keyboard status**: what the keyboard says about itself: Caps Lock, whether the
  Cmd / Win key is locked, Mac or Windows mode, layer and connection. Look here (in the
  [settings](#settings-on-the-keyboard)) when a key does not do what you expect.
- **Screensaver**: after a minute without typing the clock or the daily goal page
  makes way for a penguin, until the next key or until the screen goes to sleep. Six
  short scenes take turns: a walk, a patch of ice, a mountain, a family outing, fishing, and a
  ride on a floe. It does not start while a focus timer is on.
- **Settings page** on the keyboard itself: colours, clock, keyboard layout, pages,
  daily goal, screen off and more.
- **Screen on/off** with Fn+Del, like the original firmware.
- The screen switches itself off after 5 minutes without typing (adjustable);
  any key wakes it.

## Try it without a keyboard

![The emulator](docs/emulator.png)

Open [`emulator/tiga-emulator.html`](emulator/tiga-emulator.html) in a browser (in a
copy of this repository: `open emulator/tiga-emulator.html`). There is nothing to
install, and nothing is sent to a keyboard. It is the real screen firmware, compiled
for the browser, with the page playing the keyboard.

- **Type** on your own keyboard, or click the keys on the page.
- **Fn keys**: on a MacBook, fn+↑ is Fn+PgUp, fn+↓ is Fn+PgDn, fn+Return is Fn+Enter
  and fn+Backspace is Fn+Del. There are buttons for them too.
- **Time** can run 10 or 60 times faster, or jump an hour or a day, to see a focus
  timer end, the screensaver start or a streak grow.
- **Type for me** types by itself; **Fill with sample stats** makes up a week of typing.
- Connection, battery, Caps Lock, Mac or Windows mode, the locked Cmd / Win key and the question before a load can be tried as well.

Settings and stats are kept in that browser only. How smooth the real display is cannot
be seen here, because the browser is much faster. Bluetooth, the installer and the Mac
app are not part of it.

## Install (first time)

You need a Mac (macOS 12 or newer) with Bluetooth, and the keyboard switched on
and near the Mac. You do **not** need Homebrew, Xcode or any developer tools
(only for [your own logo](#your-own-logo-as-screensaver)).

### Option A: double-click (easiest)

1. On this GitHub page, click the green **Code** button, then **Download ZIP**.
2. Open the downloaded ZIP so you get a `tiga-zoom75-main` folder.
3. In that folder, **right-click `Install.command` and choose Open**, then click
   **Open** again in the warning. (macOS warns about every script downloaded from
   the internet. If there is no Open button: open **System Settings > Privacy &
   Security**, scroll down and click **Open Anyway**.)
4. A Terminal window opens and does the rest. It takes a few minutes.
5. When macOS asks whether **"Tiga BLE"** may use Bluetooth, click **Allow**.

### Option B: one command in Terminal

Open **Terminal** (press Cmd+Space, type `Terminal`, press Enter), paste this
line and press Enter:

```bash
curl -fsSL https://raw.githubusercontent.com/sjassio/tiga-zoom75/main/install.sh | bash
```

### What the installer does

- Installs [uv](https://docs.astral.sh/uv/), one small program that downloads
  its own copy of Python, into `~/.local/bin`. (Skipped if you already have it.)
- Puts Python, the Bluetooth libraries, the tools and the firmware in one
  folder: `~/Library/Application Support/Tiga`. Nothing else on your Mac is
  changed.
- Creates a tiny helper app, **Tiga BLE**, in that folder. macOS only lets apps
  use Bluetooth after you allow them, and this helper is what you allow.
- Looks which keyboard is on (Zoom75 TIGA or Zoom TKL Dyna) and loads its screen.
  The first time it shows the Bluetooth address and signal of the keyboard it
  found and asks whether it is yours, so it never loads onto a neighbour's. If
  both are on, it does both, one after the other. This takes **2 to 4 minutes**, depending
  on the Bluetooth signal, and shows how far it is. The original screen stays
  until the load is complete. The
  display restarts once at the start; that is normal.

When it says `Done: the Tiga screen is running` you are set.

## Using it

### The pages

Press **Fn+PgUp** for the next page and **Fn+PgDn** for the previous one:

**Clock** → **Focus** → **Settings** → **Stats** → **Daily goal** → **Pet** →
**Combo** → **Dino jump** → back to **Clock**

Pages you do not use can be switched off with **Pages** in the
[settings](#settings-on-the-keyboard).

Typing shows the big key echo on the clock page, or also on the focus, settings
and stats pages if you set **Show keys** to **Everywhere**. Keys a page uses itself (such as Esc and the
arrows on the focus page) are never echoed.

### Keys at a glance

| Keys | What it does |
|---|---|
| **Fn+PgUp** / **Fn+PgDn** | Next / previous page |
| **Fn+Enter** | Start what the page is for: open the settings, start or pause the timer, change the daily goal, play |
| **←** / **→** on the focus page | Choose the timer length (while it is not running) |
| **Esc** on the focus page | Stop and reset the timer |
| **Space** on the Dino jump page | Start, jump (Fn+Enter works too) |
| Any key | Wake the screen after it went to sleep by itself |

In every menu the same keys do the same thing, and the line at the bottom of the
screen says which ones work:

| Keys in a menu | What it does |
|---|---|
| **↑** / **↓** | Choose a row (or Fn+PgUp / Fn+PgDn) |
| **←** / **→** | Change it |
| **Space** | Open it, or OK (Enter and Fn+Enter do the same) |
| **Esc** | One step back |

A menu closes by itself after 20 seconds, or as soon as you type a letter. Space
and the arrows only work on the screen while a menu is open, so typing never changes a setting.

| Keys for the screen itself | What it does |
|---|---|
| **Fn+Del** | Switch the screen off / on |
| **Fn+Del** | Dismiss a finished timer that woke a screen you had switched off with Fn+Del (the screen then says so) |

A note on Fn+Del: the keyboard keeps track of whether the screen is on or off,
and while it thinks the screen is off it does not send your key presses to the
display. If typing ever stops showing up while the screen is on, press Fn+Del
once. The same goes for a finished focus timer that wakes a
screen you switched off with Fn+Del: the keyboard sends no Esc or Fn+Enter
then, so the screen asks for **Fn+Del**, which dismisses it and switches the
screen back on properly.

### Settings on the keyboard

Go to the **Settings** page (Fn+PgUp twice from the clock) and press
**Fn+Enter** (or ↓). Choose a row with ↑ / ↓ and change it with ← / →:

| Setting | Choices |
|---|---|
| **Text colour** | White, Cyan, Green, Orange, Violet, Red; Space for any colour |
| **Background** | Dark, Black, Slate, Navy, Forest, Plum; Space for any colour |
| **Clock** | 24-hour, 12-hour |
| **Keyboard** | What is printed on your keys: QWERTY US, QWERTY UK, QWERTZ DE, AZERTY BE, AZERTY FR |
| **Show keys** | Show each key you press big: On clock, Everywhere, Never |
| **Key fade** | How it disappears: Fast, Normal, Slow, None |
| **WPM average** | Last hour, Last 24 h (on the stats page) |
| **Pages** | Space opens a list to switch each page on or off. The clock and the settings always stay |
| **Daily goal** | Auto (the average of your past days), or 1.000 to 30.000 keys |
| **Pet** | Dog, Cat, Penguin, Maltese |
| **Screensaver** | Penguin, Off, and [your own logo](#your-own-logo-as-screensaver) if you added one |
| **Screen off** | Never, or after 1, 2, 5 or 10 minutes without typing |
| **Load PIN** | Off, or 4 digits to type before [a new screen may be loaded](#with-a-pin) |
| **Keyboard status** | Space shows it. It stays while you try keys, until Esc or Space, or a minute without a change or a key |

Changes apply at once. Close the list with **Esc**, or with Space on **Done**.

#### Your own colours

| | |
|---|---|
| ![Colour picker: grid](docs/screens/colour-grid.png) | ![Colour picker: fine-tuning](docs/screens/colour-bars.png) |

Press **Space** on **Text colour** or **Background**:

1. **Grid**: move with the arrow keys (without Fn) through 78 colours, twelve
   hues plus greys from light to dark. Fn+PgUp / Fn+PgDn step down / up and carry
   on into the next column. The screen shows each one straight away.
   **Space** goes on to the bars, **Esc** cancels.
2. **Bars**: fine-tune if you like. A large clock and a colour block at the top
   show what you are making, live. ↑ / ↓ pick **Colour**, **Strength** or
   **Light**, ← / → change it (hold to keep going). **Space** saves,
   **Esc** goes back to the grid.

If a grid colour is right as it is, press Space twice. Nothing changes until
you save. Text and background that are too alike to read cannot be saved. The
picker closes without saving after a minute without a key.

The typing stats are saved [on the keyboard itself](#stats-saved-on-the-keyboard).
Settings live in the display's RAM, so they are lost when
the keyboard is switched off or a new screen is loaded. To keep them, every
read from the keyboard (the Mac app does one every half hour, and **Load Tiga
Screen** and the installer do one just before loading) is saved in
`~/Library/Application Support/Tiga/backup.txt`, and put back right after
every load. The backup has the stats too, and of the two copies the newest one
wins.
After a load the screen also goes back to the page you were on. The keyboard keeps
that itself, so it works after switching it off too, once you have been on the page
for 10 seconds without pressing a key. If you were in the settings, it opens the page
you were on before them.
Each keyboard has its own backup (the Dyna's is `backup-zoomtkldyna.txt`), so
one never gets the other's settings or stats.

### Your own logo as screensaver

The installer can add your logo as an extra screensaver. **Settings > Screensaver** then
offers Penguin, Logo and Off. If this screen was on your keyboard before, your old choice
stays: pick Logo there once. The logo fades in, stays ten
seconds, fades out and starts again. It works on the Zoom75 TIGA and the Zoom TKL Dyna.

1. Install the tools that build the firmware, once. This is the only part of the project
   that needs [Homebrew](https://brew.sh):

   ```bash
   xcode-select --install
   ```

   ```bash
   brew install arm-none-eabi-gcc
   ```

2. Make the folder for it:

   ```bash
   mkdir -p "$HOME/Library/Application Support/Tiga/custom-saver"
   ```

3. Put your logo in that folder as `logo.png`.
4. Run the installer, in the way you did [the first time](#install-first-time).

From then on every run of the installer adds your logo by itself, and **Load Tiga Screen**
and the Mac app load it. After changing the logo, run the installer again. To go back to
the penguin only, remove the `custom-saver` folder and run the installer.

**What the logo must be**

| | |
|---|---|
| **File** | A PNG called `logo.png`. Export an SVG or a JPG as PNG first |
| **Size** | The screen is 320 x 172 pixels, wider than it is high. 280 x 140 or smaller looks best. The logo is shown in the middle at its own size. A bigger one is made smaller to fit, a small one is not enlarged |
| **Edge** | The outer 3 pixels of the screen stay empty, so keep some room around a logo that fills the screen |
| **Background** | Transparent: you see the **Background** colour of the settings behind it, so pick a logo that stands out against that. Not transparent: if all four corners have the same colour, that colour fills the whole screen |
| **Colours** | Any, reduced to 256. Fine for a logo; a photo or a soft gradient can show bands |
| **Detail** | Thin lines and small text disappear at this size. Leave a slogan out |
| **Animation** | Not from the file: of an animated PNG only the first picture is used |
| **File size** | Does not matter. On the keyboard it takes one byte per pixel, 55 KB at most, which makes loading a little longer |

If something is wrong with the logo or the build, the installer says so and changes
nothing. Your logo stays on your Mac and on your keyboard: the build happens in a temporary
folder and nothing is uploaded. Use only a logo you may use. `install.sh --uninstall`
also removes the `custom-saver` folder, so keep the original somewhere else.

For an animation of your own, put `.c` files in the folder instead of a `logo.png`; see
[For developers](#for-developers).

### Stats saved on the keyboard

When you have not typed for a minute, the screen saves your typing stats in the
display's own flash memory, if anything changed. That is also when the screensaver
starts, but it works on every page and with the screensaver off. If you type on
without such a pause, it saves every 15 minutes, in a gap of 3 seconds. After
switching the keyboard off and loading the screen again they are back, also
without the Mac app. It also saves them the moment you press Fn+Enter to [allow a new
load](#confirm-a-new-load-on-the-keyboard), so a load loses next to nothing.
Switching off loses only what was typed since the last save, so wait a minute after
typing and nothing is lost. The last 60 minutes and the 1-hour average WPM are not
saved.

- It uses 8 KB in an empty part of the flash, far above the original firmware and
  its pictures, and writes nowhere else. If anything else is stored there, the
  screen leaves it alone and does not save.
- The saves take turns over 32 places, so each part is erased only once per 32
  saves.
- What is saved are the counters of the stats page and which page was open, never
  which keys you pressed.
- `bash install.sh --check` shows whether there is room on your keyboard. It only
  reads.

### Average WPM

The stats page shows two speeds at the top right: **Avg 1h** (or **Avg 24h**)
and, dimmed, **Now**, the live speed of the last few keys.

The average is meant to be your real typing speed, so it leaves out what is
not typing:

- **Only typing keys count**: letters, digits, punctuation, Space, Enter, Tab,
  Backspace, Delete and the keypad. Navigation and control keys (Esc, F1-F12,
  arrows, Home, End, PgUp, PgDn, Insert, Print Screen, Caps Lock and the
  modifiers) do not; they are not fast typing. They do still count in
  **Keys today** and the hourly chart, which count every key.
- **Only typing time counts**: more than 3 seconds between two typing keys is
  a pause, and that time is left out. So reading, thinking or a coffee break
  does not pull the average down.
- **Only real typing sessions count**: a burst of typing (keys with no pause
  of more than 3 seconds) only counts once it has lasted 15 seconds. A few
  quick keys, such as a search, a password or a shortcut, are left out
  altogether. Once a burst passes 15 seconds, all of it counts.
- One word is 5 keys, as usual for WPM. The average is computed over the last
  60 minutes or the last 24 hours (choose with **WPM average** in the settings),
  and shows `--` until there is at least 30 seconds of typing in that window.

The 24-hour figures are part of the typing stats, so the Mac app saves and
restores them with the rest. The 1-hour figures start again after a reload.

### The Mac app (optional)

**Tiga Display** is a menu bar app (a keyboard icon at the top of the screen).
It uses the same tools as the installer, so run the installer first.
It needs a Mac with Apple Silicon (M1 or newer) and macOS 12 or newer.

Get it from the [Releases](https://github.com/sjassio/tiga-zoom75/releases)
page (`Tiga-Display.zip`), unzip it and move **Tiga Display** to your
Applications folder. The app is not signed by Apple, so the first time:
right-click it, choose **Open**, and confirm (or use **System Settings >
Privacy & Security > Open Anyway**).

What the menu offers:

| Menu item | What it does |
|---|---|
| **Keyboard** | Which keyboard the app works with: Zoom75 TIGA or Zoom TKL Dyna. Each keeps its own settings and stats |
| **Colors...** | Text and background colour with a live preview; any colour, not only the presets |
| **Time Format** | 24-hour or 12-hour |
| **Keyboard Layout** | The five layouts |
| **Show Typed Letters** | Clock page only, all pages, or off |
| **Fade Effect** | How long a key stays on screen, or off to let it disappear without fading |
| **Sync Time Now** | Set the keyboard's clock to the Mac's time (also done every 6 hours) |
| **Reload Screen** | Load the screen onto the keyboard (after switching it on) |
| **Reload Automatically on Connect** | Load it by itself whenever the keyboard shows up with its original screen |

Before reloading, the app reads the settings you changed on the keyboard, so
changes made on either side are kept. It also saves your typing stats every
half hour and puts them back after a reload, so your records survive.

### Confirm a new load on the keyboard

![Load a new screen?](docs/screens/load-question.png)

While this screen is running, loading a screen over it has to be confirmed on
the keyboard. The display asks **Load a new screen?**:

- **Fn+Enter** allows it. This counts only for the Mac that asked, for 5 minutes
  at most.
- **Esc**, or no answer within 2 minutes, refuses it. The display then does not
  ask again for a minute.

#### With a PIN

![Type your PIN](docs/screens/load-pin.png)

If other people can reach your keyboard, you can have it ask for a PIN instead of
Fn+Enter. It is off until you choose one: open **Load PIN** in the
[settings](#settings-on-the-keyboard), type 4 digits and press Space.

- Type the digits on the number row (no Shift needed, on AZERTY either) or the keypad.
  After the fourth it goes on by itself. Three wrong PINs refuse the load, and the
  display does not ask again for a minute.
- The keyboard sends what you type to your computer as well, so the digits also end up
  in the window that is in front. The installer's own window does not show them.
- To change the PIN or switch it off, open **Load PIN** again and type the current one.
- The PIN is kept in the display's flash memory and is back each time this screen is
  loaded. The Mac tools cannot read or change it without your yes. Even so, use digits
  you use nowhere else: it keeps a colleague from changing your screen, and is not made
  to protect more than that.
- **Forgot it?** Switch the keyboard off and on, and run `bash install.sh --forget-pin`,
  or `"$HOME/Library/Application Support/Tiga/Load Tiga Screen.command" --forget-pin`
  in Terminal. That loads the screen with the PIN switched off.

You see the question when you choose **Reload Screen** in the app or run the installer or
**Load Tiga Screen** while this screen is up. Changing settings, syncing the time
and saving your stats go on without asking. If you switched the screen off with
Fn+Del, switch it on first: the keyboard sends no keys to the display then.

The question is part of this screen, not of the keyboard's own firmware. After
switching the keyboard off and on, the original screen is back, and that one loads
without asking.

After each load the installer shows `Load check: on`. If it says `not available on
this keyboard`, the screen works as usual but does not ask.

### After switching the keyboard off

Switching the keyboard off (or a flat battery) brings back the original screen.
To get this one back:

- **With the app**: choose **Reload Screen**, or turn on **Reload Automatically
  on Connect** and it happens by itself.
- **Without the app**: double-click **Load Tiga Screen** in
  `~/Library/Application Support/Tiga`. (In Finder press Cmd+Shift+G and paste
  that path. You can drag the file to your Dock for next time.)

## Troubleshooting

**"Your Mac could not find the screen" or "No devices match name filter".** The
screen is a Bluetooth device of its own ("Zoom75 Tiga" or "ZOOM TKL DYNA"),
separate from the keyboard, so typing can work fine while the screen is not
found. If you have a Zoom TKL Dyna, get the latest version and run the installer
again: older versions only looked for the Zoom75 TIGA. Otherwise something else
is probably connected to the screen, which seems to hide it:

1. Quit or disconnect everything that may use the screen: the **Tiga Display**
   app, a web tool in Chrome, or an app on your phone.
2. Press Fn+Del twice (screen off and on), wait ten seconds and search again. This
   closes a connection that nobody uses and makes the screen findable again.
3. Switch the keyboard off and on, and run **Load Tiga Screen** again right away.

The screen also checks its own Bluetooth: it starts it again when it has stopped, and
closes a connection that did nothing for ten minutes. A load or a backup of your stats
that is going on is never cut off. What it had to do is in the log, on the line
`bluetooth check:`.

**"Refused, nothing was written".** The firmware is not the build for this
keyboard, or the keyboard's own firmware is a version that no build fits yet. `bash
install.sh --check` reads (and only reads) from the keyboard and reports which
build fits. The two keyboards need different builds, and the wrong one would
freeze the screen, so the loader checks before it writes anything.

**"Refused, nothing was written: it was not allowed on the keyboard".** The display
asked **Load a new screen?** and got Esc, wrong PINs or no answer. Wait a minute, try again
and press Fn+Enter on the keyboard, or type your PIN if you set one. Switching the keyboard off and on also works.

**The screen froze or shows nothing.** Switch the keyboard off and on. You get
the original screen back; load this one again.

**"Could not load the screen".** Check that Bluetooth is on and that **Tiga BLE**
is allowed under **System Settings > Privacy & Security > Bluetooth**. Keep the
keyboard close to the Mac. Loading over a screen that is already running
restarts the display first; that is expected.

**"No module named 'distutils'" or "fail to load the dynamic library".**
Older versions of the installer used Keystone, which does not work on every
Mac (Apple Silicon in particular). The loader no longer needs it: get the
latest version and run the installer again (`bash install.sh`, or Option A /
Option B above).

**Typing does not show up.** Make sure you are on the clock page, and press
Fn+Del once (see the note under [Keys at a glance](#keys-at-a-glance)).

**The wrong character appears.** Pick your layout on the settings page or in
the app.

**Logs.** The last tool run is logged in
`~/Library/Logs/TigaDisplay/ble-runner.log`. Every run, with the name and address
of the keyboard it connected to, is kept in `history.log` in the same folder.

**It found the wrong keyboard.** Answer **n** when it asks. If you said yes before,
choose again with:

```bash
"$HOME/Library/Application Support/Tiga/Load Tiga Screen.command" --choose
```

## Uninstall

```bash
curl -fsSL https://raw.githubusercontent.com/sjassio/tiga-zoom75/main/install.sh | bash -s -- --uninstall
```

This deletes `~/Library/Application Support/Tiga`. Also drag **Tiga Display**
from Applications to the Trash if you installed it, and remove **Tiga BLE**
from the Bluetooth list in System Settings if you like. uv stays in
`~/.local/bin`; delete it there if you do not use it otherwise. The keyboard
itself needs nothing: switch it off and on.

## For developers

```
firmware/   the screen firmware (C, based on meletricks)
tools/      Python tools: live settings, stats backup, glyph generators
app/        the Tiga Display menu bar app (Swift)
emulator/   the screen in a browser, without a keyboard
prebuilt/   the firmware the installer loads (meletricks.elf is the Zoom75 TIGA's)
install.sh  the installer
```

**Firmware.** Needs the Arm GNU toolchain (`arm-none-eabi-gcc`), for example
from [developer.arm.com](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads).

```bash
cd firmware
make
arm-none-eabi-objcopy --strip-debug build/zoom75tiga/meletricks.elf ../prebuilt/meletricks.elf
arm-none-eabi-objcopy --strip-debug build/zoomtkldyna/meletricks.elf ../prebuilt/meletricks-zoomtkldyna.elf
arm-none-eabi-objcopy --strip-debug build/zoomtkldyna2/meletricks.elf ../prebuilt/meletricks-zoomtkldyna2.elf
```

After a firmware change, also run `emulator/build.sh` (needs clang and wasm-ld), which
puts the new firmware in `emulator/tiga-emulator.html`. The page around it is
`emulator/page.html`; `emulator/shim.c` stands in for the display's chip.

The custom screen is `firmware/app/screens/screen_neon.c`. The big typing
glyphs are pre-rendered on the Mac (the display is far too slow to scale fonts)
by `tools/gen_type_rle.py`, which writes `firmware/app/screens/type_rle.c`.
`tools/gen_word_rle.py` scales those down for the words on the combo screen, and
`tools/gen_clock_bold.py` makes the bold clock digits.

The daily goal, pet, combo and game each have their own file,
`firmware/app/screens/page_*.c`, and one line in `extras.c`. To remove one, delete
that line and the file (and its name in `extras.h`). To add one, do the reverse.
The screensaver is `saver.c`. The animals are drawn by `tools/gen_animals.py`, which
writes `animal_art.c`; give it a second file name to get a picture of all of them.

To add a screensaver of your own next to the penguin without changing these files, put
its `.c` files in a folder anywhere and run `make CUSTOM_SAVER=/path/to/folder` in
`firmware/`. One of them defines `custom_saver` (see `CustomSaver` in `extras.h`). The
build goes to `build/<board>-custom/`; the settings page then offers it as well, and it
is the default. A plain `make` never contains it. `install.sh` does the same with the
`.c` and `.h` files in `~/Library/Application Support/Tiga/custom-saver`.
`tools/make_custom_saver.py` makes such a file from a PNG, and is a good example to start
from.

See [firmware/README.md](firmware/README.md) for how meletricks works.

The question before a load is `firmware/app/load_guard.c`, and the loader's side of
it `firmware/tools/TweakLoader/access.py`. A new setting that the Mac tools read or
write must be added to `RULES` in `load_guard.c`. Test it on the real builds, without
a keyboard, with `python3 tools/emu/guardtest.py build/zoom*/meletricks.elf` in
`firmware/` (needs `unicorn` and `pyelftools`).

Saving the stats is `firmware/app/stats_save.c`, the only code that writes to flash.
Test it the same way, on a made-up flash chip with power cuts, with `python3
tools/emu/savetest.py build/zoom*/meletricks.elf`. Do that after every change to it.

The optional PIN is `firmware/app/load_pin.c`; test it with `python3
tools/emu/pintest.py build/zoom*/meletricks.elf`.

Staying findable over Bluetooth is `firmware/app/ble_keep.c`. Test it the same way with
`python3 tools/emu/blekeeptest.py build/zoom*/meletricks.elf`.

**Mac app.** Needs the Xcode Command Line Tools (`xcode-select --install`).

```bash
app/build.sh --install
```

**Live tools.** Every tool runs through the Bluetooth helper, for example:

```bash
T="$HOME/Library/Application Support/Tiga"
open -W -n "$T/Tiga BLE.app" --args "$T/tools/set_var.py" g_clock_12h=1:u8
open -W -n "$T/Tiga BLE.app" --args "$T/tools/get_vars.py"
cat ~/Library/Logs/TigaDisplay/ble-runner.log
```

With both keyboards on, add `--board zoom75tiga` or `--board zoomtkldyna`.

The tools write variables of the running firmware over the display's Bluetooth
memory service, looking up their addresses in
`firmware/meletricks.loaded.elf` (`meletricks-zoomtkldyna.loaded.elf` for the
Dyna), the copy of the build that is actually running.

**Privacy.** The display only ever needs the key you just pressed. The raw
packet log of the meletricks SDK, which would record every key press, is
compiled out (`KBD_PKT_LOG` in `firmware/sdk/src/kbd_event.c`). The typing
stats (`firmware/app/stats.c`) are counters only: per hour, per minute and per
day, with no record of which keys were pressed.

## Credits and license

- [meletricks](https://github.com/athdesk/meletricks) by athdesk: the SDK,
  graphics library, loader and the bundled bitmap fonts.
- The big typing glyphs are rendered from the Avenir Next system font of macOS.

Licensed under the **GNU General Public License v2.0**, the license of
meletricks. See [LICENSE](LICENSE).

This project is not affiliated with Meletrix or Wuque Studio. Use it at your own
risk.
