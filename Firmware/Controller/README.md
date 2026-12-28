KEY2USB — Controller (ATmega328/328P)
=====================================

Bare-metal AVR firmware that turns the KEY2USB cartridge into a **USB HID
keyboard** using [V-USB](https://www.obdev.at/products/vusb/). It reads C64/C128
key events from the 74LS273 latch (gated by the `RDY` flag), translates each
`keyID` to a USB HID usage, and sends HID reports. It has two
[host modes](#host-modes): **VICE** (the default, a boot keyboard) and an
experimental **MiSTer** mode (the MiSTer C64 core's layout, plus the joystick
ports as USB game controllers).

Why bare-metal (no Arduino)
---------------------------
V-USB bit-bangs USB in software and needs tight, deterministic interrupt timing.
This is a frameworkless `avr-gcc` build. The V-USB stack is vendored in
`lib/usbdrv/`; the project config is `include/usbconfig.h`.

Layout
------
    include/usbconfig.h   V-USB configuration (D+ = PD2/INT0)
    src/main.c            report loop, latch handshake, host modes, descriptors
    src/protocol.h        event-byte contract + pin helpers (mirrors Cart.inc)
    src/keymap.h          keyID -> HID usage tables (editable)
    lib/usbdrv/           vendored V-USB
    fuses.cfg             fuse values for a 16 MHz crystal
    hosttest/             host-side test of src/main.c (make -C hosttest)

Build & flash (PlatformIO)
--------------------------
    pio run                    # build (default env: atmega328)
    pio run -e atmega328p      # build for a 328P
    pio run -t upload          # flash CODE via minipro (uses the env's chip)

`platformio.ini` defaults to **atmega328** (the non-P chip on the test PCB).
Upload writes program memory **and** the fuses (`fuses.cfg`) each time, so a
fresh chip is fully configured in one `pio run -t upload`.

Releases from v1.4.0 on include the built `firmware.hex` as
`key2usb-controller-vX.Y.Z.hex`, for use without PlatformIO; see
[Updating the controller firmware](../../README.md#updating-the-controller-firmware).
Both environments produce the same image, so one file serves both chips. To make
the file for a release, build from a clean checkout of its tag.

Fuses (one-time)
----------------
For a 16 MHz crystal, no bootloader, ISP enabled, brown-out reset at 4.3 V:

| Fuse  | Value | Meaning |
|-------|-------|---------|
| LFUSE | `0xFF`| low-power crystal 8–16 MHz, slow rising power, CKDIV8 off |
| HFUSE | `0xDF`| SPIEN on, no bootloader (BOOTRST=1), reset enabled |
| EFUSE | `0xFC`| brown-out detector at 4.3 V (v1.1 and earlier: `0xFF`, disabled) |
| LOCK  | `0xFF`| unlocked |

The brown-out level matters because 16 MHz is only in spec above ~3.8 V. With
BOD off, a supply dip leaves the chip running out of spec, where it can do
anything, including send garbage keystrokes. At 4.3 V it is held in reset
until the supply recovers. The C64's +5 V rail is regulated, so this never
trips in normal use.

`fuses.cfg` holds these in minipro's config format (keys `lfuse`/`hfuse`/`efuse`/
`lock`). **The critical one is LFUSE**: a factory-fresh 328 ships at `0x62`
(internal 8 MHz RC ÷8 = 1 MHz) and must become `0xFF` for the external 16 MHz
crystal, or V-USB will not run.

    # optional: read current values (also confirms the file format)
    minipro -p "ATMEGA328@DIP28" -c config -r current.cfg
    # write the fuses
    minipro -p "ATMEGA328@DIP28" -c config -w fuses.cfg

minipro drives the ZIF socket directly, so it can still reprogram a chip whose
fuses select the external crystal — setting LFUSE=0xFF is not a lock-out.

USB identity
------------
Uses obdev's free shared VID/PID for USB keyboards, `0x16c0/0x27db`, with
manufacturer string `acwright` and product string `KEY2USB`. That PID belongs
to obdev's *serial-number* set, whose rules let a device omit the serial number
when it relies only on the operating system's default class driver — true for
a HID keyboard. See V-USB's `USB-IDs-for-free.txt`.

`bcdDevice` carries the firmware version (`1.41` = v1.4.1).

Reliability
-----------
Two mechanisms keep a key from staying held on the host:

- **SYNC.** The cartridge sends event `0x7F` at reset and about once a second
  while nothing is held; the controller then releases every key and modifier it
  still holds. This covers releases that never reached the controller.
- **Every report goes out twice.** V-USB marks an interrupt-IN report as sent
  the moment it transmits it, without waiting for the host's ACK
  (`lib/usbdrv/asmcommon.inc`). macOS sets a 24 ms HID idle rate, so it gets
  the full state again within 24 ms regardless, but a host that sets idle rate
  0 never asks again, and a lost "all released" report would leave a key held
  until the next keystroke. Hosts ignore an identical repeat.

There is no interrupt besides V-USB's: the 4 ms idle-rate tick polls the Timer0
flag. V-USB requires any other ISR to be interruptible, and a plain timer ISR
can delay the USB interrupt past what it tolerates.

Licensing
---------
The KEY2USB sources in `src/` and `include/` are MIT-licensed, but the firmware
links the vendored V-USB driver (`lib/usbdrv/`), which is licensed under the
GNU GPL v2 or v3 (`lib/usbdrv/License.txt`). The built firmware image is
therefore distributed under the GPL, with this repository as its
corresponding source.

The keymap
----------
`src/keymap.h` maps each `keyID` to a USB HID usage:

- `0x00`      — ignored
- `0x01..0xDF`— normal key (placed in the 6-key report array)
- `0xE0..0xE7`— modifier (Left Ctrl … Right GUI), OR-ed into the modifier byte

The defaults are the **inverse of VICE's stock C64 positional keymap**
(`gtk3_pos.vkm`), and that inversion is the whole design of this table: a HID
usage is itself a *position* (`0x04` means "the key where a US keyboard has A",
not the letter A), so each entry answers "which PC key sits where this C64 key
sits?" — never "which character does this key type?". VICE's **Positional**
keymap then maps those PC positions back onto C64 matrix positions and the
round trip closes. Symbolic breaks it by translating to characters through a PC
layout; see the top-level README's [VICE Setup](../../README.md#vice-setup).

Non-obvious defaults that match VICE positional:

    C64 CTRL  -> HID Tab          C64 C=        -> HID Left Ctrl (modifier)
    C64 R/S   -> HID Escape       C64 CLR/HOME  -> HID Home
    C64 £     -> HID End          C64 =         -> HID Page Down
    C64 up    -> HID '\'          C64 left      -> HID '`'

    C64 RESTORE -> HID Page Up    (VICE positional's RESTORE key; keyID 126)

Edit the table freely for other hosts/emulators. keyIDs 125 and 127 are the
SYNC events and are handled before any table is consulted.

### C128 mode

When the cartridge's C128 bank is running (mode jumper on C128), it sends
**SYNC128** (`0x7D`) instead of SYNC, and the controller switches to `x128`'s host
keys until it next sees a plain SYNC. `keymap128` in `keymap.h` lists the
overrides: the inverse of VICE's `x128` positional keymap (`C128/gtk3_pos.vkm`).

| C128 key | Host key | | C128 key | Host key |
|----------|----------|-|----------|----------|
| F1 / F3 / F5 / F7 | F1 / F2 / F3 / F4 | | ESC | F9 |
| HELP | F5 | | TAB | F10 |
| LINE FEED | F6 | | ALT | F11 |
| 40/80 DISPLAY | F7 (tap) | | CAPS LOCK | F12 (tap) |
| NO SCROLL | F8 | | Keypad, cursor pad | Keypad, arrows |

`main.c` handles two cases a table cannot:

- **CRSR L/R, CRSR U/D.** `x128` gives these no host key in native mode; the host
  arrows drive the separate cursor pad, and SHIFT does not reverse the pad (the
  KERNAL's decode tables at `$FA80` give shifted → as → again). So they are sent
  as Right/Down, or Left/Up when a SHIFT is held at the moment of the press. The
  release always matches whatever was pressed.
- **CAPS LOCK, 40/80 DISPLAY.** These latch mechanically, but `x128` toggles them
  on each host key press. Every movement of the latch is sent as one tap (pressed
  for two reports, then released).

In C128 mode the joystick ports keep their C64-mode keys, which are keypad keys,
so they share host keys with the C128 keypad. That is unavoidable when `x128`
uses the whole keypad for the C128 keypad.

Host modes
----------
Hold a key while switching the computer on, and keep holding it until the splash
screen appears, to choose how the controller presents itself. The choice is saved
in the ATmega's EEPROM and kept until changed. Reprogramming the chip erases the
EEPROM, so a freshly flashed chip starts in VICE mode.

| Hold | Mode | What the host sees |
|------|------|--------------------|
| **V** (or nothing on a new chip) | **VICE** | A HID boot keyboard with the VICE-positional layout. Byte for byte the same descriptors and reports as v1.3.0. Joysticks are keypad keys. |
| **M** | **MiSTer** (experimental) | The MiSTer C64 core's layout, and both joystick ports as USB game controllers. |

How the switch works: the cartridge sends SYNC as it starts and then reports any
key already held on its first scan. So the controller takes the first key make
within 200 ms of the first SYNC, and only if that SYNC arrives within 10 s of
the ATmega's own power-up. The once-a-second idle SYNCs can therefore never turn
typing into a mode change. The ATmega is powered from the expansion port, so it
powers up with the computer; the reset button does not restart it, and a power
cycle is needed. The mode key is never passed to the host. Choosing the mode
already in use changes nothing. Choosing the other mode rewrites EEPROM, and the
controller leaves and rejoins the USB bus with the new descriptors. No
cartridge ROM change is involved: the cartridge already sends raw key IDs.

### MiSTer mode

**Keys.** `keymapMister` in `keymap.h` overrides the VICE table for the C64
bank. It was derived from the MiSTer C64 core's keyboard source
(`rtl/fpga64_keyboard.vhd`) and from Main_MiSTer's host-key-to-PS/2 table, both
read in December 2026:

| C64 key | Sent as | Why |
|---------|---------|-----|
| CTRL | Left Ctrl | the core's CTRL |
| C= | Tab | the core's C= |
| `+` / `−` | host `=` / `-` | the core's `+` and `−` |
| £ | host `\` | the core's £ |
| `=` | F10 | the core's `=` |
| ↑ | F9 | the core's ↑ |
| SHIFT + 6 7 8 9 | host SHIFT + 7 6 9 0 | the core rewrites SHIFT+digits for PC keycaps; this cancels it out |
| SHIFT + 0 | host 0, without SHIFT | no host key gives the core SHIFT+0; on a C64 it types a plain 0 anyway |
| RESTORE | F11 | the core's RESTORE (Page Up starts its tape) |

The C128 bank keeps the `x128` layout in both modes.

**SHIFT and 6–0.** The core works out its C64 digit keys from the host digits and
SHIFT on every clock, so if SHIFT changes while the host holds a digit, a different
digit is typed at once. Changing both in one report doesn't help: Linux passes on
the modifiers first, and MiSTer handles one event at a time. So when SHIFT changes
with a digit still down, the controller first sends a report with the digit
released, then the SHIFT change (about 20 ms later). The digit stays released until
it is pressed again. SHIFT+0 is left out while other keys are down, because they
need the SHIFT.

v1.4.0 sent 6–0 as keypad digits to avoid all this. The core ignores those since
[commit 011ddf3](https://github.com/MiSTer-devel/C64_MiSTer/commit/011ddf320e)
(May 2026): it now sets those five keys from the main row alone.

**Status.** One user tried v1.4.0 on a MiSTer. RESTORE and the joysticks worked, and
6–0 did not. The v1.4.1 fix has not been run on hardware yet.

**USB layout.** MiSTer runs Linux. Linux's generic HID driver makes one input
device for each *type* of top-level collection, so two joysticks in one
interface would merge. MiSTer then merges input devices that share a USB
interface into a single player, and keys its controller mappings by VID:PID.
So the two sticks need different interfaces and identical reports. V-USB has
only two interrupt-in endpoints, which gives:

| Interface | Endpoint | Contents |
|-----------|----------|----------|
| 0 | EP1 | keyboard (report ID 1: `[1][modifiers][6 keys]`) and the **port-1** joystick (report ID 2: `[2][X][Y][fire]`) |
| 1 | EP3 | the **port-2** joystick (`[X][Y][fire]`) |

Each joystick has X and Y at −127/0/+127 and one button. The keyboard report
drops the boot layout's reserved byte to fit the report ID into a low-speed
8-byte packet, so interface 0 is not a boot keyboard. Hosts that only speak the
boot protocol, such as a PC BIOS, would not read it. macOS and Linux both use
it normally, so `key2usbmon` can check MiSTer mode on a Mac.

### Testing without hardware

`hosttest/` compiles `src/main.c` natively against stand-ins for the AVR and
V-USB headers. It feeds event bytes through the latch pins and checks the
resulting reports and descriptors: mode selection and its time limits, both
layouts, the MiSTer joysticks, the port-1 phantom keys, and the C128 bank in
MiSTer mode. It also plays the MiSTer reports into a model of the core's SHIFT and
digit logic, before and after the May 2026 change, one event at a time as Linux
delivers them: every digit with each SHIFT, in every order of release, and random
typing. VICE mode's configuration and report descriptors were also compared
byte for byte against the v1.3.0 image. Run it with `make -C hosttest`. It
cannot test USB timing or a real host.

Joysticks
---------
Both joystick ports are scanned by the cartridge and arrive as ordinary key
events. In VICE mode the host just sees keystrokes; in
[MiSTer mode](#mister-mode) they become USB game controllers instead.
Defaults in VICE mode:

| Port | keyIDs | Up | Down | Left | Right | Fire |
|------|--------|----|------|------|-------|------|
| 2    | 112–116| Keypad 8 | Keypad 2 | Keypad 4 | Keypad 6 | Keypad 0 |
| 1    | 120–124| Keypad − | Keypad + | Keypad / | Keypad &ast; | Keypad enter |

Port 1 avoids the function-key row because **F12 never arrives in VICE as a
key** (seen on hardware 2026-07-19: F8–F11 all registered, F12 never did, even
from the host keyboard). The reason: VICE's positional keymap binds F12 to
RESTORE (`gtk3_pos.vkm`: `F12 -3 0`), so VICE consumes it as the RESTORE line.

Keypad **digits** are equally unusable: VICE's Numpad device — the port-2
setting — claims KP 7/9/1/3 for diagonals and KP 0/5 for fire, so digits would
cross-trigger between the two ports. Only the symbols are free, and they sit
sensibly on the pad (`/` left of `*`, `−` above `+`).

Point VICE at them with **Settings → Joystick → Keyset A / Keyset B**, then
assign the keyset to the emulated port, and tick **Allow keyset joysticks**:
without it VICE ignores keysets and the Numpad device, and the sticks just type
keypad keys. Port-1 fire must read `KP_Enter` in the keyset, not `Return`; see the
[top-level README](../../README.md#joysticks) for a Windows problem with that.

Both sets use usages that **no matrix key can produce**, which is deliberate.
A held port-1 direction grounds a row line and phantom-presses all 8 keys in
that row, so an earlier mapping to `W/S/A/D` was indistinguishable from the
stick's own crosstalk — pressing left emitted `A, D, G, J, L`, which is exactly
row 2 of the C64 matrix. F8–F12 and the keypad never appear in the keyboard
table above, so they are unambiguous.

Two things to know:

- **Keypad usages can depend on NumLock** on some hosts. If port 2 misbehaves,
  either switch NumLock on or retarget those five entries.
- The HID boot keyboard reports **6 non-modifier keys at once**, and
  `keyDown()` silently drops past six.

### Port-1 phantom keys

A closed port-1 contact grounds matrix row 0–4 (up, down, left, right, fire), so
the cartridge sees every key of that row go down and reports them all. The
controller passes on only the stick (v1.4.0 and later). Sending the phantoms as
well does harm: the emulated C64 already grounds that row when it gets the
stick, and with real keys held on top of it the port-2 lines read low too, so
port 2 appears pressed whenever port 1 is used.

- While a contact is closed, makes in its row are held back. A real C64 can't
  see a key in that row either.
- The cartridge reads the joysticks just before the matrix, so the contact's
  event normally comes first. If it closes between the two reads, the phantoms
  come first and reach the host briefly. They are released when the contact's
  event arrives. A key held for longer than 100 ms before that is real and stays
  down.
- A key pressed while its row was hidden is sent once the contact has been open
  and the row quiet for 100 ms.
