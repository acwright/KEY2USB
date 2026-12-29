KEY2USB
=======

![KEY2USB](./Images/KEY2USB.png)

A non-invasive **Commodore 64** expansion port cartridge that lets the machine's own physical keyboard act as a **USB HID keyboard** for a connected PC running the VICE emulator. Plug it in, power on the C64, connect a USB cable — no case modification, no soldering into the keyboard.

---

## Table of Contents

- [Overview](#overview)
- [Compatibility](#compatibility)
- [Quick Start](#quick-start)
- [Architecture](#architecture)
- [Mode Jumper](#mode-jumper)
- [Hardware](#hardware)
  - [KEY2USB Board](#key2usb-board)
    - [Revision History](#revision-history)
- [Firmware](#firmware)
  - [Updating the controller firmware](#updating-the-controller-firmware)
- [VICE Setup](#vice-setup)
  - [Joysticks](#joysticks)
  - [RESTORE](#restore)
  - [Verifying your setup](#verifying-your-setup)
  - [x128 (C128 native mode)](#x128-c128-native-mode)
  - [VIC-20 (xvic)](#vic-20-xvic)
- [MiSTer (experimental)](#mister-experimental)
- [Software](#software)
- [CAD](#cad)
- [Production](#production)
- [Schematics](#schematics)
- [Libraries](#libraries)
- [Bill of Materials](#bill-of-materials)
- [Purchase](#purchase)
- [License](#license)

---

## Overview

**KEY2USB** is a C64 cartridge that solves a specific problem: when running the VICE emulator on a PC alongside a real Commodore 64, you can't easily use the C64's authentic keyboard as a USB input device without modifying the machine. KEY2USB plugs into the expansion port and bridges the C64's keyboard matrix — read by the C64's own 6502 — to a USB HID keyboard interface, using no invasive hardware modifications.

Nothing inside the machine is touched. The cartridge takes over the C64 on power-up, scans the keyboard matrix itself, and reports every make/break to the PC as a standard USB HID boot keyboard. Power comes from the expansion port; the only cable is USB.

## Compatibility

| Machine | Supported | Notes |
|---------|-----------|-------|
| **Commodore 64** (all revisions) | Yes | Primary target |
| **Commodore 64C** | Yes | Identical keyboard matrix |
| **Commodore 128 / 128D** | Yes | Runs in C64 mode — see below. Verified on real hardware |
| **Ultimate 64** | Yes | Verified on real hardware |

On a **C128**, the cartridge asserts `/EXROM`, which the C128 detects at reset and
uses to boot straight into C64 mode — so KEY2USB comes up on its own with no key
combination needed. Every key the C128 shares with the C64 works normally; the
C128's extra keys (numeric keypad, ESC, TAB, ALT, HELP, LINE FEED, NO SCROLL, the
separate cursor pad, CAPS LOCK and 40/80 DISPLAY) are not reported in C64 mode.

For the **full C128 keyboard** in VICE's `x128`, move the [mode jumper](#mode-jumper)
to C128: the cartridge then runs in native C128 mode and reports all 91 keys. See
[x128](#x128-c128-native-mode).

If a particular C128 does not autostart, power on while holding the **C=** key to
force C64 mode.

The USB side is meant for VICE. A MiSTer FPGA running its C64 core can also act
as the host, with some key differences; see [MiSTer](#mister-experimental).

## Quick Start

1. With the C64 **powered off**, insert KEY2USB into the expansion port.
2. Connect the USB cable to your PC. The device enumerates as a standard HID
   keyboard — no drivers needed.
3. Power on the C64. The `KEY2USB` splash screen appears; the cartridge has taken
   over the machine and is scanning the keyboard.
4. In VICE, set **Settings → Keyboard → Keyboard Mapping → Positional**. This step
   is mandatory — see [VICE Setup](#vice-setup).
5. Type on the C64. Keystrokes arrive at the PC.

While KEY2USB is running, the C64 is dedicated to being a keyboard — it does not
return to BASIC. Power off and remove the cartridge to use the machine normally.

## Architecture

- **ROM side**: A 28C64 EEPROM holds two 4K firmware banks. The bank and `/EXROM` state are selected together by a single `MODE` jumper, set to **C64** on shipping units — see [Mode Jumper](#mode-jumper).
- **Glue logic**: A 74LS32 (quad OR gate) generates a write strobe from `/IO1` + `R/W`; a 74LS273 (8-bit D flip-flop register) latches the key-event byte the 6502 firmware writes to `$DE00`; a 74LS74 (dual D flip-flop) provides a single `RDY` handshake flag.
- **USB side**: An ATmega328P-PU runs the [V-USB](https://www.obdev.at/products/vusb/index.html) software USB stack, polls the latch via the `RDY` flag, and sends 8-byte USB HID boot-protocol keyboard reports. A 16 MHz crystal clocks the MCU.
- **USB front end**: Two 68Ω series resistors on D+ and D−, two 1N5227B (3.6V) Zener diodes to clamp the lines to spec, and a 1.5kΩ D− pull-up to +5V to signal a low-speed USB device — no 3.3V rail needed.
- **PCB constraint**: 100% through-hole / DIP — no SMD parts.

The two sides share only a single byte-wide latch and one ready flag — no shared clock or bus timing requirements.

## Mode Jumper

The board carries a 3-pin `MODE` header (J1) that selects the EEPROM bank and the
`/EXROM` state together:

| Jumper position | EEPROM bank | `/EXROM` | Behavior |
|-----------------|-------------|----------|----------|
| **C64** (GND) — *factory default* | Lower 4K | Asserted | Autostarts via the `CBM80` signature. On a C128, forces a boot into C64 mode. |
| **C128** (+5V) | Upper 4K | Released | Autostarts as a C128 external function ROM in native mode. |

**Assembled cartridges ship with the jumper set to C64 and the case closed over
it.** The C64 bank is the supported configuration; it covers the C64, C64C, Ultimate 64, 
and the C128 by way of C64 mode. There is no need to change it, and the case has no opening for it.

The C128 bank is for C128 owners who want the **whole C128 keyboard** in `x128`:
the 8×8 matrix plus the numeric keypad, ESC, TAB, ALT, HELP, LINE FEED, NO SCROLL,
the cursor pad, CAPS LOCK and 40/80 DISPLAY. It is verified on a real C128 (every
key, in `x128` too). It has no use on a C64. Changing the jumper means opening the
case, and is entirely at your own discretion.

## Hardware

This repository contains the KiCad 10.0 PCB design for the KEY2USB board.

### KEY2USB Board
`Hardware/`

A single cartridge PCB hosting the ROM, glue logic, and USB MCU. Provides:

- **ROM**: 28C64 EEPROM (DIP-28) preloaded with the keyboard-scan firmware
- **Write strobe**: 74LS32 quad OR gate — asserts `WRSTB` from `/IO1` + `R/W`
- **Key-event latch**: 74LS273 octal D flip-flop register — captures the byte written to `$DE00`
- **Handshake flag**: 74LS74 dual D flip-flop — one half as the `RDY`/`/CLRRDY` flag
- **USB MCU**: ATmega328P-PU (DIP-28) running V-USB, reads the latch, emits USB HID reports
- **Crystal**: 16 MHz THT crystal + 2× 20pF load capacitors
- **USB front end**: USB Type B connector, 68Ω series resistors, 1N5227B Zener clamps, 1.5kΩ D− pull-up
- **Mode select**: 3-pin 2.54mm jumper header — set to C64 at the factory (GND, asserts `/EXROM`, lower 4K EEPROM bank); see [Mode Jumper](#mode-jumper)
- **Bus connection**: 44-pin C64 expansion port edge connector
- **Power**: Drawn from the C64's own +5V via the expansion port

#### Revision History

**Rev 1.0**

- Initial release.

## Firmware

Both firmwares are implemented in `Firmware/` (see `Firmware/README.md` for build,
flash, and layout details). Set VICE's keyboard mapping to **Positional** — see
[VICE Setup](#vice-setup).

**6502 side (C64 bank — the shipping configuration):**
- Autostart via the `CBM80` signature, take over the machine, and draw a centered `KEY2USB` splash on the 40-column screen.
- Scan the 8×8 keyboard matrix directly via CIA #1 (`$DC00`/`$DC01`) for raw make/break events and modifier state — no KERNAL buffer.
- Scan **both joystick ports** on the same CIA #1 ports (they share the matrix lines, so no extra hardware is involved).
- On any key or joystick state change, write a one-byte event to `$DE00`.
- Report RESTORE (an NMI, not a matrix key) as its own event.
- While nothing is held, send a SYNC event about once a second so the ATmega
  can release anything it still believes is down.

The upper bank holds the C128 native-mode firmware, which autostarts from a
`CBM` / `$01` external function ROM header. It scans the 8×8 matrix, the three extra
key columns via `$D02F`, and the CAPS LOCK and 40/80 DISPLAY latches, and tells the
ATmega to use `x128`'s host keys. See `Firmware/Cart/README.md`.

**ATmega328/328P side:**
- Poll `RDY`; on set, read the key byte from `PINC`/`PINB`, pulse `/CLRRDY`.
- Run V-USB (low-speed USB 1.1); translate to USB HID usages and send an 8-byte boot-protocol keyboard report (each one twice, since V-USB cannot re-send a report the host missed).
- Configured as a self-powered USB device.

### Updating the controller firmware

From v1.4.0 on, each [release](https://github.com/acwright/KEY2USB/releases) that
changes the controller has a ready-made file, `key2usb-controller-vX.Y.Z.hex`, so
you don't have to build anything. The same file works on the ATmega328 and the
ATmega328P.

You need a chip programmer that supports the ATmega328 or 328P, such as a TL866II+.
The cartridge itself can't update the chip over USB.

1. Check the release notes for what has changed and what has been tested.
2. Switch the C64 off, unplug the USB cable, remove the cartridge and open the case.
3. Take the ATmega (**U5**) out of its socket and put it in the programmer.
4. Write the `.hex` file to the chip's program (code) memory. With
   [minipro](https://gitlab.com/DavidGriffith/minipro), for example:

       minipro -p "ATMEGA328@DIP28" -c code -w key2usb-controller-v1.4.1.hex

   For an ATmega328P, use `-p "ATMEGA328P@DIP28"`. The chip's own marking says
   which one you have.
5. Put the chip back with its notch matching the socket's.

A chip from a KEY2USB already has the right fuses, so leave them alone. A **new**
chip won't run until they are set: LFUSE `0xFF`, HFUSE `0xDF`, EFUSE `0xFC`. With
minipro and [`fuses.cfg`](Firmware/Controller/fuses.cfg):

    minipro -p "ATMEGA328@DIP28" -c config -w fuses.cfg --fuses

Reprogramming returns the controller to VICE mode. The splash screen shows the
cartridge ROM's version, not the controller's, so it won't change. To see the
controller's version, look at the USB device's `bcdDevice` (`1.41` = v1.4.1), for
example with [`key2usbmon`](#software) on a Mac or `lsusb -v` on Linux.

To build the firmware yourself, see the
[controller README](Firmware/Controller/README.md).

## VICE Setup

One setting trips people up every time, so set it before anything else:

- **Keyboard mapping must be Positional, not Symbolic.** In VICE:
  **Settings → Keyboard → Keyboard Mapping → Positional**. This is the single
  most common first-time setup mistake — if keys look wrong, check this first.
  The reason is worth understanding, because it explains the whole signal path:

  A USB keyboard never transmits characters. Press `A` and it sends HID usage
  `0x04`; the USB spec names that "Keyboard a and A", but the name is only
  documentation — the code means *"the key where a US keyboard has A"*. Your OS
  decides it is an `A` by applying the selected layout. On AZERTY the same key
  sends the same `0x04` and the OS renders `Q`.

  KEY2USB is positional end to end for exactly that reason. The 6502 detects a
  key by matrix position (`col*8 + row`) and never computes a character; the
  ATmega looks that keyID up in `keymap.h` and emits the HID usage for the PC key
  in the corresponding physical spot; VICE's Positional keymap maps PC positions
  back onto C64 matrix positions. Positions in, positions through, positions out
  — nothing resolves to a character until VICE finally does it.

  Symbolic breaks that chain by inserting a translation. Press **SHIFT + 2**,
  which is `"` on a C64. The cartridge sends shift plus the position code for
  `2`; the host applies its US layout and concludes you typed `@`. Symbolic then
  asks "which C64 key produces `@`?" and presses that one — wrong. Positional
  ignores the character entirely, sees "physical shift + physical 2", and gives
  you the `"` you actually pressed. The keystroke arrived correctly either way;
  Symbolic just did an unwanted extra translation using a PC layout that does
  not match a C64's.
- USB HID reports are sent as a standard boot-protocol keyboard — no special
  VICE driver or configuration is needed beyond the keymap.

### Joysticks

Both joystick ports are scanned by the cartridge and arrive at the host as
**ordinary keystrokes**, so VICE has to be told which keys mean "joystick".
Everything lives on the numeric keypad, split so the two ports cannot collide.

First tick **Settings → Joystick → Allow keyset joysticks**. Without it VICE
ignores both the Numpad device and keysets, and the stick just types keypad
keys. VICE keeps this setting separately for each emulator (`x64sc`, `x128` …),
so set it in each one you use.

**Port 2** — the easy one, nothing else to configure:

> **Settings → Joystick → Joystick Port #2 → Numpad** (called *Keypad* in some
> VICE versions)

VICE's built-in Numpad device already maps keypad digits (`8/2/4/6` for
directions, `7/9/1/3` for diagonals, `0`/`5` for fire), and the cartridge's
port-2 mapping was chosen to match it exactly.

**Port 1** — needs a keyset, because Numpad can only serve one port:

> **Settings → Joystick → Joystick Port #1 → Keyset A**, then
> **Configure Keyset A**:

| Direction | Key |
|-----------|-----|
| North | Keypad **−** |
| South | Keypad **+** |
| West  | Keypad **/** |
| East  | Keypad **&ast;** |
| Fire  | Keypad **enter** |

To set each one, click it in VICE and then push the **joystick** that way. The
C64's keys, and most compact keyboards, have no keypad to press.

> **Fire must read `KP_Enter`, not `Return`.** With `Return`, the port-1 fire
> button does nothing, and the RETURN key works as fire instead: in BASIC it
> prints a space and never enters the line. Don't press RETURN to set it.
>
> **On Windows, use VICE 3.10 or later.** Earlier versions record keypad enter as
> `Return` in this window, even when you push the fire button. If you can't upgrade,
> set it by hand:
>
> 1. Set the four directions as above, and set Fire to any other key as a
>    placeholder.
> 2. Choose **Preferences → Save settings**, then close VICE.
> 3. Open `%APPDATA%\vice\vice.ini` in a text editor. Under the section for your
>    emulator (`[C64SC]` for `x64sc`), change the `KeySet1Fire` line to
>    `KeySet1Fire=65421`. VICE calls Keyset A `KeySet1` in this file.
> 4. Save the file and start VICE. **Configure Keyset A** now shows `KP_Enter` for
>    Fire. Don't set Fire in that window again, or it goes back to `Return`.

Port 1 uses keypad *symbols* rather than digits or function keys for two
reasons: the digits are already claimed by the Numpad device serving port 2,
and VICE's positional keymap binds F12 to RESTORE, so a function-key keyset
cannot use it. The symbols are untouched by both.

### RESTORE

RESTORE is not part of the keyboard matrix (it pulls the C64's NMI line), but
the cartridge reports each press anyway, as **Page Up** — the key VICE's
positional keymap uses for RESTORE. RUN/STOP + RESTORE works in the emulator
with no configuration.

### A caveat worth knowing

A held joystick direction grounds a line in the keyboard matrix, so on a real C64
it also **phantom-presses real keys**. **Port 1** is hit hardest: a held
direction or fire grounds a matrix *row*, pressing all 8 keys in it — which
includes RETURN, INST/DEL and CLR/HOME.

- **Controller firmware v1.4.0** holds those keys back and sends only the stick.
  The emulated C64 grounds the same row itself, so VICE can still show a stray
  character while a port-1 direction is held, as a real C64 does. Now and then a
  few of the keys get out for a moment, if the stick closes in the middle of a
  keyboard scan.
- **v1.3.0 and earlier** send them as real keystrokes. Besides the stray
  characters, port 2 reads as pressed in VICE whenever port 1 is used, so use
  port 2 for one-player games.

Port 2 grounds a column instead, which only aliases if you are also pressing a
key in that same column.

### Verifying your setup

`Software/key2usbtest.prg` shows live joystick state for both ports plus the
last keys received, so you can confirm the cartridge and your VICE
configuration in one place. On a Mac, `Software/key2usbmon` checks the
cartridge itself with VICE out of the picture: it reads the raw USB reports and
names the C64 key behind each one. See [Software/](Software/).

### `x128` (C128 native mode)

With the [mode jumper](#mode-jumper) on **C128**, the cartridge runs in native C128
mode and the ATmega switches to the host keys VICE's `x128` positional keymap
expects. Use **Settings → Keyboard → Keyboard Mapping → Positional** here too.

| C128 key | Host key | | C128 key | Host key |
|----------|----------|-|----------|----------|
| F1 / F3 / F5 / F7 | F1 / F2 / F3 / F4 | | ESC | F9 |
| HELP | F5 | | TAB | F10 |
| LINE FEED | F6 | | ALT | F11 |
| 40/80 DISPLAY | F7 (tap) | | CAPS LOCK | F12 (tap) |
| NO SCROLL | F8 | | Numeric keypad | Keypad |
| Cursor pad | Arrow keys | | RESTORE | Page Up |

Three things behave differently from C64 mode:

- **The keypad is the C128 keypad, and also the port-2 joystick.** They share host
  keys, so choose per session: for the joystick, set **Joystick Port #2 → Numpad**
  (or *Keypad*) with **Allow keyset joysticks** ticked, and the C128 keypad then
  moves the stick too; to type on the keypad, set **Joystick Port #2 → None**.
- **CRSR keys.** In native mode `x128` drives only the separate cursor pad from the
  host arrows, and SHIFT does not reverse it. The cartridge therefore sends the
  main CRSR keys as Right/Down, or Left/Up while SHIFT is held, so they move the
  cursor exactly as on the real machine.
- **CAPS LOCK and 40/80 DISPLAY latch mechanically**, while `x128` toggles them on
  each host key press. Each movement of the latch is sent as one tap, so `x128`
  follows the real key. If they ever disagree, toggle the key twice. 40/80 only
  takes effect at reset, as on the real machine.

`Software/key2usbmon --c128 --check` checks all 89 keys from the host side, and
`Software/key2usbtest128.prg` (BASIC 7.0, run inside `x128`) names each key `x128`
sees, plus the CAPS LOCK and 40/80 state.

### VIC-20 (`xvic`)

The cartridge also drives VICE's VIC-20 emulator, with the same **Positional**
setting and no keymap changes. This works because VICE's two positional keymaps
are the same map in different coordinates — `VIC20/gtk3_pos.vkm` states the
relationship outright:

    # to convert from C64 to VIC20:
    # change rows 7 -> 0, 0 -> 7
    # change columns 7 -> 3, 3 -> 7

Applying that permutation and diffing the two files (VICE 3.x, GTK3, US layout)
gives:

| | |
|---|---|
| Host keysyms in each map | 151 / 151 |
| Present in one but not the other | 0 |
| Agree under the permutation | 150 |
| Differ | 1 |

The lone difference is cosmetic: `>` sits at matrix position `5 4` in both, but
carries shiftflag `1` on the C64 ("combined with shift") and `8` on the VIC-20
("can be shifted or not"). The cartridge sends the physical `.` key and physical
SHIFT as separate events, so both yield `>` regardless. The RESTORE entries
(`Page_Up` / `F12` / `Prior`) and all twenty joyport keypad entries are identical.

Both emulators therefore consume the same host keys and route them to the
same-labelled machine keys. `keymap.h` is built as the inverse of the C64
positional map, which makes it equally the inverse of the VIC-20 one.

Two caveats:

- This was established by comparing the shipped keymap files, not by a hardware
  session on `xvic`. The mapping is confirmed; end-to-end behaviour is not.
- **The VIC-20 has only one control port.** Point the cartridge's port-2 mapping
  (the keypad digits, via the Numpad device) at it; the port-1 keyset has nothing
  to connect to.

## MiSTer (experimental)

KEY2USB can also feed a **MiSTer FPGA** running its C64 core: the real C64 (with
the cartridge) supplies the keyboard, and the USB cable goes to the MiSTer instead
of a PC. **Treat this as experimental.** We have no MiSTer to test on. One user
tried controller firmware v1.4.0 on a MiSTer: RESTORE and the joysticks worked in
MiSTer mode, but 6, 7, 8, 9 and 0 did nothing. v1.4.1 should fix those keys, but it
has not been run on hardware yet. Everything else below comes from reading the C64
core's keyboard source
(`rtl/fpga64_keyboard.vhd` in
[MiSTer-devel/C64_MiSTer](https://github.com/MiSTer-devel/C64_MiSTer)) and the
[MiSTer keyboard documentation](https://mister-devel.github.io/MkDocs_MiSTer/basics/keyboard/),
as of December 2026.

There are two ways to use it: the controller's **MiSTer mode** (controller
firmware v1.4.0 and later), or the normal **VICE mode** with MiSTer's own key
remapping (any firmware).

### MiSTer mode (experimental)

Hold **M** while switching the C64 on, and **keep holding it until the KEY2USB
splash screen appears** (about 5 seconds on a C64 Ultimate). If you let go too
early, the mode doesn't change; switch off and try again. Use the power switch:
the reset button doesn't change the mode.

The controller saves the choice and stays in MiSTer mode at every power-on until
you hold **V** the same way, which returns it to VICE mode. VICE mode is the
default: a new or reprogrammed chip always starts there.

When the mode changes, KEY2USB first connects in the old mode, then disconnects
and reconnects in the new one. That is normal. Details are in the
[controller README](Firmware/Controller/README.md#host-modes).

In MiSTer mode:

- **The keys follow the MiSTer C64 core's layout.** RESTORE is sent as F11, so
  RUN/STOP + RESTORE works. CTRL, C=, `+`, `−`, `=`, £ and ↑ land on the keys the
  core expects, and SHIFT + 6–9 type the symbols printed on the keys. **Use
  v1.4.1 or later:** in v1.4.0 the keys 6, 7, 8, 9 and 0 don't work with C64 cores
  from May 2026 on. See
  [Updating the controller firmware](#updating-the-controller-firmware).
- **Both joystick ports become USB game controllers.** Set them up once in
  MiSTer's **Define Gamepad**; both sticks report identically and share one
  mapping. If the core treats them as the wrong ports, use its option to swap
  the joysticks.
- **Set aside any remaps from the section below first.** They were made for VICE
  mode's layout and would scramble the corrected keys. Rename
  `/media/fat/config/kbd_16c0_27db.map` and restart the MiSTer; rename it back to
  use them again.

### VICE mode on a MiSTer

#### Key differences

The cartridge's key table is the inverse of VICE's *positional* keymap. The MiSTer
C64 core uses its own PC-to-C64 layout, so most keys arrive correctly but a few
do not:

| C64 key pressed | KEY2USB sends | MiSTer C64 core produces |
|---|---|---|
| RESTORE | Page Up | Tape **Play** (no RESTORE) |
| CTRL | Tab | C= |
| C= | Left Ctrl | CTRL |
| + | `-` | − |
| − | `=` | + |
| = | Page Down | ↑ |
| £ | End | = |
| ↑ | `\` | £ |
| SHIFT + 6 / 7 / 8 / 9 | Shift + digit | `'` / `&` / `*` / `(` |

Letters, the other digits, RETURN, INST/DEL, CLR/HOME, both SHIFTs,
F1/F3/F5/F7, the cursor keys, `: ; @ * , . / ←` and RUN/STOP (Escape) all map
correctly.

The most visible effect is that **RUN/STOP + RESTORE does nothing useful**: the
core's RESTORE key is **F11**, and Page Up starts its emulated tape instead. The
shifted digits are wrong because the core converts PC keycap symbols (Shift+8 =
`*`, Shift+9 = `(`) into their C64 equivalents, which a real C64 keyboard does not
need.

#### Fixing the layout with MiSTer's key remapping

MiSTer can remap keys from its Menu core. Remaps are stored per keyboard model,
in `/media/fat/config/kbd_16c0_27db.map` for KEY2USB, so most other keyboards are
not affected. (Some other hobbyist keyboards share KEY2USB's V-USB ID and would
use the same file.) These remaps should correct every row of the table except the shifted
digits, which are handled inside the core and cannot be remapped:

| Remap from | To | Fixes |
|---|---|---|
| Page Up | F11 | RESTORE |
| Page Down | F10 | = |
| End | `\` | £ |
| `\` | F9 | ↑ |
| Tab | Left Ctrl | CTRL |
| Left Ctrl | Tab | C= |
| `-` | `=` | + |
| `=` | `-` | − |

Deleting that file returns KEY2USB to MiSTer's default mapping.

#### Joysticks

In VICE mode the cartridge reports both joystick ports as keypad keys (see
[Joysticks](#joysticks)). Without further setup the C64 core simply types them:
port 2 gives `8 2 4 6 0`, port 1 gives `- + / *` and RETURN.

MiSTer mode is the simpler route for joysticks. In VICE mode, MiSTer can turn
keyboard keys into a joystick. Define the keypad keys as directions and fire in
**Define Gamepad**, then press Num Lock or Scroll Lock to cycle the keyboard
through *Mouse → Joy1 → Joy2 → None*. This is untested, and there are two open
questions:

- KEY2USB cannot send **Num Lock**, **Scroll Lock** or **F12** (the MiSTer menu
  key), so a second USB keyboard, or MiSTer's definable *KBD TOGGLE* button, is
  needed to switch modes and open the menu.
- We have not confirmed that MiSTer applies the emulation mode to keys from a
  different keyboard than the one used to switch it.

## Software
`Software/`

Host-side test software:

- `key2usbmon` (macOS) reads the cartridge's raw USB reports directly, with no
  emulator involved, and names the C64 key behind each one. `--check` runs a
  press-every-key checklist. Build with `make key2usbmon` (requires `swiftc`
  from the Xcode Command Line Tools).
- `key2usbtest.prg` runs inside VICE and shows live joystick state for both
  ports plus the last keystrokes received, so you can verify your VICE
  configuration. Build with `make key2usbtest.prg` (requires `petcat`, which
  ships with VICE) or use the prebuilt `.prg`.
- `key2usbtest128.prg` is the BASIC 7.0 equivalent for `x128` in C128 mode (mode
  jumper on C128). It names every C128 key `x128` sees, including the keypad and
  the other extra keys, plus the CAPS LOCK and 40/80 state.

See [Software/README.md](Software/README.md).

## CAD
`CAD/`

3D models and render images for the KEY2USB board.

## Production
`Production/`

JLCPCB-ready fabrication files, BOM, and component positions for PCB fabrication.

## Schematics
`Schematics/`

PDF schematic for the KEY2USB board.

## Libraries
`Libraries/`

Custom KiCad symbol and footprint libraries, including the C64 expansion port edge connector footprint and the USB Type B connector footprint.

## Bill of Materials

| Reference | Qty | Value | Description | Digikey |
|-----------|-----|-------|-------------|---------|
| C1, C2, C3, C4 | 4 | 100nF | Ceramic disc capacitor — IC bypass | [478-5732-ND](https://www.digikey.com/en/products/filter?keywords=478-5732-ND) |
| C5, C6 | 2 | 20pF | Ceramic disc capacitor — crystal load | [478-7724-ND](https://www.digikey.com/en/products/filter?keywords=478-7724-ND) |
| D1, D2 | 2 | 1N5227B | 3.6V Zener diode, DO-35 — USB line clamp | [1N5227B-ND](https://www.digikey.com/en/products/filter?keywords=1N5227B-ND) |
| J1 | 1 | MODE | 3-pin 2.54mm header + jumper cap — mode select, factory-set to C64 | [S1121EC-03-ND](https://www.digikey.com/en/products/filter?keywords=S1121EC-03-ND) |
| J2 | 1 | C64 EXP PORT | C64 expansion port edge connector (44-pin, 3.96mm pitch) | |
| J3 | 1 | USB | USB Type B connector, through-hole (UJ2-BH-BL1-TH) | [102-5886-ND](https://www.digikey.com/en/products/filter?keywords=102-5886-ND) |
| R1, R2 | 2 | 68Ω | Resistor, 1/4W — USB D+ / D− series | [S68CACT-ND](https://www.digikey.com/en/products/filter?keywords=S68CACT-ND) |
| R3 | 1 | 1.5kΩ | Resistor, 1/4W — USB D− pull-up to +5V | [S1.5KCACT-ND](https://www.digikey.com/en/products/filter?keywords=S1.5KCACT-ND) |
| U1 | 1 | 28C64 | 8K×8 EEPROM, DIP-28 — holds C64 and C128 firmware banks | [AT28C64B-15PU-ND](https://www.digikey.com/en/products/filter?keywords=AT28C64B-15PU-ND) |
| U2 | 1 | 74LS32 | Quad 2-input OR gate, DIP-14 — generates write strobe | [296-1658-5-ND](https://www.digikey.com/en/products/filter?keywords=296-1658-5-ND) |
| U3 | 1 | 74LS273 | 8-bit D flip-flop register, DIP-20 — key-event latch | [296-1657-5-ND](https://www.digikey.com/en/products/filter?keywords=296-1657-5-ND) |
| U4 | 1 | 74LS74 | Dual D flip-flop, DIP-14 — RDY handshake flag | [296-1668-5-ND](https://www.digikey.com/en/products/filter?keywords=296-1668-5-ND) |
| U5 | 1 | ATmega328P-PU | 8-bit AVR MCU, DIP-28 — V-USB and HID firmware | [ATMEGA328-PU-ND](https://www.digikey.com/en/products/filter?keywords=ATMEGA328-PU-ND) |
| Y1 | 1 | 16 MHz | Crystal, through-hole — ATmega328P clock | [3155-16M20P2/49US-ND](https://www.digikey.com/en/products/filter?keywords=3155-16M20P2/49US-ND) |

## Purchase

KEY2USB is available as a kit on Tindie for those who would rather not order
boards from a fab and source parts themselves.

<a href="https://www.tindie.com/products/acwrightdesign/key2usb-commodore-64-keyboard-to-usb-kit/?ref=offsite_badges&utm_source=sellers_acwrightdesign&utm_medium=badges&utm_campaign=badge_medium"><img src="https://static.tindie.com/badges/tindie-mediums.png" alt="I sell on Tindie" width="150" height="78"></a>

## License

Hardware designs are released under the [CERN Open Hardware Licence Version 2 – Permissive](https://ohwr.org/cern_ohl_p_v2.txt).

The cartridge ROM firmware (`Firmware/Cart/`) and the controller firmware's own
sources (`Firmware/Controller/src/`, `include/`) are MIT-licensed. The controller
firmware links the vendored [V-USB](https://www.obdev.at/vusb/) driver, which is
GPL v2/v3, so the built controller firmware image is distributed under the GPL;
this repository is its corresponding source.
