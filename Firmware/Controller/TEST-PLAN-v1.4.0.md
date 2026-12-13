# KEY2USB controller v1.4.0 — hardware test plan

Goal: confirm v1.4.0 on a freshly assembled cartridge before mailing an ATmega to
the reviewer. The chip goes out **as it would ship**: VICE mode by default, MiSTer
mode only when M is held at power-on.

Everything here can be tested with a Mac, a Raspberry Pi and a C64 (or C64
Ultimate / C128). The last section lists what only a MiSTer can answer.

## What you need

- The new cartridge, with a **fresh ATmega** in the socket and the mode jumper on
  **C64**.
- The C64 Ultimate (or a C64 or C128) and a USB cable.
- The Mac with this repo on the `mister-mode` branch (`git switch mister-mode`).
- A Raspberry Pi running Raspberry Pi OS, for section 5.
- Optional: a second C128 run with the jumper on **C128**, for test 3.2.

Notes:

- `key2usbmon` needs Input Monitoring permission for the terminal. Run it with
  `sudo` so it can seize the device and macOS ignores the keystrokes.
- **The mode only changes at power-on.** Hold the key *before* switching the
  computer on, and keep holding it until the splash screen appears. The reset
  button doesn't restart the ATmega, so it never changes the mode.

---

## 1. Build and flash

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 1.1 | `make -C Firmware/Controller/hosttest` | `86 checks, 0 failures` | ☑ |
| 1.2 | `make -C Software key2usbmon` | Builds with no errors | ☑ |
| 1.3 | Flash the ATmega: `cd Firmware/Controller` then `pio run -t upload` for a 328, or `pio run -e atmega328p -t upload` for a 328P | minipro writes code and fuses without errors. Flashing erases the EEPROM, so the chip starts in VICE mode. | ☑ |
| 1.4 | Put the chip in the cartridge, plug the cartridge in, connect USB to the Mac, power on | Splash shows **V1.3.0** (cartridge ROM unchanged) | ☐ |

## 2. Default is VICE mode

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 2.1 | `sudo Software/key2usbmon` | `connected: acwright KEY2USB, bcdDevice 1.40 (v1.4+ controller firmware: VICE and MiSTer modes)`, then `VICE mode`. No "port-2 joystick interface" line. | ☑ |

## 3. VICE mode: nothing changed from v1.3.0

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 3.1 | `sudo Software/key2usbmon --check --joy` and press every key, RESTORE and every stick contact | `ALL 75 KEYS PASS` | ☑ |
| 3.2 | *(C128, jumper = C128)* `sudo Software/key2usbmon --c128 --check` | `ALL 89 KEYS PASS` | ☐ |
| 3.3 | VICE (`x64sc`, Positional keymap): type a line of BASIC with shifted symbols | The characters on the keycaps appear | ☑ |
| 3.4 | VICE: RUN/STOP + RESTORE | Warm reset to READY. | ☑ |
| 3.5 | VICE: joysticks in both ports (Numpad on port 2, Keyset A on port 1) | Both sticks move and fire, as before | ☑ |
| 3.6 | Leave it idle 10 minutes with `key2usbmon` running | No stuck keys and no stray reports | ☑ |

## 4. Mode switching and MiSTer mode (on the Mac)

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 4.1 | With `sudo Software/key2usbmon` running, power off, then **hold M** and power on | `connected … bcdDevice 1.40`, then a `disconnected` and a second `connected`. The second shows `MiSTer mode …` and `connected: port-2 joystick interface` (in either order). **No M appears** in the report lines. | ☑ |
| 4.2 | Release M | Nothing is reported | ☑ |
| 4.3 | Power off, then power on **without** holding anything | Comes up in `MiSTer mode` directly, with no extra disconnect (the mode was saved) | ☑ |
| 4.4 | A few seconds after boot, press and release M | Reports **M** going down and up. The mode doesn't change. | ☑ |
| 4.5 | Hold M and press the **reset button** (don't power-cycle) | M is just a keypress. The mode doesn't change. | ☑ |
| 4.6 | `sudo Software/key2usbmon --check --joy` in MiSTer mode; press every key, RESTORE and every stick contact | `ALL 75 KEYS PASS`. Spot checks in normal monitor mode: RESTORE shows usage 44 (F11); C= shows Tab; CTRL sets modifier bit 0; 6–0 show usages 5E–62 (keypad). | ☑ |
| 4.7 | Monitor mode: hold port-2 **up + fire** | Hex column: the last three bytes become `00 81 01` | ☑ |
| 4.8 | Monitor mode: hold port-1 **left** | The three bytes before those become `81 00 00`. No other keys appear (an occasional brief burst from row 2 is possible). | ☑ |
| 4.9 | Hold port-2 fire while typing | Keys and the stick both reported, with nothing lost | ☑ |
| 4.10 | Power off, **hold V**, power on | Disconnect/reconnect, then `VICE mode`. No V reported. | ☑ |
| 4.11 | Repeat 3.1 | `ALL 75 KEYS PASS` in VICE mode again | ☑ |
| 4.12 | Power off, **hold V** again (already in VICE mode), power on | Comes up in `VICE mode` with no extra disconnect. No V reported. | ☑ |

## 5. Raspberry Pi: how Linux sees it (closest stand-in for a MiSTer)

MiSTer runs Linux, so this checks the part MiSTer depends on: that Linux
splits the device into one keyboard and **two separate joysticks**, on two USB
interfaces.

Setup: connect the cartridge's USB to the Pi, put it in **MiSTer mode** (hold
M at power-on), and install the tools:

    sudo apt install evtest joystick usbutils

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 5.1 | `lsusb -d 16c0:27db -v 2>/dev/null \| grep -E "bcdDevice\|bNumInterfaces\|bInterfaceNumber\|bEndpointAddress"` | `bcdDevice 1.40`, `bNumInterfaces 2`, interfaces 0 and 1, endpoints `0x81` and `0x83` | ☑ |
| 5.2 | `grep -B1 -A8 KEY2USB /proc/bus/input/devices` | **Three** entries: a keyboard and a joystick whose `Phys=` ends in `/input0`, and a second joystick whose `Phys=` ends in `/input1`. The keyboard's `Handlers=` includes `kbd`; each joystick's includes `js0` or `js1`. | ☑ |
| 5.3 | `sudo evtest --grab /dev/input/eventN` (the keyboard's event number from 5.2): press RESTORE, C=, CTRL, `+`, `−`, £, `=`, ↑, 6, 7, 8, 9, 0 | `KEY_F11`, `KEY_TAB`, `KEY_LEFTCTRL`, `KEY_EQUAL`, `KEY_MINUS`, `KEY_BACKSLASH`, `KEY_F10`, `KEY_F9`, `KEY_KP6`, `KEY_KP7`, `KEY_KP8`, `KEY_KP9`, `KEY_KP0` | ☑ |
| 5.4 | Same, press SHIFT + 8 | `KEY_LEFTSHIFT` then `KEY_KP8` | ☑ |
| 5.5 | `sudo evtest /dev/input/eventN` for the **input1** joystick: move port 2 in each direction and fire | `ABS_X` / `ABS_Y` go to −127 and 127, then back to 0; fire shows `BTN_TRIGGER` | ☑ |
| 5.6 | Same for the **input0** joystick, using port 1 | Same codes as 5.5: `ABS_X`, `ABS_Y`, `BTN_TRIGGER`. Identical codes are what let MiSTer use one mapping for both sticks. | ☑ |
| 5.7 | `jstest /dev/input/js0`, then `js1` | Each follows only its own port | ☑ |
| 5.8 | *(optional)* Hold V at power-on and repeat 5.1–5.2 | `bNumInterfaces 1`, and one keyboard entry with no joysticks | ☑ |

If 5.2 shows the two sticks as a **single** joystick, or the keyboard and port-1
stick as **one** entry, note exactly what `/proc/bus/input/devices` printed. That
would change the USB layout, so it needs fixing before the chip ships.

## 6. Before mailing the chip

| # | Step | ✓ |
|---|------|---|
| 6.1 | Sections 1–5 passed (note any failures below) | ☑ |
| 6.2 | **Make sure the chip to mail is in VICE mode.** Testing M leaves it in MiSTer mode. Either power on once holding **V**, or reflash it (which erases the EEPROM), then confirm 2.1 shows `VICE mode`. | ☑ |
| 6.3 | Tell the reviewer: hold **M** while switching on, and keep holding it until the splash screen appears, for MiSTer mode; the same with **V** to go back. If they set up key remaps, rename `/media/fat/config/kbd_16c0_27db.map` first. It's experimental and untested on a MiSTer. | ☐ |

## 7. What only a MiSTer can answer (for the reviewer's report)

| # | Question | Why we can't test it |
|---|----------|----------------------|
| 7.1 | Does the C64 core type the right characters? Especially SHIFT + 6–9, `+ − = £ ↑`, CTRL vs C=, and RUN/STOP + RESTORE. | The layout comes from reading the core's source, not from running it |
| 7.2 | Does typing still work normally, given that MiSTer combines the keyboard and the port-1 stick into one device because they share a USB interface? | MiSTer's own input handling; Linux alone can't show it |
| 7.3 | Does **Define Gamepad** accept a one-button stick, and does one mapping cover both sticks? | MiSTer menu behaviour |
| 7.4 | Which stick does the core treat as port 1 and which as port 2? Is the core's swap-joysticks option needed? | Depends on MiSTer's player assignment |
| 7.5 | Do two-player games work in the core, with port 1 not disturbing port 2? | Needs the core running real software |

## Notes / results

| Test | Result | Notes |
|------|--------|-------|
| 1.1–1.3 | Pass, 2026-12-13 | Two ATmega328 (non-P) chips flashed, read-back matches the build, fuses FF/DF/FC, EEPROM blank. EEPROM for the new cart programmed with the V1.3.0 cartridge ROM and verified. |
| 1.4 | Splash not viewed | No HDMI monitor on the C64 Ultimate. The EEPROM read back identical to the V1.3.0 ROM, and the cartridge runs. |
| 2.1 | Pass, 2026-12-13 | Test-cart chip: `bcdDevice 1.40`, `VICE mode`, no port-2 joystick interface. |
| 3.1 | Pass, 2026-12-13 | 75/75. W was missed in the first sweep (ticked by the port-1 down phantom), then pressed on its own: usage 1A down and up. |
| 3.3, 3.4 | Pass, 2026-12-13 | |
| 3.2 | Skipped on hardware, 2026-12-13 | Instead, the v1.3.0 and v1.4.0 firmware sources were run on the Mac with the same C64 and C128 key events in VICE mode: 621,154 USB reports, all identical. v1.3.0 passed the 89-key check on a real C128. |
| 3.5 | Pass, 2026-12-13 | Both ports work; port 1 first needed VICE's Joystick Port #1 set to Keyset A. While a port-1 contact is held, VICE also shows port 2 as pressed ($DC00 = 64 seen with port-1 up). Cause: the phantom keys are sent as real keys, and with the row grounded by the emulated stick they pull the port-2 lines low. Same reports as v1.3.0, so not new in v1.4.0. Fixed the same day, see below. |
| 4.1 | Pass on 2nd try, 2026-12-13 | VICE mode, disconnect, then MiSTer mode plus the port-2 interface; no M reported. On the 1st try M was released too early: it stayed in VICE mode and no M was reported. Power-on to the new mode being reported took about 5 s (counted by hand; the firmware allows 10 s to the cartridge's first SYNC). |
| 4.2–4.4 | Pass, 2026-12-13 | Nothing reported on releasing M. Next power-on connected once, straight into MiSTer mode. M tapped later: 10 down, up after 120 ms. |
| 4.5 | Pass, 2026-12-13 | No disconnect. M stayed held for 3.0 s, was released and pressed again 16 ms later when the cartridge restarted (its SYNC clears held keys, then the first scan finds M again), and was reported, not swallowed. |
| 4.6 | Pass, 2026-12-13 | 75/75 in MiSTer mode. Spot checks: RESTORE 44, C= 2B, CTRL modifier 01, 6–0 = 5E 5F 60 61 62. After the 75/75 run, `BCM>` was typed into the terminal and the Mac acted as if SHIFT was held until the C64 was switched off. key2usbmon had quit while port-1 FIRE's phantom keys and LEFT SHIFT (most likely SHIFT LOCK, which on the C64 Ultimate is an on/off toggle with no light) were still down, so macOS picked them up. Fixed in key2usbmon: it now waits until nothing is held. Not a controller firmware fault. |
| 4.7 | Pass, 2026-12-13 | Port 2 up + fire: `00 81 01` in the port-2 bytes, no phantom keys. (The first try was with the stick in port 1.) |
| 4.8 | Pass, 2026-12-13 | `81 00 00` in the port-1 bytes, plus row 2 phantoms: CRSR L/R, A, D, G, J, L, CTRL (`;` is over the 6-key limit). All cleared on release. |
| 4.9 | Pass, 2026-12-13 | Port-2 fire stayed `01` while F, G and H went down and up. |
| 4.10, 4.12 | Pass, 2026-12-13 | Holding V: MiSTer mode, disconnect, VICE mode. Holding V again: one connection, straight to VICE mode. No V reported either time. |
| 4.11 | Pass, 2026-12-13 | 75/75 in VICE mode. SHIFT LOCK was on at the end; key2usbmon warned about it, waited, and exited once it was released, so the exit fix works on hardware. |
| Note | | Only one joystick was available, moved between ports. Both sticks in use at the same time is untested. |
| Firmware changed | 2026-12-13 | The controller now holds back port-1 phantom keys. Every result above is from the build before this. Both chips need reflashing, then repeat 3.1, 3.5, 4.1, 4.6 and 4.8. Off-hardware: 86 host checks; a random keyboard + stick model, 119,868 settled states, 0 wrong; with port 1 unused, 611,942 reports identical to v1.3.0. |
| Reflash | Pass, 2026-12-13 | Both chips have the new build (identical read-back, fuses FF/DF/FC, EEPROM blank). The tests below used the chip to be mailed, in the test cartridge. |
| 4.1, 4.6, 4.8 again | Pass, 2026-12-13 | M at power-on switched to MiSTer mode; 75/75 in MiSTer mode; every port-1 contact reported on its own. |
| Port-1 fix | Pass, 2026-12-13 | 41 port-1 closures (24 in VICE mode, 17 in MiSTer mode): 40 clean. One burst of W, R and Y for 32 ms before JOY1 DOWN, released by itself (the known mid-scan limit). A held through a port-1 left stayed down in both modes. |
| 3.1, 3.5 again | Pass, 2026-12-13 | New build: 75/75 in VICE mode, and port 2 stays quiet in VICE while port 1 is used (reported by the tester; output not captured). |
| 3.6 | Pass, 2026-12-13 | In MiSTer mode: about 11 minutes idle on the Mac, nothing reported, no disconnect. |
| 5.1–5.7 | Pass, 2026-12-13 | Raspberry Pi 3 B+, kernel 6.18, new build, chip to be mailed. 2 interfaces, endpoints 81 and 83. Three input devices: keyboard and js0 on input0 (port 1), js1 on input1 (port 2). All 13 keys and SHIFT+8 gave the expected codes. Each stick moved only its own device, with identical ABS_X / ABS_Y / BTN_TRIGGER codes, and port 1 sent no keyboard events. Read with a small evdev logger instead of evtest and jstest. |
| 5.8 | Pass, 2026-12-13 | Holding V on the Pi: MiSTer mode, then one interface and one boot keyboard, no joysticks. No V sent. |
| 3.6 again | Pass, 2026-12-13 | In VICE mode on the Raspberry Pi: 640 s idle, nothing sent, no disconnect. |
| 6.1, 6.2 | Done, 2026-12-13 | Skipped on hardware: 3.2 (C128), and viewing the splash (1.4). The chip to be mailed was left in VICE mode. |
